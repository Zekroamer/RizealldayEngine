#include "base/RenderTexture.h"
#include "base/DirectXCommon.h"
#include "base/Log.h"
#include "render/SceneGbuffer.h"
#include <cassert>
#include <cstring>
#include <format>
#include <utility>

RenderTexture::~RenderTexture()
{
	if (dxCommon_) {
		if (colorResource_) dxCommon_->DeferRelease(colorResource_);
		if (depthResource_) dxCommon_->DeferRelease(depthResource_);
		if (normalResource_) dxCommon_->DeferRelease(normalResource_);
		if (ambientResource_) dxCommon_->DeferRelease(ambientResource_);
		if (motionResource_) dxCommon_->DeferRelease(motionResource_);
		if (opaqueColorCopy_) dxCommon_->DeferRelease(opaqueColorCopy_);
		if (opaqueDepthCopy_) dxCommon_->DeferRelease(opaqueDepthCopy_);
		if (characterDepthResource_) dxCommon_->DeferRelease(characterDepthResource_);
		if (normalSrvIndex_ != DirectXCommon::kInvalidSrvIndex) {
			dxCommon_->FreeSrvIndex(normalSrvIndex_);
			normalSrvIndex_ = DirectXCommon::kInvalidSrvIndex;
		}
	}
	colorResource_.Reset();
	depthResource_.Reset();
	normalResource_.Reset();
	ambientResource_.Reset();
	motionResource_.Reset();
	opaqueColorCopy_.Reset();
	opaqueDepthCopy_.Reset();
	characterDepthResource_.Reset();
}

void RenderTexture::SetClearColor(const float color[4])
{
	if (!color || std::memcmp(color, clearColor_, sizeof(float) * 4) == 0) return;
	const float next[4] = { color[0], color[1], color[2], color[3] };
	if (!isInitialized_ || !dxCommon_) {
		std::memcpy(clearColor_, next, sizeof(next));
		return;
	}
	dxCommon_->SignalAndWaitFence(); // the descriptors are rewritten in place: frames in flight may still read them
	Initialize(dxCommon_, width_, height_, rtvIndex_, dsvIndex_, srvIndex_, next, hdrScene_, depthSrvIndex_); // the old resources are released once the GPU is done
}

void RenderTexture::Initialize(
	DirectXCommon* dxCommon,
	uint32_t width,
	uint32_t height,
	uint32_t rtvIndex,
	uint32_t dsvIndex,
	uint32_t srvIndex,
	const float clearColor[4],
	bool hdrScene,
	uint32_t depthSrvIndex)
{
	dxCommon_ = dxCommon;
	width_ = width;
	height_ = height;
	isInitialized_ = false;
	rtvIndex_ = rtvIndex;
	dsvIndex_ = dsvIndex;
	srvIndex_ = srvIndex;
	depthSrvIndex_ = depthSrvIndex;
	hdrScene_ = hdrScene;

	if (!dxCommon_ || dxCommon_->IsDeviceLost() || !dxCommon_->GetDevice()) {
		return;
	}

	if (clearColor) {
		std::memcpy(clearColor_, clearColor, sizeof(float) * 4);
	}

	// Validate descriptor allocations before creating GPU resources
	rtvHandle_ = dxCommon_->GetRtvCPUDescriptorHandle(rtvIndex);
	dsvHandle_ = dxCommon_->GetDsvCPUDescriptorHandle(dsvIndex);
	srvCpuHandle_ = dxCommon_->GetSrvCPUDescriptorHandle(srvIndex);
	srvGpuHandle_ = dxCommon_->GetSrvGPUDescriptorHandle(srvIndex);

	if (rtvHandle_.ptr == 0 || dsvHandle_.ptr == 0 || srvCpuHandle_.ptr == 0 || srvGpuHandle_.ptr == 0) {
		static bool s_loggedDescFail = false;
		if (!s_loggedDescFail) {
			s_loggedDescFail = true;
			Log::GetInstance()->logOutput(std::format(
				"[RenderTexture] Error: Descriptor allocation failed (RTV={}, DSV={}, SRV={}). Skipping RenderTexture init.\n",
				rtvIndex, dsvIndex, srvIndex));
		}
		return;
	}

	ID3D12Device* device = dxCommon_->GetDevice();

	if (colorResource_) {
		dxCommon_->DeferRelease(colorResource_);
		colorResource_.Reset();
	}
	if (depthResource_) {
		dxCommon_->DeferRelease(depthResource_);
		depthResource_.Reset();
	}
	if (opaqueColorCopy_) {
		dxCommon_->DeferRelease(opaqueColorCopy_);
		opaqueColorCopy_.Reset();
	}
	if (opaqueDepthCopy_) {
		dxCommon_->DeferRelease(opaqueDepthCopy_);
		opaqueDepthCopy_.Reset();
	}
	if (characterDepthResource_) {
		dxCommon_->DeferRelease(characterDepthResource_);
		characterDepthResource_.Reset();
		characterDepthDsvIndex_ = 0xFFFFFFFFu;
		characterDepthState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
	}

	// 1. Create Color Render Target Texture Resource
	D3D12_RESOURCE_DESC texDesc{};
	texDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	texDesc.Width = width_;
	texDesc.Height = height_;
	texDesc.DepthOrArraySize = 1;
	texDesc.MipLevels = 1;
	// Typeless so the 3D pass can write through an sRGB RTV while ImGui reads the same bytes through a UNORM SRV
	texDesc.Format = hdrScene ? DirectXCommon::kSceneColorFormat : DXGI_FORMAT_R8G8B8A8_TYPELESS;
	texDesc.SampleDesc.Count = 1;
	texDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	texDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

	D3D12_HEAP_PROPERTIES heapProps{};
	heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

	D3D12_CLEAR_VALUE colorClearVal{};
	colorClearVal.Format = hdrScene ? DirectXCommon::kSceneColorFormat : DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	std::memcpy(colorClearVal.Color, clearColor_, sizeof(float) * 4);

	HRESULT hr = device->CreateCommittedResource(
		&heapProps,
		D3D12_HEAP_FLAG_NONE,
		&texDesc,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
		&colorClearVal,
		IID_PPV_ARGS(&colorResource_)
	);
	if (dxCommon_->CheckDeviceLost(hr, "RenderTexture::ColorResource") || !colorResource_) {
		return;
	}
	currentState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

	// 2. Create RTV
	D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
	rtvDesc.Format = hdrScene ? DirectXCommon::kSceneColorFormat : DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
	device->CreateRenderTargetView(colorResource_.Get(), &rtvDesc, rtvHandle_);

	// 3. Create SRV (for ImGui::Image). ImGui renders into a UNORM back buffer view, so the sRGB-encoded
	//    bytes are passed through unchanged (UNORM) instead of being decoded to linear (UNORM_SRGB).
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
	srvDesc.Format = hdrScene ? DirectXCommon::kSceneColorFormat : DXGI_FORMAT_R8G8B8A8_UNORM;
	// Force alpha = 1: the viewport image must be opaque in the UI. Otherwise any pass that writes
	// alpha < 1 (particles, transparent materials, grid lines) lets the dark panel show through.
	srvDesc.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
		D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
		D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_1,
		D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_2,
		D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1);
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Texture2D.MipLevels = 1;
	device->CreateShaderResourceView(colorResource_.Get(), &srvDesc, srvCpuHandle_);

	// 4. Create Depth Stencil Resource & DSV
	D3D12_RESOURCE_DESC depthDesc{};
	depthDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	depthDesc.Width = width_;
	depthDesc.Height = height_;
	depthDesc.DepthOrArraySize = 1;
	depthDesc.MipLevels = 1;
	depthReadable_ = depthSrvIndex != DirectXCommon::kInvalidSrvIndex;
	depthInReadState_ = false;
	depthDesc.Format = depthReadable_ ? DXGI_FORMAT_R24G8_TYPELESS : DXGI_FORMAT_D24_UNORM_S8_UINT;
	depthDesc.SampleDesc.Count = 1;
	depthDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

	D3D12_CLEAR_VALUE depthClearVal{};
	depthClearVal.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
	depthClearVal.DepthStencil.Depth = 1.0f;

	hr = device->CreateCommittedResource(
		&heapProps,
		D3D12_HEAP_FLAG_NONE,
		&depthDesc,
		D3D12_RESOURCE_STATE_DEPTH_WRITE,
		&depthClearVal,
		IID_PPV_ARGS(&depthResource_)
	);
	if (dxCommon_->CheckDeviceLost(hr, "RenderTexture::DepthResource") || !depthResource_) {
		colorResource_.Reset();
		return;
	}

	D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
	dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
	dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	device->CreateDepthStencilView(depthResource_.Get(), &dsvDesc, dsvHandle_);
	if (depthReadable_) {
		D3D12_SHADER_RESOURCE_VIEW_DESC depthSrvDesc{};
		depthSrvDesc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
		depthSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		depthSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		depthSrvDesc.Texture2D.MipLevels = 1;
		device->CreateShaderResourceView(depthResource_.Get(), &depthSrvDesc, dxCommon_->GetSrvCPUDescriptorHandle(depthSrvIndex));
		depthSrvGpuHandle_ = dxCommon_->GetSrvGPUDescriptorHandle(depthSrvIndex);
	} else {
		depthSrvGpuHandle_ = srvGpuHandle_; // shaders that declare a depth texture still need a valid descriptor
	}

	// 5. Setup Viewport & Scissor
	viewport_.TopLeftX = 0.0f;
	viewport_.TopLeftY = 0.0f;
	viewport_.Width = static_cast<float>(width_);
	viewport_.Height = static_cast<float>(height_);
	viewport_.MinDepth = 0.0f;
	viewport_.MaxDepth = 1.0f;

	scissorRect_.left = 0;
	scissorRect_.top = 0;
	scissorRect_.right = static_cast<LONG>(width_);
	scissorRect_.bottom = static_cast<LONG>(height_);
	isInitialized_ = true;

	if (gbufferEnabled_) {
		CreateGbufferResources();
	}
}

void RenderTexture::EnableSceneGbuffer(uint32_t normalRtvIndex, uint32_t ambientRtvIndex, uint32_t motionRtvIndex)
{
	const bool changed = !gbufferEnabled_ || normalRtvIndex_ != normalRtvIndex || ambientRtvIndex_ != ambientRtvIndex || motionRtvIndex_ != motionRtvIndex;
	gbufferEnabled_ = true;
	normalRtvIndex_ = normalRtvIndex;
	ambientRtvIndex_ = ambientRtvIndex;
	motionRtvIndex_ = motionRtvIndex;
	if (isInitialized_ && (changed || !normalResource_ || !ambientResource_ || !motionResource_)) {
		CreateGbufferResources();
	}
}

void RenderTexture::DisableSceneGbuffer()
{
	gbufferEnabled_ = false;
	mrtBound_ = false;
	gbufferPausedForDecals_ = false;
	if (dxCommon_) {
		if (normalResource_) dxCommon_->DeferRelease(normalResource_);
		if (ambientResource_) dxCommon_->DeferRelease(ambientResource_);
		if (motionResource_) dxCommon_->DeferRelease(motionResource_);
		if (normalSrvIndex_ != DirectXCommon::kInvalidSrvIndex) {
			dxCommon_->FreeSrvIndex(normalSrvIndex_);
			normalSrvIndex_ = DirectXCommon::kInvalidSrvIndex;
		}
	}
	normalResource_.Reset();
	ambientResource_.Reset();
	motionResource_.Reset();
	normalSrvGpuHandle_ = {};
	gbufferState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
}

void RenderTexture::CreateGbufferResources()
{
	if (!isInitialized_ || !dxCommon_ || dxCommon_->IsDeviceLost() || !dxCommon_->GetDevice()) return;
	if (normalResource_) {
		dxCommon_->DeferRelease(normalResource_);
		normalResource_.Reset();
	}
	if (ambientResource_) {
		dxCommon_->DeferRelease(ambientResource_);
		ambientResource_.Reset();
	}
	if (motionResource_) {
		dxCommon_->DeferRelease(motionResource_);
		motionResource_.Reset();
	}
	normalRtvHandle_ = dxCommon_->GetRtvCPUDescriptorHandle(normalRtvIndex_);
	ambientRtvHandle_ = dxCommon_->GetRtvCPUDescriptorHandle(ambientRtvIndex_);
	motionRtvHandle_ = dxCommon_->GetRtvCPUDescriptorHandle(motionRtvIndex_);
	if (normalRtvHandle_.ptr == 0 || ambientRtvHandle_.ptr == 0 || motionRtvHandle_.ptr == 0) return;

	ID3D12Device* device = dxCommon_->GetDevice();
	D3D12_HEAP_PROPERTIES heapProps{};
	heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

	const auto makeTarget = [&](DXGI_FORMAT format, Microsoft::WRL::ComPtr<ID3D12Resource>& outRes, D3D12_CPU_DESCRIPTOR_HANDLE rtv, const char* tag) {
		D3D12_RESOURCE_DESC desc{};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		desc.Width = width_;
		desc.Height = height_;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.Format = format;
		desc.SampleDesc.Count = 1;
		desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
		desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

		D3D12_CLEAR_VALUE clearVal{};
		clearVal.Format = format;
		// Clear to (0,0,0,0): sky has flag 0 (no surface), 0 ambient, 0 motion
		HRESULT hr = device->CreateCommittedResource(
			&heapProps, D3D12_HEAP_FLAG_NONE, &desc,
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clearVal, IID_PPV_ARGS(&outRes));
		if (dxCommon_->CheckDeviceLost(hr, tag) || !outRes) return false;
		device->CreateRenderTargetView(outRes.Get(), nullptr, rtv);
		return true;
	};

	if (!makeTarget(SceneGbuffer::kNormalFormat, normalResource_, normalRtvHandle_, "RenderTexture::NormalResource") ||
		!makeTarget(SceneGbuffer::kAmbientFormat, ambientResource_, ambientRtvHandle_, "RenderTexture::AmbientResource") ||
		!makeTarget(SceneGbuffer::kMotionFormat, motionResource_, motionRtvHandle_, "RenderTexture::MotionResource")) {
		DisableSceneGbuffer();
		return;
	}
	if (normalSrvIndex_ == DirectXCommon::kInvalidSrvIndex) {
		normalSrvIndex_ = dxCommon_->AllocateSrvIndex();
	}
	if (normalSrvIndex_ != DirectXCommon::kInvalidSrvIndex) {
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
		srvDesc.Format = SceneGbuffer::kNormalFormat;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Texture2D.MipLevels = 1;
		device->CreateShaderResourceView(normalResource_.Get(), &srvDesc, dxCommon_->GetSrvCPUDescriptorHandle(normalSrvIndex_));
		normalSrvGpuHandle_ = dxCommon_->GetSrvGPUDescriptorHandle(normalSrvIndex_);
	}
	gbufferState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	mrtBound_ = false;
	gbufferPausedForDecals_ = false;
}

void RenderTexture::BeginOpaqueMrt(ID3D12GraphicsCommandList* cmdList)
{
	if (!HasSceneGbuffer() || !cmdList) return;
	if (gbufferState_ != D3D12_RESOURCE_STATE_RENDER_TARGET) {
		D3D12_RESOURCE_BARRIER barriers[3] = {};
		barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[0].Transition.pResource = normalResource_.Get();
		barriers[0].Transition.StateBefore = gbufferState_;
		barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
		barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[1].Transition.pResource = ambientResource_.Get();
		barriers[1].Transition.StateBefore = gbufferState_;
		barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
		barriers[2].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[2].Transition.pResource = motionResource_.Get();
		barriers[2].Transition.StateBefore = gbufferState_;
		barriers[2].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
		cmdList->ResourceBarrier(3, barriers);
		gbufferState_ = D3D12_RESOURCE_STATE_RENDER_TARGET;
	}
	const float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	cmdList->ClearRenderTargetView(normalRtvHandle_, zero, 0, nullptr);
	cmdList->ClearRenderTargetView(ambientRtvHandle_, zero, 0, nullptr);
	cmdList->ClearRenderTargetView(motionRtvHandle_, zero, 0, nullptr);
	const D3D12_CPU_DESCRIPTOR_HANDLE rtvs[4] = { rtvHandle_, normalRtvHandle_, ambientRtvHandle_, motionRtvHandle_ };
	cmdList->OMSetRenderTargets(4, rtvs, FALSE, &dsvHandle_);
	mrtBound_ = true;
}

void RenderTexture::EndOpaqueMrt(ID3D12GraphicsCommandList* cmdList)
{
	if (!HasSceneGbuffer() || !cmdList) {
		mrtBound_ = false;
		return;
	}
	if (mrtBound_) {
		cmdList->OMSetRenderTargets(1, &rtvHandle_, FALSE, &dsvHandle_);
		mrtBound_ = false;
	}
	if (gbufferState_ != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) {
		D3D12_RESOURCE_BARRIER barriers[3] = {};
		barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[0].Transition.pResource = normalResource_.Get();
		barriers[0].Transition.StateBefore = gbufferState_;
		barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[1].Transition.pResource = ambientResource_.Get();
		barriers[1].Transition.StateBefore = gbufferState_;
		barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		barriers[2].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[2].Transition.pResource = motionResource_.Get();
		barriers[2].Transition.StateBefore = gbufferState_;
		barriers[2].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		cmdList->ResourceBarrier(3, barriers);
		gbufferState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	}
}

bool RenderTexture::CopyOpaqueScene(ID3D12GraphicsCommandList* cmdList)
{
	if (!isInitialized_ || !dxCommon_ || dxCommon_->IsDeviceLost() || !cmdList || !colorResource_ || !depthResource_ || !depthReadable_) {
		return false;
	}
	ID3D12Device* device = dxCommon_->GetDevice();
	if (!device) return false;

	D3D12_HEAP_PROPERTIES heapProps{};
	heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;
	if (!opaqueColorCopy_) {
		D3D12_RESOURCE_DESC desc = colorResource_->GetDesc();
		desc.Flags = D3D12_RESOURCE_FLAG_NONE;
		HRESULT hr = device->CreateCommittedResource(
			&heapProps, D3D12_HEAP_FLAG_NONE, &desc,
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&opaqueColorCopy_));
		if (dxCommon_->CheckDeviceLost(hr, "RenderTexture::OpaqueColorCopy") || !opaqueColorCopy_) return false;
	}
	if (!opaqueDepthCopy_) {
		D3D12_RESOURCE_DESC desc = depthResource_->GetDesc();
		desc.Flags = D3D12_RESOURCE_FLAG_NONE;
		HRESULT hr = device->CreateCommittedResource(
			&heapProps, D3D12_HEAP_FLAG_NONE, &desc,
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&opaqueDepthCopy_));
		if (dxCommon_->CheckDeviceLost(hr, "RenderTexture::OpaqueDepthCopy") || !opaqueDepthCopy_) return false;
	}

	const D3D12_RESOURCE_STATES prevColorState = currentState_;
	const D3D12_RESOURCE_STATES prevDepthState = depthInReadState_ ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_DEPTH_WRITE;

	D3D12_RESOURCE_BARRIER pre[4] = {};
	pre[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	pre[0].Transition = { colorResource_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, prevColorState, D3D12_RESOURCE_STATE_COPY_SOURCE };
	pre[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	pre[1].Transition = { opaqueColorCopy_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST };
	pre[2].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	pre[2].Transition = { depthResource_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, prevDepthState, D3D12_RESOURCE_STATE_COPY_SOURCE };
	pre[3].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	pre[3].Transition = { opaqueDepthCopy_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST };
	cmdList->ResourceBarrier(4, pre);

	cmdList->CopyResource(opaqueColorCopy_.Get(), colorResource_.Get());
	cmdList->CopyResource(opaqueDepthCopy_.Get(), depthResource_.Get());

	D3D12_RESOURCE_BARRIER post[4] = {};
	post[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	post[0].Transition = { colorResource_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_SOURCE, prevColorState };
	post[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	post[1].Transition = { opaqueColorCopy_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE };
	post[2].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	post[2].Transition = { depthResource_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_SOURCE, prevDepthState };
	post[3].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	post[3].Transition = { opaqueDepthCopy_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE };
	cmdList->ResourceBarrier(4, post);

	++opaqueCopyCount_;
	return true;
}

bool RenderTexture::BeginCharacterDepthPass(ID3D12GraphicsCommandList* cmdList, uint32_t dsvIndex)
{
	if (!isInitialized_ || !dxCommon_ || dxCommon_->IsDeviceLost() || !cmdList) return false;
	ID3D12Device* device = dxCommon_->GetDevice();
	if (!device) return false;

	if (!characterDepthResource_ || characterDepthDsvIndex_ != dsvIndex) {
		const D3D12_CPU_DESCRIPTOR_HANDLE dsv = dxCommon_->GetDsvCPUDescriptorHandle(dsvIndex);
		if (dsv.ptr == 0) return false;
		if (characterDepthResource_) {
			dxCommon_->DeferRelease(characterDepthResource_);
			characterDepthResource_.Reset();
		}

		D3D12_RESOURCE_DESC desc{};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		desc.Width = width_;
		desc.Height = height_;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.Format = DXGI_FORMAT_R32_TYPELESS;
		desc.SampleDesc.Count = 1;
		desc.SampleDesc.Quality = 0;
		desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
		desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

		D3D12_HEAP_PROPERTIES heapProps{};
		heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

		D3D12_CLEAR_VALUE clearVal{};
		clearVal.Format = DXGI_FORMAT_D32_FLOAT;
		clearVal.DepthStencil.Depth = 1.0f;
		clearVal.DepthStencil.Stencil = 0;

		HRESULT hr = device->CreateCommittedResource(
			&heapProps, D3D12_HEAP_FLAG_NONE, &desc,
			D3D12_RESOURCE_STATE_DEPTH_WRITE, &clearVal, IID_PPV_ARGS(&characterDepthResource_));
		if (dxCommon_->CheckDeviceLost(hr, "RenderTexture::CharacterDepth") || !characterDepthResource_) {
			return false;
		}
		D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
		dsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
		dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
		dsvDesc.Flags = D3D12_DSV_FLAG_NONE;
		device->CreateDepthStencilView(characterDepthResource_.Get(), &dsvDesc, dsv);
		characterDepthDsvHandle_ = dsv;
		characterDepthDsvIndex_ = dsvIndex;
		characterDepthState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
	}

	if (characterDepthState_ != D3D12_RESOURCE_STATE_DEPTH_WRITE) {
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = characterDepthResource_.Get();
		barrier.Transition.StateBefore = characterDepthState_;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
		barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		cmdList->ResourceBarrier(1, &barrier);
		characterDepthState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
	}

	cmdList->RSSetViewports(1, &viewport_);
	cmdList->RSSetScissorRects(1, &scissorRect_);
	cmdList->OMSetRenderTargets(0, nullptr, FALSE, &characterDepthDsvHandle_);
	cmdList->ClearDepthStencilView(characterDepthDsvHandle_, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
	return true;
}

void RenderTexture::EndCharacterDepthPass(ID3D12GraphicsCommandList* cmdList)
{
	if (!characterDepthResource_ || !cmdList) return;
	if (characterDepthState_ != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) {
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = characterDepthResource_.Get();
		barrier.Transition.StateBefore = characterDepthState_;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		cmdList->ResourceBarrier(1, &barrier);
		characterDepthState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	}
}

void RenderTexture::BeginDepthRead(ID3D12GraphicsCommandList* cmdList)
{
	if (!depthReadable_ || depthInReadState_ || !depthResource_ || !cmdList) return;
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition.pResource = depthResource_.Get();
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_DEPTH_WRITE;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	cmdList->ResourceBarrier(1, &barrier);
	depthInReadState_ = true;
}

void RenderTexture::BeginColorOnlyWithDepthRead(ID3D12GraphicsCommandList* cmdList)
{
	BeginDepthRead(cmdList);
	if (HasSceneGbuffer() && gbufferState_ == D3D12_RESOURCE_STATE_RENDER_TARGET) {
		D3D12_RESOURCE_BARRIER barriers[3] = {};
		barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[0].Transition.pResource = normalResource_.Get();
		barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
		barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[1].Transition.pResource = ambientResource_.Get();
		barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
		barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		barriers[2].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[2].Transition.pResource = motionResource_.Get();
		barriers[2].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
		barriers[2].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		cmdList->ResourceBarrier(3, barriers);
		gbufferState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		gbufferPausedForDecals_ = true;
	}
	cmdList->OMSetRenderTargets(1, &rtvHandle_, false, nullptr);
}

void RenderTexture::EndColorOnlyWithDepthRead(ID3D12GraphicsCommandList* cmdList)
{
	if (depthInReadState_) {
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = depthResource_.Get();
		barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
		cmdList->ResourceBarrier(1, &barrier);
		depthInReadState_ = false;
	}
	if (gbufferPausedForDecals_ && HasSceneGbuffer() && gbufferState_ != D3D12_RESOURCE_STATE_RENDER_TARGET) {
		D3D12_RESOURCE_BARRIER barriers[3] = {};
		barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[0].Transition.pResource = normalResource_.Get();
		barriers[0].Transition.StateBefore = gbufferState_;
		barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
		barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[1].Transition.pResource = ambientResource_.Get();
		barriers[1].Transition.StateBefore = gbufferState_;
		barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
		barriers[2].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barriers[2].Transition.pResource = motionResource_.Get();
		barriers[2].Transition.StateBefore = gbufferState_;
		barriers[2].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
		cmdList->ResourceBarrier(3, barriers);
		gbufferState_ = D3D12_RESOURCE_STATE_RENDER_TARGET;
		gbufferPausedForDecals_ = false;
	}
	if (mrtBound_ && HasSceneGbuffer()) {
		const D3D12_CPU_DESCRIPTOR_HANDLE rtvs[4] = { rtvHandle_, normalRtvHandle_, ambientRtvHandle_, motionRtvHandle_ };
		cmdList->OMSetRenderTargets(4, rtvs, FALSE, &dsvHandle_);
	} else {
		cmdList->OMSetRenderTargets(1, &rtvHandle_, false, &dsvHandle_);
	}
}

void RenderTexture::BeginRender(bool clearColor)
{
	if (!isInitialized_ || !dxCommon_ || dxCommon_->IsDeviceLost() || !colorResource_ || !depthResource_) {
		return;
	}
	ID3D12GraphicsCommandList* cmdList = dxCommon_->GetCommandList();
	if (!cmdList) return;

	if (currentState_ != D3D12_RESOURCE_STATE_RENDER_TARGET) {
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = colorResource_.Get();
		barrier.Transition.StateBefore = currentState_;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
		cmdList->ResourceBarrier(1, &barrier);
		currentState_ = D3D12_RESOURCE_STATE_RENDER_TARGET;
	}

	if (depthInReadState_) {
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = depthResource_.Get();
		barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
		cmdList->ResourceBarrier(1, &barrier);
		depthInReadState_ = false;
	}

	cmdList->RSSetViewports(1, &viewport_);
	cmdList->RSSetScissorRects(1, &scissorRect_);
	mrtBound_ = false;
	cmdList->OMSetRenderTargets(1, &rtvHandle_, false, &dsvHandle_);

	if (clearColor) cmdList->ClearRenderTargetView(rtvHandle_, clearColor_, 0, nullptr);
	cmdList->ClearDepthStencilView(dsvHandle_, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
}

bool RenderTexture::RecordResourceReadback(ID3D12GraphicsCommandList* cmdList, ID3D12Resource* resource, D3D12_RESOURCE_STATES state,
	Microsoft::WRL::ComPtr<ID3D12Resource>& outBuffer, uint32_t& outRowPitch)
{
	if (!isInitialized_ || !dxCommon_ || !resource || !cmdList || state != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) {
		return false;
	}

	D3D12_RESOURCE_DESC resDesc = resource->GetDesc();
	D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
	UINT64 totalBytes = 0;
	dxCommon_->GetDevice()->GetCopyableFootprints(&resDesc, 0, 1, 0, &footprint, nullptr, nullptr, &totalBytes);

	D3D12_HEAP_PROPERTIES heapProps{};
	heapProps.Type = D3D12_HEAP_TYPE_READBACK;
	D3D12_RESOURCE_DESC bufferDesc{};
	bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	bufferDesc.Width = totalBytes;
	bufferDesc.Height = 1;
	bufferDesc.DepthOrArraySize = 1;
	bufferDesc.MipLevels = 1;
	bufferDesc.SampleDesc.Count = 1;
	bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	HRESULT hr = dxCommon_->GetDevice()->CreateCommittedResource(&heapProps, D3D12_HEAP_FLAG_NONE, &bufferDesc,
		D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&outBuffer));
	if (dxCommon_->CheckDeviceLost(hr, "RenderTexture::Readback") || !outBuffer) {
		return false;
	}

	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition.pResource = resource;
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
	cmdList->ResourceBarrier(1, &barrier);

	D3D12_TEXTURE_COPY_LOCATION src{};
	src.pResource = resource;
	src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	D3D12_TEXTURE_COPY_LOCATION dst{};
	dst.pResource = outBuffer.Get();
	dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	dst.PlacedFootprint = footprint;
	cmdList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

	std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
	cmdList->ResourceBarrier(1, &barrier);

	outRowPitch = footprint.Footprint.RowPitch;
	return true;
}

bool RenderTexture::RecordReadback(ID3D12GraphicsCommandList* cmdList, Microsoft::WRL::ComPtr<ID3D12Resource>& outBuffer, uint32_t& outRowPitch)
{
	return RecordResourceReadback(cmdList, colorResource_.Get(), currentState_, outBuffer, outRowPitch);
}

bool RenderTexture::RecordNormalReadback(ID3D12GraphicsCommandList* cmdList, Microsoft::WRL::ComPtr<ID3D12Resource>& outBuffer, uint32_t& outRowPitch)
{
	return RecordResourceReadback(cmdList, normalResource_.Get(), gbufferState_, outBuffer, outRowPitch);
}

bool RenderTexture::RecordAmbientReadback(ID3D12GraphicsCommandList* cmdList, Microsoft::WRL::ComPtr<ID3D12Resource>& outBuffer, uint32_t& outRowPitch)
{
	return RecordResourceReadback(cmdList, ambientResource_.Get(), gbufferState_, outBuffer, outRowPitch);
}

bool RenderTexture::RecordMotionReadback(ID3D12GraphicsCommandList* cmdList, Microsoft::WRL::ComPtr<ID3D12Resource>& outBuffer, uint32_t& outRowPitch)
{
	return RecordResourceReadback(cmdList, motionResource_.Get(), gbufferState_, outBuffer, outRowPitch);
}

void RenderTexture::EndRender()
{
	if (!isInitialized_ || !dxCommon_ || dxCommon_->IsDeviceLost() || !colorResource_) {
		return;
	}
	ID3D12GraphicsCommandList* cmdList = dxCommon_->GetCommandList();
	if (!cmdList) return;

	if (HasSceneGbuffer() && gbufferState_ != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) {
		EndOpaqueMrt(cmdList);
	}
	mrtBound_ = false;

	if (currentState_ != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) {
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = colorResource_.Get();
		barrier.Transition.StateBefore = currentState_;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		cmdList->ResourceBarrier(1, &barrier);
		currentState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	}
}
