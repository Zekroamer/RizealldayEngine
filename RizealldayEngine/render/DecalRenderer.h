#pragma once
#include "math/Matrix4x4.h"
#include "math/Vector4.h"
#include <d3d12.h>
#include <wrl.h>
#include <cstdint>
#include <string>
#include <vector>

class DirectXCommon;
class DXCManager;
class Camera;
class LightGroup;

struct DecalDraw {
	Matrix4x4 world;  // a unit box in this space is painted; the picture lies on its XZ plane
	Vector4 color;
	uint32_t textureHandle = 0;
	uint32_t normalMapHandle = 0; // optional normal map (0 = none)
	float edgeFade = 0.3f;
	float angleFadeDegrees = 60.0f; // fade out on surfaces steeper than this relative to Y projection axis
	float roughness = 0.7f;
	bool lit = true;
	bool additive = false;
};

/// Projects textures onto the scene using its depth buffer and Scene G-buffer normals.
/// Supports shared Object3d scene lighting (sun + shadow + clustered lights + ambient) and steep-angle fade.
class DecalRenderer {
public:
	static DecalRenderer* GetInstance();
	void Initialize(DirectXCommon* dxCommon, DXCManager* dxc);
	void Finalize();
	/// Hot-reloads Decal.VS and Decal.PS (alpha + additive PSOs); keeps old PSOs on failure.
	bool Reload(DXCManager* dxc, const std::wstring& shaderDir, std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired, std::string* error);
	void Draw(
		ID3D12GraphicsCommandList* cmdList,
		const Camera& camera,
		D3D12_GPU_DESCRIPTOR_HANDLE depth,
		D3D12_GPU_DESCRIPTOR_HANDLE sceneNormals,
		LightGroup* lights,
		D3D12_GPU_DESCRIPTOR_HANDLE shadowMap,
		D3D12_GPU_DESCRIPTOR_HANDLE localShadows,
		D3D12_GPU_DESCRIPTOR_HANDLE environmentCube,
		uint32_t width,
		uint32_t height,
		const std::vector<DecalDraw>& decals);

private:
	DirectXCommon* dxCommon_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> signature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> alphaPso_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> additivePso_;
	Microsoft::WRL::ComPtr<ID3D12Resource> neutralNormalTex_; // 1x1 zero-alpha fallback when G-buffer is off
	uint32_t neutralNormalSrvIdx_ = 0xFFFFFFFFu;
	D3D12_GPU_DESCRIPTOR_HANDLE neutralNormalSrv_{};
};
