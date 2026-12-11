#pragma once
#include <d3d12.h>
#include <wrl.h>
#include <array>
#include <cstdint>
#include <vector>
#include "render/SceneGbuffer.h"

class DirectXCommon;

/// Per-view contiguous 8-SRV descriptor table shared by Object3d (t0..t7, space2) and PostProcess (t0..t7, space1).
/// Unused slots point at 1x1 neutral textures (flat normal (0,0,1), black, white depth = 1).
class ViewTextures {
public:
	static constexpr uint32_t kSlotCount = static_cast<uint32_t>(SceneGbuffer::ViewTextureSlot::Count);
	static constexpr uint32_t kMaxViews = 5; // 0 = Scene post, 1 = Game post, 2 = Neutral fallback, 3 = Scene opaque, 4 = Game opaque
	static constexpr uint32_t kNeutralViewIndex = 2;
	static constexpr uint32_t kOpaqueViewBase = 3;

	struct Bindings {
		std::array<ID3D12Resource*, kSlotCount> resources{};
		std::array<DXGI_FORMAT, kSlotCount> formats{};

		void Set(SceneGbuffer::ViewTextureSlot slot, ID3D12Resource* resource, DXGI_FORMAT format) {
			const size_t i = static_cast<size_t>(slot);
			resources[i] = resource;
			formats[i] = format;
		}
	};

	~ViewTextures();

	void Initialize(DirectXCommon* dxCommon);
	/// Writes the current frame-slot's contiguous 8-SRV block for `viewIndex` and returns its GPU handle.
	D3D12_GPU_DESCRIPTOR_HANDLE Bind(uint32_t viewIndex, const Bindings& bindings);
	/// Returns a valid contiguous 8-SRV table filled exclusively with neutral fallback textures.
	D3D12_GPU_DESCRIPTOR_HANDLE GetNeutralTable();

private:
	struct SlotState {
		ID3D12Resource* resource = nullptr;
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	};

	Microsoft::WRL::ComPtr<ID3D12Resource> CreateNeutralTexture(
		ID3D12GraphicsCommandList* cmdList,
		std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& uploads,
		DXGI_FORMAT format,
		const void* pixelData,
		uint32_t pixelBytes);

	DirectXCommon* dxCommon_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12Resource> neutralNormal_;     // R8G8B8A8_UNORM (128, 128, 128, 0) -> oct (0,0,1), rough 0.5, flags 0
	Microsoft::WRL::ComPtr<ID3D12Resource> neutralBlack_;      // R8G8B8A8_UNORM (0, 0, 0, 0)
	Microsoft::WRL::ComPtr<ID3D12Resource> neutralWhiteDepth_; // R32_FLOAT (1.0f)
	// Per (view, frameSlot) cache of what was last written into the shader-visible SRV block
	std::array<std::array<std::array<SlotState, kSlotCount>, 2>, kMaxViews> cache_{};
};
