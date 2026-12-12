#pragma once
#include <d3d12.h>
#include <wrl.h>
#include <cstdint>
#include <string>
#include <vector>
#include "math/Vector3.h"
#include "math/Vector4.h"
#include "math/Matrix4x4.h"
#include "render/ProceduralSkyMath.h"

enum class SkyboxMode {
	Gradient = 0,
	SolidColor = 1,
	Cubemap = 2,
	Procedural = 3
};

struct SkyboxConstants {
	Matrix4x4 invViewProj;        // 64 bytes
	Vector4 topColor;             // 16 bytes
	Vector4 horizonColor;         // 16 bytes
	Vector4 bottomColor;          // 16 bytes
	Vector4 solidColor;           // 16 bytes
	float rotation = 0.0f;        // 4 bytes
	float exposure = 1.0f;        // 4 bytes
	int32_t mode = 0;             // 4 bytes (0: Gradient, 1: SolidColor, 2: Cubemap, 3: Procedural)
	float time = 0.0f;            // 4 bytes
	Vector4 sunDirection = { 0.0f, 1.0f, 0.0f, 1.0f };     // xyz = dir toward sun, w = starsIntensity
	Vector4 moonDirection = { 0.0f, -1.0f, 0.0f, 1.0f };   // xyz = dir toward moon, w = moonSize
	Vector4 proceduralParams = { 0.5f, 1.0f, 1.0f, 0.0f }; // x = moonPhase, y = rayleigh, z = mie, w = hasStarTexture
	Vector4 groundAlbedoAndPad = { 0.3f, 0.3f, 0.3f, 0.0f };
};

class DirectXCommon;
class DXCManager;
class Camera;

class Skybox {
public:
	Skybox() = default;
	~Skybox();

	void Initialize(DirectXCommon* dxCommon, DXCManager* dxc);
	/// Hot-reloads Skybox.VS/PS and the 4 procedural atmosphere compute shaders; keeps old PSOs on failure.
	bool Reload(DXCManager* dxc, const std::wstring& shaderDir, std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired, std::string* error);
	bool LoadCubemap(const std::string& filePath);
	bool LoadStarTexture(const std::string& filePath);

	/// Rebuilds Transmittance + MultiScatter LUTs when atmosphere parameters changed, and updates the Sky-View LUT.
	/// No-op when mode != Procedural.
	void UpdateAtmosphere(ID3D12GraphicsCommandList* cmdList, const Vector3& sunDirection, float gameTime, const Vector3& cameraPos);
	/// Updates the per-view 32x32x32 aerial perspective + height fog froxel volume for `camera`.
	/// No-op when mode != Procedural.
	void UpdateAerialPerspective(ID3D12GraphicsCommandList* cmdList, const Camera& camera);

	void Draw(ID3D12GraphicsCommandList* cmdList, const Camera& camera);
	// The sky into the bound HDR target without a depth buffer (environment capture)
	void DrawToTarget(ID3D12GraphicsCommandList* cmdList, const Matrix4x4& invViewProj);
	SkyboxConstants BuildConstants(const Matrix4x4& invViewProj) const;
	/// Content hash for EnvironmentProbe rebake checks (quantizes time-of-day to 0.05 h steps, ignores star twinkle time).
	uint64_t GetProbeKey() const;

	SkyboxMode GetMode() const { return mode_; }
	void SetMode(SkyboxMode mode) { mode_ = mode; }

	const Vector4& GetTopColor() const { return topColor_; }
	void SetTopColor(const Vector4& col) { topColor_ = col; }

	const Vector4& GetHorizonColor() const { return horizonColor_; }
	void SetHorizonColor(const Vector4& col) { horizonColor_ = col; }

	const Vector4& GetBottomColor() const { return bottomColor_; }
	void SetBottomColor(const Vector4& col) { bottomColor_ = col; }

	const Vector4& GetSolidColor() const { return solidColor_; }
	void SetSolidColor(const Vector4& col) { solidColor_ = col; }

	const std::string& GetCubemapPath() const { return cubemapPath_; }
	void SetCubemapPath(const std::string& path) { cubemapPath_ = path; }

	float GetRotation() const { return rotation_; }
	void SetRotation(float r) { rotation_ = r; }

	float GetExposure() const { return exposure_; }
	void SetExposure(float e) { exposure_ = e; }

	bool HasValidCubemap() const { return hasValidCubemap_; }
	uint32_t GetCubemapTextureHandle() const { return cubemapTextureHandle_; }

	const ProceduralSkySettings& GetProcedural() const { return procedural_; }
	ProceduralSkySettings& GetProcedural() { return procedural_; }
	void SetProcedural(const ProceduralSkySettings& settings);
	void SetSunDirection(const Vector3& unitDirTowardSun);
	const Vector3& GetSunDirection() const { return sunDirection_; }
	D3D12_GPU_DESCRIPTOR_HANDLE GetAerialPerspectiveSrv() const { return aerialSrv_; }
	float GetAerialMaxDistance() const { return ProceduralSkyMath::kAerialMaxDistanceMeters; }

private:
	struct AtmosphereComputeConstants {
		Vector4 sunDirAndTime;
		Vector4 atmoStrengths;      // x = rayleigh, y = mie, z = aerialMaxDist, w = heightFogStart
		Vector4 groundAndFog;       // xyz = groundAlbedo, w = heightFogDensity
		Vector4 cameraPosAndFalloff;// xyz = cameraPos, w = heightFogFalloff
		Matrix4x4 invViewProj;
	};

	void CreateRootSignature();
	void CreatePSO(DXCManager* dxc);
	void CreateAtmosphereResources(DXCManager* dxc);
	void DrawWith(ID3D12GraphicsCommandList* cmdList, ID3D12PipelineState* pso, const Matrix4x4& invViewProj);

	DirectXCommon* dxCommon_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> psoNoDepth_;

	// Procedural atmosphere compute pipelines & LUTs (Hillaire-style)
	Microsoft::WRL::ComPtr<ID3D12RootSignature> atmoComputeRootSignature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> transmittancePso_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> multiScatterPso_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> skyViewPso_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> aerialPerspectivePso_;

	Microsoft::WRL::ComPtr<ID3D12Resource> transmittanceLut_;  // 256x64
	Microsoft::WRL::ComPtr<ID3D12Resource> multiScatterLut_;   // 32x32
	Microsoft::WRL::ComPtr<ID3D12Resource> skyViewLut_;        // 192x108
	Microsoft::WRL::ComPtr<ID3D12Resource> aerialPerspectiveLut_; // 32x32x32 Texture3D

	uint32_t transmittanceSrvIdx_ = 0xFFFFFFFFu;
	uint32_t transmittanceUavIdx_ = 0xFFFFFFFFu;
	uint32_t multiScatterSrvIdx_ = 0xFFFFFFFFu;
	uint32_t multiScatterUavIdx_ = 0xFFFFFFFFu;
	uint32_t skyViewSrvIdx_ = 0xFFFFFFFFu;
	uint32_t skyViewUavIdx_ = 0xFFFFFFFFu;
	uint32_t aerialSrvIdx_ = 0xFFFFFFFFu;
	uint32_t aerialUavIdx_ = 0xFFFFFFFFu;

	D3D12_GPU_DESCRIPTOR_HANDLE transmittanceSrv_{};
	D3D12_GPU_DESCRIPTOR_HANDLE transmittanceUav_{};
	D3D12_GPU_DESCRIPTOR_HANDLE multiScatterSrv_{};
	D3D12_GPU_DESCRIPTOR_HANDLE multiScatterUav_{};
	D3D12_GPU_DESCRIPTOR_HANDLE skyViewSrv_{};
	D3D12_GPU_DESCRIPTOR_HANDLE skyViewUav_{};
	D3D12_GPU_DESCRIPTOR_HANDLE aerialSrv_{};
	D3D12_GPU_DESCRIPTOR_HANDLE aerialUav_{};

	bool atmoDirty_ = true;
	float lastBakedRayleigh_ = -1.0f;
	float lastBakedMie_ = -1.0f;
	Vector3 lastBakedGround_ = { -1.0f, -1.0f, -1.0f };

	SkyboxMode mode_ = SkyboxMode::Gradient;
	Vector4 topColor_ = { 0.22f, 0.45f, 0.78f, 1.0f };
	Vector4 horizonColor_ = { 0.72f, 0.82f, 0.92f, 1.0f };
	Vector4 bottomColor_ = { 0.35f, 0.37f, 0.40f, 1.0f };
	Vector4 solidColor_ = { 0.157f, 0.157f, 0.157f, 1.0f };
	std::string cubemapPath_ = "Resources/skybox.dds";
	float rotation_ = 0.0f;
	float exposure_ = 1.0f;

	ProceduralSkySettings procedural_{};
	Vector3 sunDirection_ = { 0.0f, 0.819f, 0.574f };
	float gameTime_ = 0.0f;

	uint32_t cubemapTextureHandle_ = 0;
	bool hasValidCubemap_ = false;
	uint32_t starTextureHandle_ = 0;
	bool hasValidStarTexture_ = false;
};
