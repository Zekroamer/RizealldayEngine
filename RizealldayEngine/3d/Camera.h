#pragma once
#include "math/Vector2.h"
#include "math/Vector3.h"
#include "math/Matrix4x4.h"
#include "math/MathUtil.h"
#include <d3d12.h>
#include <wrl.h>
#include <cstdint>

class DirectXCommon;

struct CameraForGPU {
	Vector3 worldPosition;
	float time = 0.0f; // seconds for Mesh-domain Material Graphs (Game time in Play, Wall clock in Edit)
	Matrix4x4 view = {};
	uint32_t debugViewMode = 0; // SceneGbuffer::ViewMode (0 = Lit, 1 = Albedo, 6 = Unlit)
	float nearClip = 0.1f;
	float farClip = 1000.0f;
	float isOrtho = 0.0f; // 1.0 = orthographic projection, 0.0 = perspective
	Matrix4x4 viewProj = {};
	uint32_t frameIndex = 0;
	uint32_t pad[3] = {};
};

class Camera {
public:
	static void StaticInitialize(DirectXCommon* dxCommon);
	static D3D12_GPU_VIRTUAL_ADDRESS GetDefaultGPUVirtualAddress();

	Camera() = default;
	~Camera() = default;

	void Initialize();
	void Update();

	const Matrix4x4& GetViewMatrix() const { return matView_; }
	const Matrix4x4& GetProjectionMatrix() const { return matProjection_; }
	const Matrix4x4& GetViewProjectionMatrix() const { return matViewProjection_; }
	const Matrix4x4& GetUnjitteredProjectionMatrix() const { return matProjectionUnjittered_; }
	const Matrix4x4& GetUnjitteredViewProjectionMatrix() const { return matViewProjectionUnjittered_; }
	const Matrix4x4& GetPrevUnjitteredViewProjectionMatrix() const { return hasPrevViewProj_ ? prevViewProjectionUnjittered_ : matViewProjectionUnjittered_; }
	void CommitPreviousViewProjection() { prevViewProjectionUnjittered_ = matViewProjectionUnjittered_; hasPrevViewProj_ = true; }
	void ResetPreviousViewProjection() { hasPrevViewProj_ = false; }

	D3D12_GPU_VIRTUAL_ADDRESS GetGPUVirtualAddress() const;

	Vector3 translation = {0.0f, 0.0f, -10.0f};
	Vector3 rotation = {0.0f, 0.0f, 0.0f};

	float fovY = 0.45f;
	float aspectRatio = 1280.0f / 720.0f;
	float nearClip = 0.1f;
	float farClip = 1000.0f;
	bool orthographic = false;
	float shaderTime = 0.0f; // what Mesh-domain Material Graphs read as time (CameraForGPU::time), set before Update()
	float orthoSize = 10.0f; // half the visible height in world units (orthographic only)
	uint32_t debugViewMode = 0; // SceneGbuffer::ViewMode (Scene view Edit debug mode, 0 = Lit)
	Vector2 jitterNdc = { 0.0f, 0.0f }; // Ticket 25: sub-pixel NDC projection jitter for TAA (0 = unjittered)

private:
	Matrix4x4 MakeProjection() const;

	static DirectXCommon* sDxCommon_;
	static CameraForGPU sDefaultData_;
	static uint64_t sDefaultUploadFrame_;
	static D3D12_GPU_VIRTUAL_ADDRESS sDefaultUploadAddress_;

	// CPU copy of the camera CB; uploaded to the per-frame upload allocator on demand
	CameraForGPU data_ = { { 0.0f, 0.0f, -10.0f }, 0.0f };
	uint64_t version_ = 0;
	mutable uint64_t uploadFrame_ = UINT64_MAX;
	mutable uint64_t uploadedVersion_ = UINT64_MAX;
	mutable D3D12_GPU_VIRTUAL_ADDRESS uploadedAddress_ = 0;

	Matrix4x4 matView_ = {};
	Matrix4x4 matProjection_ = {};
	Matrix4x4 matViewProjection_ = {};
	Matrix4x4 matProjectionUnjittered_ = {};
	Matrix4x4 matViewProjectionUnjittered_ = {};
	Matrix4x4 prevViewProjectionUnjittered_ = {};
	bool hasPrevViewProj_ = false;
};
