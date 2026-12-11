#include "render/ViewTextures.h"
#include "base/DirectXCommon.h"
#include <cassert>
#include <cstring>
#include <vector>

static_assert(DirectXCommon::kFramesInFlight == 2, "ViewTextures cache expects 2 frames in flight");
static_assert(DirectXCommon::kViewTexturesSrvCount == ViewTextures::kMaxViews * DirectXCommon::kFramesInFlight * ViewTextures::kSlotCount);

ViewTextures::~ViewTextures()
{
	if (dxCommon_) {
		if (neutralNormal_) dxCommon_->DeferRelease(neutralNormal_);
		if (neutralBlack_) dxCommon_->DeferRelease(neutralBlack_);
		if (neutralWhiteDepth_) dxCommon_->DeferRelease(neutralWhiteDepth_);
	}
	neutralNormal_.Reset();
	neutralBlack_.Reset();
	neutralWhiteDepth_.Reset();
}

Microsoft::WRL::ComPtr<ID3D12Resource> ViewTextures::CreateNeutralTexture(
	ID3D12GraphicsCommandList* cmdList,
	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& uploads,
	DXGI_FORMAT format,
	const void* pixelData,
	uint32_t pixelBytes)
{
	ID3D12Device* device = dxCommon_->GetDevice();
	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = 1;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = format;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

	D3D12_HEAP_PROPERTIES defaultHeap{};
	defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
	Microsoft::WRL::ComPtr<ID3D12Resource> tex;
	HRESULT hr = device->CreateCommittedResource(
		&defaultHeap, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&tex));
	if (dxCommon_->CheckDeviceLost(hr, "ViewTextures::CreateNeutralTexture") || !tex) return nullptr;

	D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
	UINT64 totalBytes = 0;
	device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &totalBytes);

	Microsoft::WRL::ComPtr<ID3D12Resource> upload = dxCommon_->CreateBufferResource(static_cast<size_t>(totalBytes));
	if (!upload) return nullptr;
	void* mapped = nullptr;
	if (SUCCEEDED(upload->Map(0, nullptr, &mapped)) && mapped) {
		std::memset(mapped, 0, static_cast<size_t>(totalBytes));
		std::memcpy(mapped, pixelData, pixelBytes);
		upload->Unmap(0, nullptr);
	}

	D3D12_TEXTURE_COPY_LOCATION dst{};
	dst.pResource = tex.Get();
	dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	dst.SubresourceIndex = 0;

	D3D12_TEXTURE_COPY_LOCATION src{};
	src.pResource = upload.Get();
	src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	src.PlacedFootprint = footprint;
	cmdList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition.pResource = tex.Get();
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	cmdList->ResourceBarrier(1, &barrier);

	uploads.push_back(std::move(upload));
	return tex;
}

void ViewTextures::Initialize(DirectXCommon* dxCommon)
{
	dxCommon_ = dxCommon;
	cache_ = {};
	if (!dxCommon_ || dxCommon_->IsDeviceLost() || !dxCommon_->GetDevice()) return;

	ID3D12Device* device = dxCommon_->GetDevice();
	Microsoft::WRL::ComPtr<ID3D12CommandAllocator> alloc;
	Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
	if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc)))) return;
	if (FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&list)))) return;

	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> uploads;
	// Neutral normal: octahedral (0.5, 0.5) = view-space (0, 0, +1), roughness 0.5, flags 0 (no surface)
	const uint8_t normalPixel[4] = { 128, 128, 128, 0 };
	const uint8_t blackPixel[4] = { 0, 0, 0, 0 };
	const float depthPixel = 1.0f;

	neutralNormal_ = CreateNeutralTexture(list.Get(), uploads, DXGI_FORMAT_R8G8B8A8_UNORM, normalPixel, sizeof(normalPixel));
	neutralBlack_ = CreateNeutralTexture(list.Get(), uploads, DXGI_FORMAT_R8G8B8A8_UNORM, blackPixel, sizeof(blackPixel));
	neutralWhiteDepth_ = CreateNeutralTexture(list.Get(), uploads, DXGI_FORMAT_R32_FLOAT, &depthPixel, sizeof(depthPixel));

	list->Close();
	ID3D12CommandList* lists[] = { list.Get() };
	dxCommon_->GetCommandQueue()->ExecuteCommandLists(1, lists);
	dxCommon_->SignalAndWaitFence();

	// Pre-populate every (view, frameSlot) block with neutral descriptors so no slot is ever uninitialized
	const Bindings empty{};
	for (uint32_t v = 0; v < kMaxViews; ++v) {
		for (uint32_t f = 0; f < DirectXCommon::kFramesInFlight; ++f) {
			const uint32_t baseSrv = DirectXCommon::kViewTexturesSrvBase + (v * DirectXCommon::kFramesInFlight + f) * kSlotCount;
			for (uint32_t s = 0; s < kSlotCount; ++s) {
				ID3D12Resource* res = nullptr;
				DXGI_FORMAT fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
				if (s == static_cast<uint32_t>(SceneGbuffer::ViewTextureSlot::SceneNormals)) {
					res = neutralNormal_.Get();
					fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
				} else if (s == static_cast<uint32_t>(SceneGbuffer::ViewTextureSlot::OpaqueDepth) ||
					s == static_cast<uint32_t>(SceneGbuffer::ViewTextureSlot::CharacterDepth)) {
					res = neutralWhiteDepth_.Get();
					fmt = DXGI_FORMAT_R32_FLOAT;
				} else {
					res = neutralBlack_.Get();
					fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
				}
				if (!res) continue;
				D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
				srvDesc.Format = fmt;
				srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
				srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
				srvDesc.Texture2D.MipLevels = 1;
				device->CreateShaderResourceView(res, &srvDesc, dxCommon_->GetSrvCPUDescriptorHandle(baseSrv + s));
				cache_[v][f][s] = { res, fmt };
			}
		}
	}
	(void)empty;
}

D3D12_GPU_DESCRIPTOR_HANDLE ViewTextures::Bind(uint32_t viewIndex, const Bindings& bindings)
{
	if (!dxCommon_ || dxCommon_->IsDeviceLost() || !dxCommon_->GetDevice()) return {};
	if (viewIndex >= kMaxViews) viewIndex = kMaxViews - 1;

	const uint32_t frameSlot = dxCommon_->GetFrameSlot();
	const uint32_t baseSrv = DirectXCommon::kViewTexturesSrvBase + (viewIndex * DirectXCommon::kFramesInFlight + frameSlot) * kSlotCount;
	ID3D12Device* device = dxCommon_->GetDevice();

	for (uint32_t s = 0; s < kSlotCount; ++s) {
		ID3D12Resource* res = bindings.resources[s];
		DXGI_FORMAT fmt = bindings.formats[s];
		if (!res) {
			if (s == static_cast<uint32_t>(SceneGbuffer::ViewTextureSlot::SceneNormals)) {
				res = neutralNormal_.Get();
				fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
			} else if (s == static_cast<uint32_t>(SceneGbuffer::ViewTextureSlot::OpaqueDepth) ||
				s == static_cast<uint32_t>(SceneGbuffer::ViewTextureSlot::CharacterDepth)) {
				res = neutralWhiteDepth_.Get();
				fmt = DXGI_FORMAT_R32_FLOAT;
			} else {
				res = neutralBlack_.Get();
				fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
			}
		}
		if (!res) continue;
		SlotState& cached = cache_[viewIndex][frameSlot][s];
		if (cached.resource == res && cached.format == fmt) continue;

		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
		srvDesc.Format = fmt;
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MipLevels = static_cast<UINT>(res->GetDesc().MipLevels);
		device->CreateShaderResourceView(res, &srvDesc, dxCommon_->GetSrvCPUDescriptorHandle(baseSrv + s));
		cached = { res, fmt };
	}
	return dxCommon_->GetSrvGPUDescriptorHandle(baseSrv);
}

D3D12_GPU_DESCRIPTOR_HANDLE ViewTextures::GetNeutralTable()
{
	if (!dxCommon_ || dxCommon_->IsDeviceLost()) return {};
	const Bindings empty{};
	return Bind(kNeutralViewIndex, empty);
}
