#pragma once
#include <d3d12.h>
#include <wrl.h>
#include <cstdint>
#include <string>
#include <vector>
#include "math/Matrix4x4.h"
#include "math/Vector3.h"
#include "math/Vector4.h"

class DirectXCommon;
class DXCManager;
class Camera;
class LightGroup;
class ShadowMap;

/// One local box fog volume uploaded to VolumetricFog::Render (Ticket 24).
/// `invWorld` transforms world space into the unit cube [-0.5, +0.5]^3.
struct FogVolumeGPU {
	Matrix4x4 invWorld{};
	Vector3 color{ 0.85f, 0.88f, 0.92f };
	float density = 0.25f;
	Vector3 pad{ 0.0f, 0.0f, 0.0f };
	float edgeFade = 0.15f;
};
static_assert(sizeof(FogVolumeGPU) == 96, "Keep FogVolumeGPU layout in sync with VolumetricFog.Inject.CS.hlsl");

struct VolumetricFogSettings {
	float density = 0.02f;
	float anisotropy = 0.5f;
	float distance = 60.0f;
	float sunScattering = 1.0f;
	float localScattering = 1.0f;
	Vector3 fogColor{ 0.7f, 0.75f, 0.8f };
	float fogHeight = 0.0f;
	float fogHeightFalloff = 0.1f;
	float historyBlend = 0.85f;
};

/// Froxel-grid volumetric fog & light shafts (Ticket 24). Pure engine module (no GameObject dependency).
/// Allocates its 3D textures lazily on first enabled Render so scenes with volumetric fog off cost 0 MB / 0 ms.
class VolumetricFog {
public:
	static constexpr uint32_t kGridX = 160;
	static constexpr uint32_t kGridY = 90;
	static constexpr uint32_t kGridZ = 64;
	static constexpr size_t kMaxVolumes = 32;

	~VolumetricFog();
	void Initialize(DirectXCommon* dxCommon, DXCManager* dxc);
	bool Reload(DXCManager* dxc, const std::wstring& shaderDir,
		std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired, std::string* error);

	/// Drops temporal reprojection history (call on scene load, camera cut, or toggling volumetric fog back on).
	void ResetHistory() { historyValid_ = false; }

	/// Dispatches inject + temporal reprojection + front-to-back integration for one camera view.
	/// Returns true when the integrated 3D SRV is ready to bind in PostProcess::SetVolumetricFog.
	bool Render(ID3D12GraphicsCommandList* cmdList, const Camera& camera, LightGroup& lights, ShadowMap& shadowMap,
		const VolumetricFogSettings& settings, const std::vector<FogVolumeGPU>& volumes);

	D3D12_GPU_DESCRIPTOR_HANDLE GetIntegratedSrv() const { return integratedSrv_; }
	float GetNearZ() const { return lastNearZ_; }
	float GetMaxDistance() const { return lastMaxDistance_; }

private:
	void CreateRootSignature();
	bool EnsureVolumesAllocated();
	void ReleaseVolumes();

	DirectXCommon* dxCommon_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> injectPso_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> integratePso_;

	// Ping-pong injection volumes (history + current) and integrated volume
	Microsoft::WRL::ComPtr<ID3D12Resource> injectTex_[2];
	uint32_t injectSrvIdx_[2] = { 0xFFFFFFFFu, 0xFFFFFFFFu };
	uint32_t injectUavIdx_[2] = { 0xFFFFFFFFu, 0xFFFFFFFFu };
	D3D12_GPU_DESCRIPTOR_HANDLE injectSrv_[2]{};
	D3D12_GPU_DESCRIPTOR_HANDLE injectUav_[2]{};

	Microsoft::WRL::ComPtr<ID3D12Resource> integratedTex_;
	uint32_t integratedSrvIdx_ = 0xFFFFFFFFu;
	uint32_t integratedUavIdx_ = 0xFFFFFFFFu;
	D3D12_GPU_DESCRIPTOR_HANDLE integratedSrv_{};
	D3D12_GPU_DESCRIPTOR_HANDLE integratedUav_{};

	uint32_t historyIndex_ = 0;
	bool historyValid_ = false;
	Matrix4x4 prevViewProj_{};
	Vector4 prevViewDepthRow_{ 0.0f, 0.0f, 1.0f, 0.0f };
	float lastNearZ_ = 0.1f;
	float lastMaxDistance_ = 60.0f;
};
