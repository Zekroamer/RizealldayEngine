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
	ID3D12Resource* GetResource() const { return textureResource_.Get(); }

private:
	void CreateResource();
	void CreateViews(uint32_t dsvIndex, uint32_t srvIndex);
	void CreatePipeline(DXCManager* dxc, ID3D12RootSignature* rootSignature);

	DirectXCommon* dxCommon_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12Resource> textureResource_;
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

	D3D12_VIEWPORT viewport_{};
	D3D12_RECT scissorRect_{};
	D3D12_RESOURCE_STATES currentState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
};
