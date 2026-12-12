#pragma once
#include <d3d12.h>
#include <wrl.h>
#include <cstdint>
#include <string>
#include <vector>
#include <dxcapi.h>
#include "math/Matrix4x4.h"
#include "math/Vector3.h"

class DirectXCommon;
class DXCManager;

class ShadowMap
{
public:
	// An atlas of 2 x 2 tiles, one per cascade
	static const uint32_t kTileSize = 2048;
	static const uint32_t kShadowMapWidth = kTileSize * 2;
	static const uint32_t kShadowMapHeight = kTileSize * 2;
	// Dedicated 2 x 2 spot shadow atlas (up to 4 nearest shadowed spot lights) + 512^2 point cube shadow map
	static const uint32_t kMaxSpotShadows = 4;
	static const uint32_t kSpotTileSize = 1024;
	static const uint32_t kSpotAtlasWidth = kSpotTileSize * 2;
	static const uint32_t kSpotAtlasHeight = kSpotTileSize * 2;
	static const uint32_t kPointFaceSize = 512;

	ShadowMap() = default;
	~ShadowMap();

	void Initialize(
		DirectXCommon* dxCommon,
		DXCManager* dxc,
		ID3D12RootSignature* rootSignature,
		uint32_t dsvIndex = 3,
		uint32_t srvIndex = 130
	);

	void BeginShadowPass(ID3D12GraphicsCommandList* cmdList);
	void EndShadowPass(ID3D12GraphicsCommandList* cmdList);
	void SetCascadeTile(ID3D12GraphicsCommandList* cmdList, int cascade);

	void BeginSpotShadowPass(ID3D12GraphicsCommandList* cmdList);
	void SetSpotTile(ID3D12GraphicsCommandList* cmdList, int slot);
	void EndSpotShadowPass(ID3D12GraphicsCommandList* cmdList);

	void BeginPointShadowPass(ID3D12GraphicsCommandList* cmdList);
	void SetPointFace(ID3D12GraphicsCommandList* cmdList, int face);
	void EndPointShadowPass(ID3D12GraphicsCommandList* cmdList);

	ID3D12PipelineState* GetPipelineState() const { return pipelineState_.Get(); }
	ID3D12PipelineState* GetInstancedPipelineState() const { return instancedPipelineState_.Get(); }
	/// Zero-bias depth-only PSOs sharing Shadow.VS / Shadow.Instanced.VS (used by the character depth prepass).
	ID3D12PipelineState* GetDepthPrepassPipelineState() const { return depthPrepassPso_.Get(); }
	ID3D12PipelineState* GetDepthPrepassInstancedPipelineState() const { return depthPrepassInstancedPso_.Get(); }
	ID3D12RootSignature* GetRootSignature() const { return rootSignature_.Get(); }
	/// Hot-reloads Shadow.VS and Shadow.Instanced.VS (all 4 depth PSOs); keeps old PSOs on failure.
	bool Reload(DXCManager* dxc, const std::wstring& shaderDir, std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired, std::string* error);
	/// A caster PSO with this vertex shader and a pixel shader that clips (Mesh-domain graphs that cut holes);
	/// same depth bias, format and input layout as the plain one
	Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateCasterPso(IDxcBlob* vs, IDxcBlob* ps) const;

	D3D12_CPU_DESCRIPTOR_HANDLE GetDsvCPUHandle() const { return dsvHandle_; }
	D3D12_GPU_DESCRIPTOR_HANDLE GetSrvGPUHandle() const { return srvGpuHandle_; }
	D3D12_CPU_DESCRIPTOR_HANDLE GetSrvCPUHandle() const { return srvCpuHandle_; }
	/// Contiguous 2-SRV table: t11 = spot shadow 2x2 atlas (Texture2D), t12 = point shadow cube (TextureCube).
	D3D12_GPU_DESCRIPTOR_HANDLE GetLocalShadowsSrvGPUHandle() const { return spotSrvGpuHandle_; }
	ID3D12Resource* GetResource() const { return textureResource_.Get(); }

private:
	void CreateResource();
	void CreateViews(uint32_t dsvIndex, uint32_t srvIndex);
	void CreatePipeline(DXCManager* dxc, ID3D12RootSignature* rootSignature);

	DirectXCommon* dxCommon_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12Resource> textureResource_;
	Microsoft::WRL::ComPtr<ID3D12Resource> spotShadowResource_;
	Microsoft::WRL::ComPtr<ID3D12Resource> pointShadowResource_;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> instancedPipelineState_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> depthPrepassPso_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> depthPrepassInstancedPso_;
	D3D12_INPUT_ELEMENT_DESC inputElements_[7] = {};
	D3D12_GRAPHICS_PIPELINE_STATE_DESC casterDesc_{}; // the plain caster's description (InputLayout points at inputElements_)

	D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle_{};
	D3D12_CPU_DESCRIPTOR_HANDLE srvCpuHandle_{};
	D3D12_GPU_DESCRIPTOR_HANDLE srvGpuHandle_{};
	D3D12_CPU_DESCRIPTOR_HANDLE spotDsvHandle_{};
	D3D12_GPU_DESCRIPTOR_HANDLE spotSrvGpuHandle_{};
	D3D12_CPU_DESCRIPTOR_HANDLE pointDsvHandles_[6] = {};
	D3D12_GPU_DESCRIPTOR_HANDLE pointSrvGpuHandle_{};

	D3D12_VIEWPORT viewport_{};
	D3D12_RECT scissorRect_{};
	D3D12_RESOURCE_STATES currentState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
	D3D12_RESOURCE_STATES spotState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	D3D12_RESOURCE_STATES pointState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
};
