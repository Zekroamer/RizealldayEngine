#include "base/DirectXCommon.h"
#include "base/EditorIcons.h"
#include "base/Log.h"
#include "base/Profiler.h"
#include "base/ConvertString.h"
#include "base/WinApp.h"
#include <dxgidebug.h>
#include <cstring>
#include <format>
#ifdef USE_IMGUI
#include <imgui.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>
#endif

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib,"dxguid.lib")

#ifdef USE_IMGUI
namespace {
	// ImGui 1.92 creates and resizes its own textures (dynamic font atlas: glyphs such as kanji are added on first use),
	// so it needs an SRV allocator. Its first descriptor is the reserved slot [0]; later ones come from the free-list.
	bool gImGuiSlot0InUse = false;

	D3D12_CPU_DESCRIPTOR_HANDLE SrvCpuHandle(DirectXCommon* dx, uint32_t index)
	{
		D3D12_CPU_DESCRIPTOR_HANDLE h = dx->GetSrvDescriptorHeap()->GetCPUDescriptorHandleForHeapStart();
		h.ptr += static_cast<SIZE_T>(dx->GetSrvDescriptorSize()) * index;
		return h;
	}

	void ImGuiSrvAlloc(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* outCpu, D3D12_GPU_DESCRIPTOR_HANDLE* outGpu)
	{
		DirectXCommon* dx = static_cast<DirectXCommon*>(info->UserData);
		uint32_t index = 0;
		if (gImGuiSlot0InUse) {
			index = dx->AllocateSrvIndex();
			IM_ASSERT(index != DirectXCommon::kInvalidSrvIndex && "SRV heap full: ImGui texture cannot be created");
		}
		gImGuiSlot0InUse = true;
		*outCpu = SrvCpuHandle(dx, index);
		*outGpu = dx->GetSrvDescriptorHeap()->GetGPUDescriptorHandleForHeapStart();
		outGpu->ptr += static_cast<UINT64>(dx->GetSrvDescriptorSize()) * index;
	}

	void ImGuiSrvFree(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE)
	{
		DirectXCommon* dx = static_cast<DirectXCommon*>(info->UserData);
		const SIZE_T start = dx->GetSrvDescriptorHeap()->GetCPUDescriptorHandleForHeapStart().ptr;
		const uint32_t index = static_cast<uint32_t>((cpu.ptr - start) / dx->GetSrvDescriptorSize());
		if (index == 0) {
			gImGuiSlot0InUse = false;
		} else {
			dx->FreeSrvIndex(index); // fence-deferred: frames in flight may still sample it
		}
	}
}
#endif

DirectXCommon* DirectXCommon::GetInstance()
{
	static DirectXCommon instance;
	return &instance;
}

void DirectXCommon::Initialize(HWND hwnd, uint32_t width, uint32_t height)
{
	hwnd_ = hwnd;
	kClientWidth = width;
	kClientHeight = height;
	isDeviceLost_ = false;
	frameIndex_ = 0;

	// Enable D3D12 Debug Layer in Debug and Development builds
#if defined(_DEBUG) || defined(USE_IMGUI)
	if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController))))
	{
		debugController->EnableDebugLayer();
#ifdef _DEBUG
		debugController->SetEnableGPUBasedValidation(TRUE);
#endif
	}
#endif
	DirectXCommon::CreateFactory();
	DirectXCommon::CreateAdapter();
	DirectXCommon::CreateDevice();
	DirectXCommon::CreateCommand();
	DirectXCommon::CreateSwapChain(hwnd);
	DirectXCommon::CreateFence();
	DirectXCommon::DescriptorHeap();

	srvDescriptorHeap = CreateDescriptorHeap(device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kMaxSrvDescriptors, true);
	InitializeSrvFreeList();
	depthStencilResource = CreateDepthStencilTextureResource(device.Get(), kClientWidth, kClientHeight);
	dsvDescriptorHeap = CreateDescriptorHeap(device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, kMaxDsvDescriptors, false);
	D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
	dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
	dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	device->CreateDepthStencilView(depthStencilResource.Get(), &dsvDesc, dsvDescriptorHeap->GetCPUDescriptorHandleForHeapStart());
	//ImGui
#ifdef USE_IMGUI
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGui::StyleColorsDark();
	ImGui_ImplWin32_Init(hwnd);
	// Not the legacy single-descriptor ImGui_ImplDX12_Init(): that one disables ImGuiBackendFlags_RendererHasTextures,
	// which locks the font atlas so glyphs outside the startup set (Japanese) render as U+FFFD
	ImGui_ImplDX12_InitInfo imguiInit;
	imguiInit.Device = device.Get();
	imguiInit.CommandQueue = commandQueue.Get();
	imguiInit.NumFramesInFlight = static_cast<int>(swapChainDesc.BufferCount);
	imguiInit.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM; // matches uiRtvHandles
	imguiInit.DSVFormat = DXGI_FORMAT_UNKNOWN;
	imguiInit.UserData = this;
	imguiInit.SrvDescriptorHeap = srvDescriptorHeap.Get();
	imguiInit.SrvDescriptorAllocFn = ImGuiSrvAlloc;
	imguiInit.SrvDescriptorFreeFn = ImGuiSrvFree;
	gImGuiSlot0InUse = false;
	ImGui_ImplDX12_Init(&imguiInit);
	ImGuiIO& io = ImGui::GetIO();
	// UI font: Segoe UI ships with Windows; fall back to ImGui's built-in font if it is missing.
	// Must happen before the first NewFrame() because the font atlas is locked during a frame.
	const char* uiFontPath = "C:/Windows/Fonts/segoeui.ttf";
	// The icon font's codepoints (Unicode Private Use Area) come from the icon font only, never from the text fonts
	static const ImWchar kIconRange[] = { ICON_MIN_MD, ICON_MAX_MD, 0 };
	ImFont* uiFont = nullptr;
	if (GetFileAttributesA(uiFontPath) != INVALID_FILE_ATTRIBUTES) {
		ImFontConfig text;
		text.GlyphExcludeRanges = kIconRange;
		uiFont = io.Fonts->AddFontFromFileTTF(uiFontPath, 16.0f, &text);
	}
	if (!uiFont) uiFont = io.Fonts->AddFontDefault();
	io.FontDefault = uiFont;
	// Japanese (kana + kanji) merged in as a fallback for glyphs Segoe UI lacks. ImGui 1.92 rasterizes glyphs
	// on demand, so no glyph ranges are needed and only the characters actually shown use atlas space.
	bool japaneseFont = false;
	for (const char* jpFontPath : { "C:/Windows/Fonts/YuGothM.ttc", "C:/Windows/Fonts/meiryo.ttc", "C:/Windows/Fonts/msgothic.ttc" }) {
		if (GetFileAttributesA(jpFontPath) == INVALID_FILE_ATTRIBUTES) continue;
		ImFontConfig merge;
		merge.MergeMode = true;
		merge.GlyphExcludeRanges = kIconRange;
		if (io.Fonts->AddFontFromFileTTF(jpFontPath, 16.0f, &merge)) {
			japaneseFont = true;
			break;
		}
	}
	if (!japaneseFont) {
		Log::GetInstance()->logOutput("[ImGui] No Japanese font found (Yu Gothic / Meiryo / MS Gothic); Japanese text shows as '?'.\n");
	}
	// Editor icons (Material Icons, EditorIcons.h): ICON_MD_* strings draw inline with text
	{
		ImFontConfig icons;
		icons.MergeMode = true;
		icons.GlyphMinAdvanceX = 16.0f; // icons line up in lists
		icons.GlyphOffset.y = 3.0f;     // the icons sit on the baseline; this centres them on the text
		if (GetFileAttributesA(ICON_MD_FONT_FILE) == INVALID_FILE_ATTRIBUTES || !io.Fonts->AddFontFromFileTTF(ICON_MD_FONT_FILE, 16.0f, &icons)) {
			Log::GetInstance()->logOutput("[ImGui] " ICON_MD_FONT_FILE " not found: editor icons show as '?'.\n");
		}
	}
	io.Fonts->Build();

#endif // USE_IMGUI

	FlushDebugMessages();
}

void DirectXCommon::ResizeBuffers(uint32_t width, uint32_t height)
{
	if (isDeviceLost_ || width == 0 || height == 0 || (width == kClientWidth && height == kClientHeight)) {
		return;
	}
	if (!device || !swapChain) return;

	// Wait for GPU to finish rendering before resizing buffers
	SignalAndWaitFence();
	ProcessDeferredReleases(true);

	// Release references to current back buffers and depth stencil
	for (uint32_t i = 0; i < 2; ++i) {
		swapChainResources[i].Reset();
	}
	depthStencilResource.Reset();

	kClientWidth = width;
	kClientHeight = height;

	// Resize swap chain buffers
	HRESULT hr = swapChain->ResizeBuffers(
		swapChainDesc.BufferCount,
		kClientWidth,
		kClientHeight,
		swapChainDesc.Format,
		swapChainDesc.Flags
	);
	if (CheckDeviceLost(hr, "ResizeBuffers")) {
		return;
	}

	// Recreate RTVs
	for (uint32_t i = 0; i < 2; ++i) {
		hr = swapChain->GetBuffer(i, IID_PPV_ARGS(&swapChainResources[i]));
		if (CheckDeviceLost(hr, "SwapChain::GetBuffer")) return;
	}
	CreateBackBufferRenderTargetViews();

	// Recreate Depth Stencil
	Microsoft::WRL::ComPtr<ID3D12Resource> newDepth = CreateDepthStencilTextureResource(device.Get(), kClientWidth, kClientHeight);
	if (!newDepth) return;
	depthStencilResource = newDepth;
	D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
	dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
	dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	device->CreateDepthStencilView(depthStencilResource.Get(), &dsvDesc, dsvDescriptorHeap->GetCPUDescriptorHandleForHeapStart());

	// Update Viewport & Scissor Rect
	viewport.Width = static_cast<float>(kClientWidth);
	viewport.Height = static_cast<float>(kClientHeight);
	viewport.TopLeftX = 0;
	viewport.TopLeftY = 0;
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;

	scissorRect.left = 0;
	scissorRect.right = kClientWidth;
	scissorRect.top = 0;
	scissorRect.bottom = kClientHeight;
}

void DirectXCommon::PreDraw()//Present -> Render Target
{
	if (isDeviceLost_ || CheckDeviceLost(S_OK, "PreDraw")) {
		return;
	}

	// Ensure buffers and viewports match actual client area every frame
	if (hwnd_) {
		RECT rc{};
		GetClientRect(hwnd_, &rc);
		int w = rc.right - rc.left;
		int h = rc.bottom - rc.top;
		if (w > 0 && h > 0) {
			if (static_cast<uint32_t>(w) != kClientWidth || static_cast<uint32_t>(h) != kClientHeight) {
				ResizeBuffers(static_cast<uint32_t>(w), static_cast<uint32_t>(h));
				if (isDeviceLost_) return;
			}
		}
	}

	// Reuse this frame slot only after the GPU finished the frame that last used it (frame N - kFramesInFlight)
	frameSlot_ = static_cast<uint32_t>(frameIndex_ % kFramesInFlight);
	WaitForFenceValue(frameFenceValues_[frameSlot_]);
	frameUpload_[frameSlot_].offset = 0;

	HRESULT hr;
	hr = commandAllocators_[frameSlot_]->Reset();
	if (CheckDeviceLost(hr, "CommandAllocator::Reset")) return;
	hr = commandList->Reset(commandAllocators_[frameSlot_].Get(), nullptr);
	if (CheckDeviceLost(hr, "CommandList::Reset")) return;

	// Profiler: read back the finished frame of this slot, then bracket the whole GPU frame
	Profiler::GetInstance()->BeginFrame(frameSlot_);
	gpuFrameToken_ = Profiler::GetInstance()->BeginGpu(commandList.Get(), "GPU Frame");

	//RTV and DSV
	UINT backBufferIndex = swapChain->GetCurrentBackBufferIndex();
	D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = dsvDescriptorHeap->GetCPUDescriptorHandleForHeapStart();

	// Set Viewport and Scissor Rect to full client area
	viewport.Width = static_cast<float>(kClientWidth);
	viewport.Height = static_cast<float>(kClientHeight);
	viewport.TopLeftX = 0;
	viewport.TopLeftY = 0;
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;

	scissorRect.left = 0;
	scissorRect.right = kClientWidth;
	scissorRect.top = 0;
	scissorRect.bottom = kClientHeight;

	// Apply to Command List
	commandList->RSSetViewports(1, &viewport);
	commandList->RSSetScissorRects(1, &scissorRect);

	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
	barrier.Transition.pResource = swapChainResources[backBufferIndex].Get();
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
	commandList->ResourceBarrier(1, &barrier);

	commandList->OMSetRenderTargets(1, &rtvHandles[backBufferIndex], false, &dsvHandle);
	float clearColor[] = { 0.1f, 0.25f, 0.5f, 1.0f };
	commandList->ClearRenderTargetView(rtvHandles[backBufferIndex], clearColor, 0, nullptr);
	commandList->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

	//ImGui Frame
#ifdef USE_IMGUI
	ImGui_ImplDX12_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::GetIO().DisplaySize = ImVec2(static_cast<float>(kClientWidth), static_cast<float>(kClientHeight));
	ImGui::NewFrame();
#endif // USE_IMGUI
}

void DirectXCommon::PostDraw()//Render Target -> Present
{
	if (isDeviceLost_) {
#ifdef USE_IMGUI
		ImGui::EndFrame();
#endif
		return;
	}

	HRESULT hr;
	UINT backBufferIndex = swapChain->GetCurrentBackBufferIndex();
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;

#ifdef USE_IMGUI
	//ImGui
	ImGui::Render();
	// ImGui draws into the UNORM view of the back buffer (its colors are already sRGB-encoded)
	commandList->RSSetViewports(1, &viewport);
	commandList->RSSetScissorRects(1, &scissorRect);
	commandList->OMSetRenderTargets(1, &uiRtvHandles[backBufferIndex], false, nullptr);
	ID3D12DescriptorHeap* descriptorHeaps[] = { srvDescriptorHeap.Get() };
	commandList->SetDescriptorHeaps(1, descriptorHeaps);
	{
		RIZE_PROFILE_GPU(commandList.Get(), "ImGui");
		ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), commandList.Get());
	}
#endif

	//Render
	barrier.Transition.pResource = swapChainResources[backBufferIndex].Get();
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
	commandList->ResourceBarrier(1, &barrier);

	Profiler::GetInstance()->EndGpu(commandList.Get(), gpuFrameToken_);
	Profiler::GetInstance()->EndFrame(commandList.Get());

	hr = commandList->Close();
	if (CheckDeviceLost(hr, "CommandList::Close")) return;

	ID3D12CommandList* commandLists[] = { commandList.Get() };
	commandQueue->ExecuteCommandLists(1, commandLists);
	hr = swapChain->Present(1, 0);
	if (CheckDeviceLost(hr, "SwapChain::Present")) return;

	fenceValue++;
	hr = commandQueue->Signal(fence.Get(), fenceValue);
	if (CheckDeviceLost(hr, "CommandQueue::Signal")) return;
	// No wait here: the next PreDraw waits only for the frame that used its slot
	frameFenceValues_[frameSlot_] = fenceValue;
	CheckDeviceLost(S_OK, "PostDraw::Signal");

	frameIndex_++;
	ProcessDeferredReleases(false);
	FlushDebugMessages();
}

Microsoft::WRL::ComPtr<ID3D12Resource> DirectXCommon::CreateBufferResource(size_t sizeInBytes)
{
	if (isDeviceLost_ || !device) {
		return nullptr;
	}
	HRESULT hr;
	D3D12_HEAP_PROPERTIES uploadHeapProperties{};
	uploadHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;

	D3D12_RESOURCE_DESC vertexResourceDesc{};
	vertexResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	vertexResourceDesc.Width = sizeInBytes;
	vertexResourceDesc.Height = 1;
	vertexResourceDesc.DepthOrArraySize = 1;
	vertexResourceDesc.MipLevels = 1;
	vertexResourceDesc.SampleDesc.Count = 1;
	vertexResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	Microsoft::WRL::ComPtr<ID3D12Resource> resource = nullptr;
	hr = device->CreateCommittedResource(&uploadHeapProperties, D3D12_HEAP_FLAG_NONE,
		&vertexResourceDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&resource));
	if (CheckDeviceLost(hr, "CreateBufferResource")) {
		return nullptr;
	}
	return resource;
}

void DirectXCommon::SignalAndWaitFence()
{
	if (isDeviceLost_ || !commandQueue || !fence) {
		return;
	}
	fenceValue++;
	HRESULT hr = commandQueue->Signal(fence.Get(), fenceValue);
	if (CheckDeviceLost(hr, "SignalAndWaitFence")) {
		return;
	}
	if (fence->GetCompletedValue() < fenceValue)
	{
		fence->SetEventOnCompletion(fenceValue, fenceEvent);
		WaitForSingleObject(fenceEvent, INFINITE);
	}
	FlushDebugMessages();
}

void DirectXCommon::InitializeSrvFreeList()
{
	freeSrvIndices_.clear();
	retiredSrvIndices_.clear();
	// Push in descending order so the lowest free index is handed out first
	for (uint32_t i = kMaxSrvDescriptors - 1; i >= 1; --i) {
		if (i >= kFixedSrvBegin && i < kFixedSrvEnd) continue;
		freeSrvIndices_.push_back(i);
	}
}

void DirectXCommon::ReclaimRetiredSrvIndices()
{
	if (retiredSrvIndices_.empty()) return;
	const uint64_t completed = GetCompletedFenceValue();
	for (auto it = retiredSrvIndices_.begin(); it != retiredSrvIndices_.end(); ) {
		if (isDeviceLost_ || (completed >= it->retireFenceValue && frameIndex_ >= it->retireFrameIndex)) {
			freeSrvIndices_.push_back(it->index);
			it = retiredSrvIndices_.erase(it);
		} else {
			++it;
		}
	}
}

uint32_t DirectXCommon::PeekSrvIndex()
{
	ReclaimRetiredSrvIndices();
	return freeSrvIndices_.empty() ? kInvalidSrvIndex : freeSrvIndices_.back();
}

uint32_t DirectXCommon::AllocateSrvIndex()
{
	ReclaimRetiredSrvIndices();
	if (freeSrvIndices_.empty()) {
		static bool sLoggedFull = false;
		if (!sLoggedFull) {
			sLoggedFull = true;
			Log::GetInstance()->logOutput(std::format("[DirectXCommon] Error: SRV descriptor heap is full ({} descriptors).\n", kMaxSrvDescriptors));
		}
		return kInvalidSrvIndex;
	}
	const uint32_t index = freeSrvIndices_.back();
	freeSrvIndices_.pop_back();
	return index;
}

Microsoft::WRL::ComPtr<ID3D12Resource> DirectXCommon::CreateStaticBuffer(const void* data, size_t sizeInBytes, D3D12_RESOURCE_STATES finalState)
{
	if (isDeviceLost_ || !device || !data || sizeInBytes == 0) return nullptr;
	if (!staticUploadList_) {
		if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&staticUploadAllocator_))) ||
			FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, staticUploadAllocator_.Get(), nullptr, IID_PPV_ARGS(&staticUploadList_)))) {
			staticUploadList_.Reset();
			return nullptr;
		}
		staticUploadList_->Close();
	}
	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = sizeInBytes;
	desc.Height = 1; desc.DepthOrArraySize = 1; desc.MipLevels = 1;
	desc.SampleDesc.Count = 1; desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
	HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&buffer));
	if (CheckDeviceLost(hr, "CreateStaticBuffer") || !buffer) return nullptr;
	heap.Type = D3D12_HEAP_TYPE_UPLOAD;
	Microsoft::WRL::ComPtr<ID3D12Resource> staging;
	hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&staging));
	if (CheckDeviceLost(hr, "CreateStaticBuffer(upload)") || !staging) return nullptr;
	void* mapped = nullptr;
	if (FAILED(staging->Map(0, nullptr, &mapped)) || !mapped) return nullptr;
	std::memcpy(mapped, data, sizeInBytes);
	staging->Unmap(0, nullptr);

	staticUploadAllocator_->Reset();
	staticUploadList_->Reset(staticUploadAllocator_.Get(), nullptr);
	staticUploadList_->CopyBufferRegion(buffer.Get(), 0, staging.Get(), 0, sizeInBytes); // COMMON promotes to COPY_DEST
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition.pResource = buffer.Get();
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
	barrier.Transition.StateAfter = finalState;
	staticUploadList_->ResourceBarrier(1, &barrier);
	if (CheckDeviceLost(staticUploadList_->Close(), "CreateStaticBuffer(Close)")) return nullptr;
	ID3D12CommandList* lists[] = { staticUploadList_.Get() };
	commandQueue->ExecuteCommandLists(1, lists);
	SignalAndWaitFence(); // the staging buffer may go once the copy is done
	return isDeviceLost_ ? nullptr : buffer;
}

void DirectXCommon::FreeSrvIndex(uint32_t index)
{
	if (index == 0 || index >= kMaxSrvDescriptors || (index >= kFixedSrvBegin && index < kFixedSrvEnd)) {
		return;
	}
	// Same retirement rule as DeferRelease: frames recorded up to now may still read this descriptor
	retiredSrvIndices_.push_back({ index, fenceValue + 2, frameIndex_ + 2 });
}

void DirectXCommon::DeferRelease(Microsoft::WRL::ComPtr<IUnknown> resource)
{
	if (!resource) {
		return;
	}
	if (isDeviceLost_ || !device || !fence) {
		resource.Reset();
		return;
	}
	DeferredReleaseEntry entry{};
	entry.resource = std::move(resource);
	entry.retireFenceValue = fenceValue + 2;
	entry.retireFrameIndex = frameIndex_ + 2;
	deferredReleaseQueue_.push_back(std::move(entry));
}

void DirectXCommon::ProcessDeferredReleases(bool forceAll)
{
	if (deferredReleaseQueue_.empty()) {
		return;
	}
	if (forceAll || isDeviceLost_ || !fence) {
		deferredReleaseQueue_.clear();
		return;
	}
	uint64_t completedFence = fence->GetCompletedValue();
	if (completedFence == UINT64_MAX) {
		CheckDeviceLost(DXGI_ERROR_DEVICE_REMOVED, "ProcessDeferredReleases");
		deferredReleaseQueue_.clear();
		return;
	}
	auto it = std::remove_if(deferredReleaseQueue_.begin(), deferredReleaseQueue_.end(),
		[completedFence, this](const DeferredReleaseEntry& entry) {
			return completedFence >= entry.retireFenceValue && frameIndex_ >= entry.retireFrameIndex;
		});
	deferredReleaseQueue_.erase(it, deferredReleaseQueue_.end());
}

bool DirectXCommon::CheckDeviceLost(HRESULT hr, const char* context)
{
	if (isDeviceLost_) {
		return true;
	}
	HRESULT removedReason = S_OK;
	if (device) {
		removedReason = device->GetDeviceRemovedReason();
	}
	if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET ||
	    hr == DXGI_ERROR_DRIVER_INTERNAL_ERROR || removedReason != S_OK)
	{
		isDeviceLost_ = true;
		FlushDebugMessages();
		Log::GetInstance()->logOutput(std::format(
			"[D3D12 ERROR] Device Removed/Reset detected in '{}'! hr=0x{:08X}, GetDeviceRemovedReason()=0x{:08X}. Stopping rendering.\n",
			context ? context : "Unknown",
			static_cast<uint32_t>(hr),
			static_cast<uint32_t>(removedReason)));
		return true;
	}
	if (FAILED(hr)) {
		FlushDebugMessages();
		Log::GetInstance()->logOutput(std::format(
			"[D3D12 ERROR] Operation failed in '{}' with hr=0x{:08X}\n",
			context ? context : "Unknown",
			static_cast<uint32_t>(hr)));
	}
	return false;
}

void DirectXCommon::FlushDebugMessages()
{
	if (!infoQueue) {
		return;
	}
	UINT64 numMessages = infoQueue->GetNumStoredMessagesAllowedByRetrievalFilter();
	for (UINT64 i = 0; i < numMessages; ++i) {
		SIZE_T messageLength = 0;
		if (SUCCEEDED(infoQueue->GetMessage(i, nullptr, &messageLength)) && messageLength > 0) {
			std::vector<char> msgBuffer(messageLength);
			auto* msg = reinterpret_cast<D3D12_MESSAGE*>(msgBuffer.data());
			if (SUCCEEDED(infoQueue->GetMessage(i, msg, &messageLength)) && msg->pDescription) {
				Log::GetInstance()->logOutput(std::format("[D3D12 Debug] {}\n", msg->pDescription));
			}
		}
	}
	infoQueue->ClearStoredMessages();
}

void DirectXCommon::CreateFactory()
{
	//GPU
	HRESULT hr = CreateDXGIFactory(IID_PPV_ARGS(&dxgiFactory));
	assert(SUCCEEDED(hr));

}

void DirectXCommon::CreateDevice()
{
	// Create D3D12Device
	D3D_FEATURE_LEVEL featureLevels[] =
	{
		D3D_FEATURE_LEVEL_12_2,
		D3D_FEATURE_LEVEL_12_1,
		D3D_FEATURE_LEVEL_12_0,
	};
	const char* featureLevelString[] =
	{
		"12.2",
		"12.1",
		"12.0",
	};

	for (size_t i = 0; i < _countof(featureLevels); ++i)
	{
		HRESULT hr = D3D12CreateDevice(useAdapter.Get(), featureLevels[i], IID_PPV_ARGS(&device));
		if (SUCCEEDED(hr))
		{
			Log::GetInstance()->logOutput(std::format("Feature Level {}.\n", featureLevelString[i]));
			break;
		}
	}
	assert(device != nullptr);

	if (device && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&infoQueue))))
	{
#ifdef _DEBUG
		infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, TRUE);
		infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, TRUE);
		infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_WARNING, TRUE);
#endif
		D3D12_MESSAGE_ID denyIDs[] =
		{
			D3D12_MESSAGE_ID_RESOURCE_BARRIER_MISMATCHING_COMMAND_LIST_TYPE,
		};
		D3D12_MESSAGE_SEVERITY severities[] =
		{
			D3D12_MESSAGE_SEVERITY_INFO,
		};
		D3D12_INFO_QUEUE_FILTER filter{};
		filter.DenyList.NumIDs = _countof(denyIDs);
		filter.DenyList.pIDList = denyIDs;
		filter.DenyList.NumSeverities = _countof(severities);
		filter.DenyList.pSeverityList = severities;

		infoQueue->PushStorageFilter(&filter);
	}

	Log::GetInstance()->logOutput("Complete create D3D12Device!\n");
}

void DirectXCommon::CreateAdapter()
{
	ConvertStrings converter;

	// `--warp` forces Microsoft's software rasterizer (CI runners have no GPU; also handy to rule out driver bugs)
	const bool forceWarp = std::strstr(GetCommandLineA(), "--warp") != nullptr;

	for (UINT i = 0; !forceWarp &&
		dxgiFactory->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&useAdapter)) != DXGI_ERROR_NOT_FOUND;
		++i)
	{
		DXGI_ADAPTER_DESC3 adapterDesc{};
		HRESULT hr = useAdapter->GetDesc3(&adapterDesc);
		assert(SUCCEEDED(hr));

		if (!(adapterDesc.Flags & DXGI_ADAPTER_FLAG3_SOFTWARE))
		{
			std::string adapterName = converter.ConvertString(adapterDesc.Description);
			adapterName_ = adapterName;
			Log::GetInstance()->logOutput(std::format("Using GPU: {}\n", adapterName));
			break;
		}
		useAdapter = nullptr;
	}

	// No hardware adapter (or --warp): fall back to WARP instead of failing
	if (!useAdapter) {
		Microsoft::WRL::ComPtr<IDXGIAdapter> warpAdapter;
		if (SUCCEEDED(dxgiFactory->EnumWarpAdapter(IID_PPV_ARGS(&warpAdapter))) && warpAdapter) {
			warpAdapter.As(&useAdapter);
			adapterName_ = "WARP (software)";
			Log::GetInstance()->logOutput(forceWarp
				? "Using GPU: WARP software adapter (--warp)\n"
				: "Using GPU: WARP software adapter (no hardware adapter found)\n");
		}
	}
	assert(useAdapter != nullptr);
}

void DirectXCommon::CreateCommand()
{
	HRESULT hr;
	hr = device->CreateCommandQueue(&commandQueueDesc, IID_PPV_ARGS(&commandQueue));
	assert(SUCCEEDED(hr));

	for (uint32_t i = 0; i < kFramesInFlight; ++i) {
		hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&commandAllocators_[i]));
		assert(SUCCEEDED(hr));
	}

	hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, commandAllocators_[0].Get(), nullptr, IID_PPV_ARGS(&commandList));
	assert(SUCCEEDED(hr));

	hr = commandList->Close();
	assert(SUCCEEDED(hr));

	CreateFrameUploadBuffers();
}

void DirectXCommon::CreateFrameUploadBuffers()
{
	for (uint32_t i = 0; i < kFramesInFlight; ++i) {
		FrameUploadBuffer& fb = frameUpload_[i];
		fb.resource = CreateBufferResource(kFrameUploadBufferSize);
		assert(fb.resource);
		if (!fb.resource) continue;
		// Upload heaps may stay mapped for the resource's lifetime
		fb.resource->Map(0, nullptr, reinterpret_cast<void**>(&fb.cpu));
		fb.gpu = fb.resource->GetGPUVirtualAddress();
		fb.offset = 0;
	}
}

DirectXCommon::UploadAllocation DirectXCommon::AllocateUpload(size_t sizeInBytes, size_t alignment)
{
	UploadAllocation result{};
	if (sizeInBytes == 0 || isDeviceLost_) return result;
	if (alignment == 0) alignment = 1;

	FrameUploadBuffer& fb = frameUpload_[frameSlot_];
	const size_t aligned = (fb.offset + alignment - 1) / alignment * alignment;
	if (fb.cpu && aligned + sizeInBytes <= kFrameUploadBufferSize) {
		result.cpu = fb.cpu + aligned;
		result.gpu = fb.gpu + aligned;
		result.resource = fb.resource.Get();
		result.offset = aligned;
		fb.offset = aligned + sizeInBytes;
		return result;
	}

	// Frame buffer exhausted: fall back to a one-off buffer kept alive until the GPU is done with this frame
	static bool sLoggedOverflow = false;
	if (!sLoggedOverflow) {
		sLoggedOverflow = true;
		Log::GetInstance()->logOutput(std::format("[DirectXCommon] Warning: per-frame upload buffer ({} MB) exhausted; using transient buffers.\n", kFrameUploadBufferSize / (1024 * 1024)));
	}
	Microsoft::WRL::ComPtr<ID3D12Resource> transient = CreateBufferResource((sizeInBytes + alignment - 1) / alignment * alignment);
	if (!transient) return result;
	void* mapped = nullptr;
	transient->Map(0, nullptr, &mapped);
	result.cpu = mapped;
	result.gpu = transient->GetGPUVirtualAddress();
	result.resource = transient.Get();
	DeferRelease(transient);
	return result;
}

D3D12_GPU_VIRTUAL_ADDRESS DirectXCommon::UploadData(const void* data, size_t sizeInBytes, size_t alignment)
{
	UploadAllocation alloc = AllocateUpload(sizeInBytes, alignment);
	if (!alloc.cpu || !data) return 0;
	std::memcpy(alloc.cpu, data, sizeInBytes);
	return alloc.gpu;
}

void DirectXCommon::WaitForFenceValue(uint64_t value)
{
	if (!fence || value == 0) return;
	if (fence->GetCompletedValue() < value) {
		fence->SetEventOnCompletion(value, fenceEvent);
		WaitForSingleObject(fenceEvent, INFINITE);
	}
}

void DirectXCommon::CreateSwapChain(HWND hwnd)
{
	swapChainDesc.Width = kClientWidth;
	swapChainDesc.Height = kClientHeight;
	swapChainDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	swapChainDesc.SampleDesc.Count = 1;
	swapChainDesc.BufferUsage = DXGI_USAGE_BACK_BUFFER;
	swapChainDesc.BufferCount = 2;
	swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	HRESULT hr = dxgiFactory->CreateSwapChainForHwnd(commandQueue.Get(), hwnd, &swapChainDesc, nullptr, nullptr, reinterpret_cast<IDXGISwapChain1**>(swapChain.GetAddressOf()));
	assert(SUCCEEDED(hr));
	dxgiFactory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER); // Alt+Enter = the game's borderless fullscreen (WinApp), not DXGI's exclusive mode
}

void DirectXCommon::DescriptorHeap()
{
	HRESULT hr;

	// Create RTV Descriptor Heap (8 descriptors)
	D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
	rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
	rtvHeapDesc.NumDescriptors = kMaxRtvDescriptors;
	rtvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;

	hr = device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&rtvDescriptorHeap));
	assert(SUCCEEDED(hr));

	// Create Render Target Views for SwapChain BackBuffers [0, 1]
	rtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;

	for (uint32_t i = 0; i < 2; ++i)
	{
		hr = swapChain->GetBuffer(i, IID_PPV_ARGS(&swapChainResources[i]));
		assert(SUCCEEDED(hr));
	}

	CreateBackBufferRenderTargetViews();
}

void DirectXCommon::CreateBackBufferRenderTargetViews()
{
	// [0..1] sRGB views: 3D rendering writes linear colors and the hardware encodes them
	// [6..7] UNORM views: ImGui colors are already sRGB-encoded and must not be encoded twice
	D3D12_RENDER_TARGET_VIEW_DESC uiRtvDesc = rtvDesc;
	uiRtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;

	for (uint32_t i = 0; i < 2; ++i) {
		rtvHandles[i] = GetRtvCPUDescriptorHandle(i);
		device->CreateRenderTargetView(swapChainResources[i].Get(), &rtvDesc, rtvHandles[i]);

		uiRtvHandles[i] = GetRtvCPUDescriptorHandle(kUiRtvBaseIndex + i);
		device->CreateRenderTargetView(swapChainResources[i].Get(), &uiRtvDesc, uiRtvHandles[i]);
	}
}

void DirectXCommon::CreateFence()
{
	HRESULT hr = device->CreateFence(fenceValue, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
	assert(SUCCEEDED(hr));
	fenceValue = 0;
	fenceEvent = CreateEvent(NULL, FALSE, FALSE, NULL);
	assert(fenceEvent != nullptr);
}

Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> DirectXCommon::CreateDescriptorHeap(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE heapType, UINT numDescriptors, bool shaderVisible)
{
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> descriptorHeap = nullptr;
	D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc{};
	descriptorHeapDesc.Type = heapType;
	descriptorHeapDesc.NumDescriptors = numDescriptors;
	descriptorHeapDesc.Flags = shaderVisible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
	HRESULT hr = device->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&descriptorHeap));
	assert(SUCCEEDED(hr));
	return descriptorHeap;
}

Microsoft::WRL::ComPtr<ID3D12Resource> DirectXCommon::CreateDepthStencilTextureResource(ID3D12Device* device, int32_t width, int32_t height)
{
	if (isDeviceLost_ || !device) {
		return nullptr;
	}
	D3D12_RESOURCE_DESC resourceDesc{};
	resourceDesc.Width = width;
	resourceDesc.Height = height;
	resourceDesc.MipLevels = 1;
	resourceDesc.DepthOrArraySize = 1;
	resourceDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
	resourceDesc.SampleDesc.Count = 1;
	resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

	D3D12_HEAP_PROPERTIES heapProperties{};
	heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;

	D3D12_CLEAR_VALUE depthClearValue{};
	depthClearValue.DepthStencil.Depth = 1.0f;
	depthClearValue.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;

	Microsoft::WRL::ComPtr<ID3D12Resource> resource = nullptr;
	HRESULT hr = device->CreateCommittedResource(
		&heapProperties,
		D3D12_HEAP_FLAG_NONE,
		&resourceDesc,
		D3D12_RESOURCE_STATE_DEPTH_WRITE,
		&depthClearValue,
		IID_PPV_ARGS(&resource)
	);
	if (CheckDeviceLost(hr, "CreateDepthStencilTextureResource")) {
		return nullptr;
	}
	return resource;
}

void DirectXCommon::Finalize(HWND hwnd)
{
	SignalAndWaitFence();
	ProcessDeferredReleases(true);

#ifdef _DEBUG
	if (infoQueue) {
		infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_WARNING, true);
	}
#endif

#ifdef USE_IMGUI
	ImGui_ImplDX12_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();
#endif // USE_IMGUI

	CloseHandle(fenceEvent);
	CloseWindow(hwnd);
}

D3D12_CPU_DESCRIPTOR_HANDLE DirectXCommon::GetRtvCPUDescriptorHandle(uint32_t index) const
{
	if (!device || !rtvDescriptorHeap || index >= kMaxRtvDescriptors) {
		static bool s_loggedRtvOverflow = false;
		if (!s_loggedRtvOverflow) {
			s_loggedRtvOverflow = true;
			Log::GetInstance()->logOutput(std::format("[DirectXCommon] Error: RTV descriptor index {} exceeds heap size ({})!\n", index, kMaxRtvDescriptors));
		}
		return D3D12_CPU_DESCRIPTOR_HANDLE{ 0 };
	}
	D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	handle.ptr += static_cast<SIZE_T>(device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV)) * index;
	return handle;
}

D3D12_CPU_DESCRIPTOR_HANDLE DirectXCommon::GetDsvCPUDescriptorHandle(uint32_t index) const
{
	if (!device || !dsvDescriptorHeap || index >= kMaxDsvDescriptors) {
		static bool s_loggedDsvOverflow = false;
		if (!s_loggedDsvOverflow) {
			s_loggedDsvOverflow = true;
			Log::GetInstance()->logOutput(std::format("[DirectXCommon] Error: DSV descriptor index {} exceeds heap size ({})!\n", index, kMaxDsvDescriptors));
		}
		return D3D12_CPU_DESCRIPTOR_HANDLE{ 0 };
	}
	D3D12_CPU_DESCRIPTOR_HANDLE handle = dsvDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	handle.ptr += static_cast<SIZE_T>(device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV)) * index;
	return handle;
}

D3D12_CPU_DESCRIPTOR_HANDLE DirectXCommon::GetSrvCPUDescriptorHandle(uint32_t index) const
{
	if (!device || !srvDescriptorHeap || index >= kMaxSrvDescriptors) {
		static bool s_loggedSrvCpuOverflow = false;
		if (!s_loggedSrvCpuOverflow) {
			s_loggedSrvCpuOverflow = true;
			Log::GetInstance()->logOutput(std::format("[DirectXCommon] Error: SRV CPU descriptor index {} exceeds heap size ({})!\n", index, kMaxSrvDescriptors));
		}
		return D3D12_CPU_DESCRIPTOR_HANDLE{ 0 };
	}
	D3D12_CPU_DESCRIPTOR_HANDLE handle = srvDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	handle.ptr += static_cast<SIZE_T>(GetSrvDescriptorSize()) * index;
	return handle;
}

D3D12_GPU_DESCRIPTOR_HANDLE DirectXCommon::GetSrvGPUDescriptorHandle(uint32_t index) const
{
	if (!device || !srvDescriptorHeap || index >= kMaxSrvDescriptors) {
		static bool s_loggedSrvGpuOverflow = false;
		if (!s_loggedSrvGpuOverflow) {
			s_loggedSrvGpuOverflow = true;
			Log::GetInstance()->logOutput(std::format("[DirectXCommon] Error: SRV GPU descriptor index {} exceeds heap size ({})!\n", index, kMaxSrvDescriptors));
		}
		return D3D12_GPU_DESCRIPTOR_HANDLE{ 0 };
	}
	D3D12_GPU_DESCRIPTOR_HANDLE handle = srvDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
	handle.ptr += static_cast<SIZE_T>(GetSrvDescriptorSize()) * index;
	return handle;
}

void DirectXCommon::BindMainRenderTarget()
{
	if (isDeviceLost_ || !swapChain || !commandList) {
		return;
	}
	UINT backBufferIndex = swapChain->GetCurrentBackBufferIndex();
	D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = GetDsvCPUDescriptorHandle(0);
	commandList->RSSetViewports(1, &viewport);
	commandList->RSSetScissorRects(1, &scissorRect);
	commandList->OMSetRenderTargets(1, &rtvHandles[backBufferIndex], false, &dsvHandle);
}
