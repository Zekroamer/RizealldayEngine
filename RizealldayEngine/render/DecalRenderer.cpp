#include "render/DecalRenderer.h"
#include "3d/Camera.h"
#include "3d/LightGroup.h"
#include "base/DirectXCommon.h"
#include "base/DXCManager.h"
#include "base/Log.h"
#include "base/TextureManager.h"
#include "math/MathUtil.h"
#include <algorithm>
#include <cassert>
#include <cmath>

namespace {
	struct DecalConstants {
		Matrix4x4 viewProjection;
		Matrix4x4 inverseViewProjection;
		Matrix4x4 world;
		Matrix4x4 inverseWorld;
		Matrix4x4 inverseView;
		Vector4 color;
		Vector4 cameraPosAndRoughness;
		float targetWidth, targetHeight, edgeFade, angleFadeCos;
		float angleStartCos;
		uint32_t flags;
		float pad[2];
	};
}

DecalRenderer* DecalRenderer::GetInstance()
{
	static DecalRenderer instance;
	return &instance;
}

void DecalRenderer::Initialize(DirectXCommon* dxCommon, DXCManager* dxc)
{
	dxCommon_ = dxCommon;
	ID3D12Device* device = dxCommon_->GetDevice();

	// Root signature layout matching Decal.PS.hlsl + LightingCommon.hlsli:
	// [0] CBV b0 (DecalConstants, ALL)
	// [1] CBV b1 (LightGroup, PIXEL)
	// [2] Table t0 (gTexture, PIXEL)
	// [3] Table t1 (gShadowMap, PIXEL)
	// [4] Table t2 (gDepth, PIXEL)
	// [5] Table t3 (gSceneNormals, PIXEL)
	// [6] Table t4 (gDecalNormalMap, PIXEL)
	// [7] Table t5 (gEnvironment, PIXEL)
	// [8] Root SRV t6 (gLights, PIXEL)
	// [9] Root SRV t7 (gClusters, PIXEL)
	// [10] Root SRV t8 (gClusterLights, PIXEL)
	// [11] Table t11..t12 (gSpotShadowMap, gPointShadowMap, PIXEL)
	D3D12_DESCRIPTOR_RANGE ranges[6] = {};
	for (UINT i = 0; i < 6; ++i) {
		ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		ranges[i].NumDescriptors = 1;
		ranges[i].BaseShaderRegister = i; // t0..t5
	}
	D3D12_DESCRIPTOR_RANGE localShadowRange{};
	localShadowRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	localShadowRange.NumDescriptors = 2;
	localShadowRange.BaseShaderRegister = 11; // t11..t12

	D3D12_ROOT_PARAMETER parameters[12] = {};
	parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	parameters[0].Descriptor.ShaderRegister = 0;
	parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

	parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	parameters[1].Descriptor.ShaderRegister = 1;
	parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	for (UINT i = 0; i < 6; ++i) {
		parameters[2 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		parameters[2 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		parameters[2 + i].DescriptorTable.NumDescriptorRanges = 1;
		parameters[2 + i].DescriptorTable.pDescriptorRanges = &ranges[i];
	}
	for (UINT i = 0; i < 3; ++i) {
		parameters[8 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		parameters[8 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		parameters[8 + i].Descriptor.ShaderRegister = 6 + i; // t6..t8
	}
	parameters[11].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	parameters[11].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	parameters[11].DescriptorTable.NumDescriptorRanges = 1;
	parameters[11].DescriptorTable.pDescriptorRanges = &localShadowRange;

	D3D12_STATIC_SAMPLER_DESC samplers[2] = {};
	// s0: linear clamp (albedo, normal map, environment cube)
	samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	samplers[0].AddressU = samplers[0].AddressV = samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	samplers[0].MaxLOD = D3D12_FLOAT32_MAX;
	samplers[0].ShaderRegister = 0;
	samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	// s1: shadow comparison sampler (matches GraphicPipeline.cpp)
	samplers[1].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
	samplers[1].AddressU = samplers[1].AddressV = samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	samplers[1].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
	samplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	samplers[1].MaxLOD = D3D12_FLOAT32_MAX;
	samplers[1].ShaderRegister = 1;
	samplers[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	D3D12_ROOT_SIGNATURE_DESC signatureDesc{};
	signatureDesc.pParameters = parameters;
	signatureDesc.NumParameters = _countof(parameters);
	signatureDesc.pStaticSamplers = samplers;
	signatureDesc.NumStaticSamplers = _countof(samplers);
	Microsoft::WRL::ComPtr<ID3DBlob> blob;
	Microsoft::WRL::ComPtr<ID3DBlob> error;
	HRESULT hr = D3D12SerializeRootSignature(&signatureDesc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error);
	if (FAILED(hr)) {
		if (error) Log::GetInstance()->logOutput(reinterpret_cast<char*>(error->GetBufferPointer()));
		assert(false);
		return;
	}
	hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&signature_));
	assert(SUCCEEDED(hr));

	// 1x1 zero-alpha fallback normal texture so Decal.PS cleanly uses depth derivatives when G-buffer is absent
	{
		D3D12_RESOURCE_DESC nd{};
		nd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		nd.Width = 1;
		nd.Height = 1;
		nd.DepthOrArraySize = 1;
		nd.MipLevels = 1;
		nd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		nd.SampleDesc.Count = 1;
		D3D12_HEAP_PROPERTIES hp{};
		hp.Type = D3D12_HEAP_TYPE_DEFAULT;
		hr = device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &nd,
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&neutralNormalTex_));
		assert(SUCCEEDED(hr));
		if (neutralNormalTex_) {
			neutralNormalSrvIdx_ = dxCommon_->AllocateSrvIndex();
			D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
			sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
			sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			sd.Texture2D.MipLevels = 1;
			device->CreateShaderResourceView(neutralNormalTex_.Get(), &sd, dxCommon_->GetSrvCPUDescriptorHandle(neutralNormalSrvIdx_));
			neutralNormalSrv_ = dxCommon_->GetSrvGPUDescriptorHandle(neutralNormalSrvIdx_);
		}
	}

	Microsoft::WRL::ComPtr<IDxcBlob> vs = dxc->CompileShader(L"shaders/Decal.VS.hlsl", L"vs_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	Microsoft::WRL::ComPtr<IDxcBlob> ps = dxc->CompileShader(L"shaders/Decal.PS.hlsl", L"ps_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	assert(vs && ps);
	if (!vs || !ps) return;

	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
	desc.pRootSignature = signature_.Get();
	desc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
	desc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
	desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK; // the box winds counter-clockwise from outside, so this keeps the far faces: still drawn when the camera is inside
	desc.RasterizerState.DepthClipEnable = FALSE; // a box reaching past the far plane still paints
	auto& blend = desc.BlendState.RenderTarget[0];
	blend.BlendEnable = TRUE;
	blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
	blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
	blend.BlendOp = D3D12_BLEND_OP_ADD;
	blend.SrcBlendAlpha = D3D12_BLEND_ZERO; // the editor shows this target with alpha: keep what is there
	blend.DestBlendAlpha = D3D12_BLEND_ONE;
	blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	desc.NumRenderTargets = 1;
	desc.RTVFormats[0] = DirectXCommon::kSceneColorFormat;
	desc.SampleDesc.Count = 1;
	desc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&alphaPso_));
	assert(SUCCEEDED(hr));
	blend.DestBlend = D3D12_BLEND_ONE;
	hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&additivePso_));
	assert(SUCCEEDED(hr));
}

bool DecalRenderer::Reload(DXCManager* dxc, const std::wstring& shaderDir, std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired, std::string* error)
{
	if (!dxc || !dxCommon_ || !dxCommon_->GetDevice() || !signature_) {
		if (error) *error = "DecalRenderer is not initialised.";
		return false;
	}
	Microsoft::WRL::ComPtr<IDxcBlob> vs = dxc->TryCompileShader(shaderDir + L"/Decal.VS.hlsl", L"vs_6_0", error);
	if (!vs) return false;
	Microsoft::WRL::ComPtr<IDxcBlob> ps = dxc->TryCompileShader(shaderDir + L"/Decal.PS.hlsl", L"ps_6_0", error);
	if (!ps) return false;

	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
	desc.pRootSignature = signature_.Get();
	desc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
	desc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
	desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
	desc.RasterizerState.DepthClipEnable = FALSE;
	auto& blend = desc.BlendState.RenderTarget[0];
	blend.BlendEnable = TRUE;
	blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
	blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
	blend.BlendOp = D3D12_BLEND_OP_ADD;
	blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
	blend.DestBlendAlpha = D3D12_BLEND_ONE;
	blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	desc.NumRenderTargets = 1;
	desc.RTVFormats[0] = DirectXCommon::kSceneColorFormat;
	desc.SampleDesc.Count = 1;
	desc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

	ID3D12Device* device = dxCommon_->GetDevice();
	Microsoft::WRL::ComPtr<ID3D12PipelineState> freshAlpha, freshAdditive;
	if (FAILED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&freshAlpha)))) {
		if (error) *error = "CreateGraphicsPipelineState failed for DecalRenderer (alpha).";
		return false;
	}
	blend.DestBlend = D3D12_BLEND_ONE;
	if (FAILED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&freshAdditive)))) {
		if (error) *error = "CreateGraphicsPipelineState failed for DecalRenderer (additive).";
		return false;
	}
	if (alphaPso_) retired.push_back(alphaPso_);
	if (additivePso_) retired.push_back(additivePso_);
	alphaPso_ = std::move(freshAlpha);
	additivePso_ = std::move(freshAdditive);
	return true;
}

void DecalRenderer::Finalize()
{
	// Called after the GPU has been flushed (RizeEngine::Finalize)
	if (dxCommon_ && neutralNormalSrvIdx_ != DirectXCommon::kInvalidSrvIndex) {
		dxCommon_->FreeSrvIndex(neutralNormalSrvIdx_);
		neutralNormalSrvIdx_ = DirectXCommon::kInvalidSrvIndex;
	}
	neutralNormalTex_.Reset();
	alphaPso_.Reset();
	additivePso_.Reset();
	signature_.Reset();
	dxCommon_ = nullptr;
}

void DecalRenderer::Draw(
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
	const std::vector<DecalDraw>& decals)
{
	if (decals.empty() || !dxCommon_ || !alphaPso_ || !additivePso_) return;
	TextureManager* texMgr = TextureManager::GetInstance();
	texMgr->SetDescriptorHeaps(cmdList);
	cmdList->SetGraphicsRootSignature(signature_.Get());
	cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	if (lights) {
		lights->Bind(cmdList, 1, 8, 9, 10);
	}
	const D3D12_GPU_DESCRIPTOR_HANDLE defaultWhite = texMgr->GetGPUHandle(texMgr->GetDefaultWhiteTexture());
	const D3D12_GPU_DESCRIPTOR_HANDLE defaultCube = texMgr->GetGPUHandle(texMgr->GetDefaultCubemapTexture());
	const D3D12_GPU_DESCRIPTOR_HANDLE defaultNormal = texMgr->GetGPUHandle(texMgr->GetDefaultNormalTexture());

	cmdList->SetGraphicsRootDescriptorTable(3, shadowMap.ptr != 0 ? shadowMap : defaultWhite);
	cmdList->SetGraphicsRootDescriptorTable(4, depth);
	cmdList->SetGraphicsRootDescriptorTable(5, sceneNormals.ptr != 0 ? sceneNormals : neutralNormalSrv_);
	cmdList->SetGraphicsRootDescriptorTable(7, environmentCube.ptr != 0 ? environmentCube : defaultCube);
	if (localShadows.ptr != 0) {
		cmdList->SetGraphicsRootDescriptorTable(11, localShadows);
	}

	const Matrix4x4 inverseViewProjection = Mathematics::Inverse(camera.GetViewProjectionMatrix());
	const Matrix4x4 inverseView = Mathematics::Inverse(camera.GetViewMatrix());
	constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

	for (const DecalDraw& decal : decals) {
		DecalConstants constants{};
		constants.viewProjection = camera.GetViewProjectionMatrix();
		constants.inverseViewProjection = inverseViewProjection;
		constants.world = decal.world;
		constants.inverseWorld = Mathematics::Inverse(decal.world);
		constants.inverseView = inverseView;
		constants.color = decal.color;
		constants.cameraPosAndRoughness = {
			camera.translation.x, camera.translation.y, camera.translation.z,
			std::clamp(decal.roughness, 0.05f, 1.0f)
		};
		constants.targetWidth = static_cast<float>(width);
		constants.targetHeight = static_cast<float>(height);
		constants.edgeFade = decal.edgeFade;
		const float angleDeg = std::clamp(decal.angleFadeDegrees, 0.0f, 90.0f);
		if (angleDeg >= 89.5f) {
			constants.angleFadeCos = 0.0f;
			constants.angleStartCos = 0.0f;
		} else {
			constants.angleFadeCos = std::cos(angleDeg * kDegToRad);
			constants.angleStartCos = std::cos((std::max)(angleDeg - 15.0f, 0.0f) * kDegToRad);
		}
		constants.flags = (decal.lit && lights != nullptr ? 1u : 0u) | (decal.normalMapHandle != 0 ? 2u : 0u);
		const D3D12_GPU_VIRTUAL_ADDRESS address = dxCommon_->UploadConstants(constants);
		if (address == 0) continue;
		cmdList->SetPipelineState(decal.additive ? additivePso_.Get() : alphaPso_.Get());
		cmdList->SetGraphicsRootConstantBufferView(0, address);
		cmdList->SetGraphicsRootDescriptorTable(2, texMgr->GetGPUHandle(decal.textureHandle));
		cmdList->SetGraphicsRootDescriptorTable(6, decal.normalMapHandle != 0 ? texMgr->GetGPUHandle(decal.normalMapHandle) : defaultNormal);
		cmdList->DrawInstanced(36, 1, 0, 0);
	}
}
