#include "3d/Skybox.h"
#include "base/DirectXCommon.h"
#include "base/Profiler.h"
#include "base/DXCManager.h"
#include "base/TextureManager.h"
#include "base/Log.h"
#include "3d/Camera.h"
#include "math/MathUtil.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>

namespace {
constexpr D3D12_RESOURCE_STATES kLutReadState =
	D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

void TransitionResource(ID3D12GraphicsCommandList* cmdList, ID3D12Resource* resource,
	D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
	if (!resource || before == after) return;
	D3D12_RESOURCE_BARRIER b{};
	b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	b.Transition.pResource = resource;
	b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	b.Transition.StateBefore = before;
	b.Transition.StateAfter = after;
	cmdList->ResourceBarrier(1, &b);
}

void HashBytes(uint64_t& h, const void* data, size_t size)
{
	const auto* bytes = static_cast<const uint8_t*>(data);
	for (size_t i = 0; i < size; ++i) {
		h ^= bytes[i];
		h *= 1099511628211ull;
	}
}

template <typename T>
void HashValue(uint64_t& h, const T& v)
{
	HashBytes(h, &v, sizeof(T));
}

Microsoft::WRL::ComPtr<ID3D12Resource> CreateLut2D(ID3D12Device* device, uint32_t width, uint32_t height)
{
	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = width;
	desc.Height = height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
	desc.SampleDesc.Count = 1;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	Microsoft::WRL::ComPtr<ID3D12Resource> res;
	HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, kLutReadState, nullptr, IID_PPV_ARGS(&res));
	assert(SUCCEEDED(hr));
	(void)hr;
	return res;
}

Microsoft::WRL::ComPtr<ID3D12Resource> CreateLut3D(ID3D12Device* device, uint32_t width, uint32_t height, uint32_t depth)
{
	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
	desc.Width = width;
	desc.Height = height;
	desc.DepthOrArraySize = static_cast<UINT16>(depth);
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
	desc.SampleDesc.Count = 1;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	Microsoft::WRL::ComPtr<ID3D12Resource> res;
	HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, kLutReadState, nullptr, IID_PPV_ARGS(&res));
	assert(SUCCEEDED(hr));
	(void)hr;
	return res;
}
} // namespace

Skybox::~Skybox()
{
	if (dxCommon_) {
		if (pso_) dxCommon_->DeferRelease(pso_);
		if (psoNoDepth_) dxCommon_->DeferRelease(psoNoDepth_);
		if (rootSignature_) dxCommon_->DeferRelease(rootSignature_);
		if (atmoComputeRootSignature_) dxCommon_->DeferRelease(atmoComputeRootSignature_);
		if (transmittancePso_) dxCommon_->DeferRelease(transmittancePso_);
		if (multiScatterPso_) dxCommon_->DeferRelease(multiScatterPso_);
		if (skyViewPso_) dxCommon_->DeferRelease(skyViewPso_);
		if (aerialPerspectivePso_) dxCommon_->DeferRelease(aerialPerspectivePso_);
		if (transmittanceLut_) dxCommon_->DeferRelease(transmittanceLut_);
		if (multiScatterLut_) dxCommon_->DeferRelease(multiScatterLut_);
		if (skyViewLut_) dxCommon_->DeferRelease(skyViewLut_);
		if (aerialPerspectiveLut_) dxCommon_->DeferRelease(aerialPerspectiveLut_);
		auto freeIdx = [&](uint32_t& idx) {
			if (idx != DirectXCommon::kInvalidSrvIndex) {
				dxCommon_->FreeSrvIndex(idx);
				idx = DirectXCommon::kInvalidSrvIndex;
			}
		};
		freeIdx(transmittanceSrvIdx_);
		freeIdx(transmittanceUavIdx_);
		freeIdx(multiScatterSrvIdx_);
		freeIdx(multiScatterUavIdx_);
		freeIdx(skyViewSrvIdx_);
		freeIdx(skyViewUavIdx_);
		freeIdx(aerialSrvIdx_);
		freeIdx(aerialUavIdx_);
	}
	pso_.Reset();
	rootSignature_.Reset();
}

void Skybox::Initialize(DirectXCommon* dxCommon, DXCManager* dxc)
{
	dxCommon_ = dxCommon;
	CreateRootSignature();
	CreatePSO(dxc);
	CreateAtmosphereResources(dxc);

	// Attempt to load default cubemap if available
	if (!cubemapPath_.empty()) {
		LoadCubemap(cubemapPath_);
	}
}

void Skybox::CreateRootSignature()
{
	ID3D12Device* device = dxCommon_->GetDevice();

	D3D12_DESCRIPTOR_RANGE srvRanges[4] = {};
	for (UINT i = 0; i < 4; ++i) {
		srvRanges[i].BaseShaderRegister = i; // t0..t3
		srvRanges[i].NumDescriptors = 1;
		srvRanges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		srvRanges[i].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
	}

	// Root parameters:
	// [0] ConstantBuffer<SkyboxConstants> b0 (ALL)
	// [1] TextureCube SRV Table t0 (PIXEL) - cubemap
	// [2] Texture2D   SRV Table t1 (PIXEL) - sky-view LUT
	// [3] Texture2D   SRV Table t2 (PIXEL) - transmittance LUT
	// [4] Texture2D   SRV Table t3 (PIXEL) - optional star texture
	D3D12_ROOT_PARAMETER rootParameters[5] = {};
	rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
	rootParameters[0].Descriptor.ShaderRegister = 0;

	for (UINT i = 0; i < 4; ++i) {
		rootParameters[1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[1 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[1 + i].DescriptorTable.pDescriptorRanges = &srvRanges[i];
		rootParameters[1 + i].DescriptorTable.NumDescriptorRanges = 1;
	}

	// Linear-Clamp Static Sampler (s0)
	D3D12_STATIC_SAMPLER_DESC staticSampler{};
	staticSampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	staticSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	staticSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	staticSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	staticSampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	staticSampler.MaxLOD = D3D12_FLOAT32_MAX;
	staticSampler.ShaderRegister = 0;
	staticSampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	D3D12_ROOT_SIGNATURE_DESC sigDesc{};
	sigDesc.pParameters = rootParameters;
	sigDesc.NumParameters = _countof(rootParameters);
	sigDesc.pStaticSamplers = &staticSampler;
	sigDesc.NumStaticSamplers = 1;
	sigDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

	Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob;
	Microsoft::WRL::ComPtr<ID3DBlob> errorBlob;
	HRESULT hr = D3D12SerializeRootSignature(&sigDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
	if (FAILED(hr)) {
		if (errorBlob) {
			Log::GetInstance()->logOutput(reinterpret_cast<char*>(errorBlob->GetBufferPointer()));
		}
		assert(false);
	}

	hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(), IID_PPV_ARGS(&rootSignature_));
	assert(SUCCEEDED(hr));
}

void Skybox::CreatePSO(DXCManager* dxc)
{
	ID3D12Device* device = dxCommon_->GetDevice();

	Microsoft::WRL::ComPtr<IDxcBlob> vsBlob = dxc->CompileShader(L"shaders/Skybox.VS.hlsl", L"vs_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	assert(vsBlob != nullptr);
	Microsoft::WRL::ComPtr<IDxcBlob> psBlob = dxc->CompileShader(L"shaders/Skybox.PS.hlsl", L"ps_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	assert(psBlob != nullptr);

	D3D12_RASTERIZER_DESC rasterDesc{};
	rasterDesc.FillMode = D3D12_FILL_MODE_SOLID;
	rasterDesc.CullMode = D3D12_CULL_MODE_NONE;
	rasterDesc.DepthClipEnable = TRUE;

	D3D12_DEPTH_STENCIL_DESC depthDesc{};
	depthDesc.DepthEnable = TRUE;
	depthDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO; // Depth write disabled
	depthDesc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;  // LESS_EQUAL so far-plane passes

	D3D12_BLEND_DESC blendDesc{};
	blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	blendDesc.RenderTarget[0].BlendEnable = FALSE;

	D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
	psoDesc.pRootSignature = rootSignature_.Get();
	psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
	psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };
	psoDesc.RasterizerState = rasterDesc;
	psoDesc.DepthStencilState = depthDesc;
	psoDesc.BlendState = blendDesc;
	psoDesc.NumRenderTargets = 1;
	psoDesc.RTVFormats[0] = DirectXCommon::kSceneColorFormat;
	psoDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
	psoDesc.SampleDesc.Count = 1;
	psoDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
	psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

	HRESULT hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pso_));
	assert(SUCCEEDED(hr));
	psoDesc.DSVFormat = DXGI_FORMAT_UNKNOWN;
	psoDesc.DepthStencilState.DepthEnable = FALSE;
	hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&psoNoDepth_));
	assert(SUCCEEDED(hr));
}

void Skybox::CreateAtmosphereResources(DXCManager* dxc)
{
	ID3D12Device* device = dxCommon_->GetDevice();
	if (!device || !dxc) return;

	// Compute root signature: b0 CBV, t0..t2 SRVs, u0 UAV, s0 linear clamp
	D3D12_DESCRIPTOR_RANGE srvRanges[3] = {};
	for (UINT i = 0; i < 3; ++i) {
		srvRanges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		srvRanges[i].NumDescriptors = 1;
		srvRanges[i].BaseShaderRegister = i;
	}
	D3D12_DESCRIPTOR_RANGE uavRange{};
	uavRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
	uavRange.NumDescriptors = 1;
	uavRange.BaseShaderRegister = 0;

	D3D12_ROOT_PARAMETER params[5] = {};
	params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	params[0].Descriptor.ShaderRegister = 0;
	for (UINT i = 0; i < 3; ++i) {
		params[1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		params[1 + i].DescriptorTable.NumDescriptorRanges = 1;
		params[1 + i].DescriptorTable.pDescriptorRanges = &srvRanges[i];
	}
	params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[4].DescriptorTable.NumDescriptorRanges = 1;
	params[4].DescriptorTable.pDescriptorRanges = &uavRange;

	D3D12_STATIC_SAMPLER_DESC sampler{};
	sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	sampler.ShaderRegister = 0;
	sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

	D3D12_ROOT_SIGNATURE_DESC rsDesc{};
	rsDesc.pParameters = params;
	rsDesc.NumParameters = _countof(params);
	rsDesc.pStaticSamplers = &sampler;
	rsDesc.NumStaticSamplers = 1;

	Microsoft::WRL::ComPtr<ID3DBlob> sigBlob, errBlob;
	HRESULT hr = D3D12SerializeRootSignature(&rsDesc, D3D_ROOT_SIGNATURE_VERSION_1, &sigBlob, &errBlob);
	assert(SUCCEEDED(hr));
	hr = device->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(), IID_PPV_ARGS(&atmoComputeRootSignature_));
	assert(SUCCEEDED(hr));

	const auto makeComputePso = [&](const wchar_t* path) {
		auto cs = dxc->CompileShader(path, L"cs_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
		assert(cs != nullptr);
		Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
		if (cs) {
			D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
			desc.pRootSignature = atmoComputeRootSignature_.Get();
			desc.CS = { cs->GetBufferPointer(), cs->GetBufferSize() };
			HRESULT psoHr = device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pso));
			assert(SUCCEEDED(psoHr));
			(void)psoHr;
		}
		return pso;
	};
	transmittancePso_ = makeComputePso(L"shaders/Sky.Transmittance.CS.hlsl");
	multiScatterPso_ = makeComputePso(L"shaders/Sky.MultiScatter.CS.hlsl");
	skyViewPso_ = makeComputePso(L"shaders/Sky.View.CS.hlsl");
	aerialPerspectivePso_ = makeComputePso(L"shaders/Sky.AerialPerspective.CS.hlsl");

	transmittanceLut_ = CreateLut2D(device, 256, 64);
	multiScatterLut_ = CreateLut2D(device, 32, 32);
	skyViewLut_ = CreateLut2D(device, 192, 108);
	aerialPerspectiveLut_ = CreateLut3D(device, 32, 32, 32);

	const auto bind2D = [&](ID3D12Resource* res, uint32_t& srvIdx, D3D12_GPU_DESCRIPTOR_HANDLE& srv,
		uint32_t& uavIdx, D3D12_GPU_DESCRIPTOR_HANDLE& uav) {
		srvIdx = dxCommon_->AllocateSrvIndex();
		uavIdx = dxCommon_->AllocateSrvIndex();
		D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
		sd.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
		sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		sd.Texture2D.MipLevels = 1;
		device->CreateShaderResourceView(res, &sd, dxCommon_->GetSrvCPUDescriptorHandle(srvIdx));
		srv = dxCommon_->GetSrvGPUDescriptorHandle(srvIdx);

		D3D12_UNORDERED_ACCESS_VIEW_DESC ud{};
		ud.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
		ud.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
		device->CreateUnorderedAccessView(res, nullptr, &ud, dxCommon_->GetSrvCPUDescriptorHandle(uavIdx));
		uav = dxCommon_->GetSrvGPUDescriptorHandle(uavIdx);
	};
	bind2D(transmittanceLut_.Get(), transmittanceSrvIdx_, transmittanceSrv_, transmittanceUavIdx_, transmittanceUav_);
	bind2D(multiScatterLut_.Get(), multiScatterSrvIdx_, multiScatterSrv_, multiScatterUavIdx_, multiScatterUav_);
	bind2D(skyViewLut_.Get(), skyViewSrvIdx_, skyViewSrv_, skyViewUavIdx_, skyViewUav_);

	aerialSrvIdx_ = dxCommon_->AllocateSrvIndex();
	aerialUavIdx_ = dxCommon_->AllocateSrvIndex();
	D3D12_SHADER_RESOURCE_VIEW_DESC sd3{};
	sd3.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
	sd3.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
	sd3.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	sd3.Texture3D.MipLevels = 1;
	device->CreateShaderResourceView(aerialPerspectiveLut_.Get(), &sd3, dxCommon_->GetSrvCPUDescriptorHandle(aerialSrvIdx_));
	aerialSrv_ = dxCommon_->GetSrvGPUDescriptorHandle(aerialSrvIdx_);

	D3D12_UNORDERED_ACCESS_VIEW_DESC ud3{};
	ud3.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
	ud3.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE3D;
	ud3.Texture3D.WSize = 32;
	device->CreateUnorderedAccessView(aerialPerspectiveLut_.Get(), nullptr, &ud3, dxCommon_->GetSrvCPUDescriptorHandle(aerialUavIdx_));
	aerialUav_ = dxCommon_->GetSrvGPUDescriptorHandle(aerialUavIdx_);

	atmoDirty_ = true;
}

bool Skybox::Reload(DXCManager* dxc, const std::wstring& shaderDir, std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired, std::string* error)
{
	if (!dxc || !dxCommon_ || !dxCommon_->GetDevice() || !rootSignature_) {
		if (error) *error = "Skybox is not initialised.";
		return false;
	}
	Microsoft::WRL::ComPtr<IDxcBlob> vsBlob = dxc->TryCompileShader(shaderDir + L"/Skybox.VS.hlsl", L"vs_6_0", error);
	if (!vsBlob) return false;
	Microsoft::WRL::ComPtr<IDxcBlob> psBlob = dxc->TryCompileShader(shaderDir + L"/Skybox.PS.hlsl", L"ps_6_0", error);
	if (!psBlob) return false;
	Microsoft::WRL::ComPtr<IDxcBlob> transCs = dxc->TryCompileShader(shaderDir + L"/Sky.Transmittance.CS.hlsl", L"cs_6_0", error);
	if (!transCs) return false;
	Microsoft::WRL::ComPtr<IDxcBlob> msCs = dxc->TryCompileShader(shaderDir + L"/Sky.MultiScatter.CS.hlsl", L"cs_6_0", error);
	if (!msCs) return false;
	Microsoft::WRL::ComPtr<IDxcBlob> viewCs = dxc->TryCompileShader(shaderDir + L"/Sky.View.CS.hlsl", L"cs_6_0", error);
	if (!viewCs) return false;
	Microsoft::WRL::ComPtr<IDxcBlob> aerialCs = dxc->TryCompileShader(shaderDir + L"/Sky.AerialPerspective.CS.hlsl", L"cs_6_0", error);
	if (!aerialCs) return false;

	D3D12_RASTERIZER_DESC rasterDesc{};
	rasterDesc.FillMode = D3D12_FILL_MODE_SOLID;
	rasterDesc.CullMode = D3D12_CULL_MODE_NONE;
	rasterDesc.DepthClipEnable = TRUE;

	D3D12_DEPTH_STENCIL_DESC depthDesc{};
	depthDesc.DepthEnable = TRUE;
	depthDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
	depthDesc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

	D3D12_BLEND_DESC blendDesc{};
	blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	blendDesc.RenderTarget[0].BlendEnable = FALSE;

	D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
	psoDesc.pRootSignature = rootSignature_.Get();
	psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
	psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };
	psoDesc.RasterizerState = rasterDesc;
	psoDesc.DepthStencilState = depthDesc;
	psoDesc.BlendState = blendDesc;
	psoDesc.NumRenderTargets = 1;
	psoDesc.RTVFormats[0] = DirectXCommon::kSceneColorFormat;
	psoDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
	psoDesc.SampleDesc.Count = 1;
	psoDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
	psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

	ID3D12Device* device = dxCommon_->GetDevice();
	Microsoft::WRL::ComPtr<ID3D12PipelineState> freshPso, freshNoDepth;
	if (FAILED(device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&freshPso)))) {
		if (error) *error = "CreateGraphicsPipelineState failed for Skybox.";
		return false;
	}
	psoDesc.DSVFormat = DXGI_FORMAT_UNKNOWN;
	psoDesc.DepthStencilState.DepthEnable = FALSE;
	if (FAILED(device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&freshNoDepth)))) {
		if (error) *error = "CreateGraphicsPipelineState failed for Skybox (no-depth).";
		return false;
	}

	Microsoft::WRL::ComPtr<ID3D12PipelineState> freshTrans, freshMs, freshView, freshAerial;
	if (atmoComputeRootSignature_) {
		auto buildCs = [&](IDxcBlob* blob, Microsoft::WRL::ComPtr<ID3D12PipelineState>& out, const char* name) -> bool {
			D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
			d.pRootSignature = atmoComputeRootSignature_.Get();
			d.CS = { blob->GetBufferPointer(), blob->GetBufferSize() };
			if (FAILED(device->CreateComputePipelineState(&d, IID_PPV_ARGS(&out)))) {
				if (error) *error = std::string("CreateComputePipelineState failed for ") + name;
				return false;
			}
			return true;
		};
		if (!buildCs(transCs.Get(), freshTrans, "Sky.Transmittance")) return false;
		if (!buildCs(msCs.Get(), freshMs, "Sky.MultiScatter")) return false;
		if (!buildCs(viewCs.Get(), freshView, "Sky.View")) return false;
		if (!buildCs(aerialCs.Get(), freshAerial, "Sky.AerialPerspective")) return false;
	}

	if (pso_) retired.push_back(pso_);
	if (psoNoDepth_) retired.push_back(psoNoDepth_);
	if (transmittancePso_) retired.push_back(transmittancePso_);
	if (multiScatterPso_) retired.push_back(multiScatterPso_);
	if (skyViewPso_) retired.push_back(skyViewPso_);
	if (aerialPerspectivePso_) retired.push_back(aerialPerspectivePso_);
	pso_ = std::move(freshPso);
	psoNoDepth_ = std::move(freshNoDepth);
	if (freshTrans) transmittancePso_ = std::move(freshTrans);
	if (freshMs) multiScatterPso_ = std::move(freshMs);
	if (freshView) skyViewPso_ = std::move(freshView);
	if (freshAerial) aerialPerspectivePso_ = std::move(freshAerial);
	atmoDirty_ = true;
	return true;
}

bool Skybox::LoadCubemap(const std::string& filePath)
{
	cubemapPath_ = filePath;
	uint32_t handle = TextureManager::GetInstance()->LoadCubemapTexture(filePath);
	if (handle != 0) {
		cubemapTextureHandle_ = handle;
		hasValidCubemap_ = true;
		return true;
	} else {
		hasValidCubemap_ = false;
		return false;
	}
}

bool Skybox::LoadStarTexture(const std::string& filePath)
{
	procedural_.starTexturePath = filePath;
	if (filePath.empty()) {
		starTextureHandle_ = 0;
		hasValidStarTexture_ = false;
		return true;
	}
	uint32_t handle = TextureManager::GetInstance()->LoadTexture(filePath);
	if (handle != 0) {
		starTextureHandle_ = handle;
		hasValidStarTexture_ = true;
		return true;
	}
	starTextureHandle_ = 0;
	hasValidStarTexture_ = false;
	return false;
}

void Skybox::SetProcedural(const ProceduralSkySettings& settings)
{
	const std::string prevStar = procedural_.starTexturePath;
	procedural_ = settings;
	procedural_.timeOfDay = ProceduralSkyMath::WrapTimeOfDay(procedural_.timeOfDay);
	if (procedural_.starTexturePath != prevStar) {
		LoadStarTexture(procedural_.starTexturePath);
	}
}

void Skybox::SetSunDirection(const Vector3& unitDirTowardSun)
{
	const float len = std::sqrt(unitDirTowardSun.x * unitDirTowardSun.x + unitDirTowardSun.y * unitDirTowardSun.y + unitDirTowardSun.z * unitDirTowardSun.z);
	if (len > 1e-6f) {
		sunDirection_ = { unitDirTowardSun.x / len, unitDirTowardSun.y / len, unitDirTowardSun.z / len };
	}
}

void Skybox::UpdateAtmosphere(ID3D12GraphicsCommandList* cmdList, const Vector3& sunDirection, float gameTime, const Vector3& cameraPos)
{
	gameTime_ = gameTime;
	SetSunDirection(sunDirection);
	if (mode_ != SkyboxMode::Procedural) return;
	if (!dxCommon_ || !cmdList || !atmoComputeRootSignature_ || !transmittancePso_ || !multiScatterPso_ || !skyViewPso_) return;

	const float rayleigh = (std::max)(procedural_.rayleighStrength, 0.0f);
	const float mie = (std::max)(procedural_.mieStrength, 0.0f);
	const Vector3 ground = procedural_.groundAlbedo;
	if (rayleigh != lastBakedRayleigh_ || mie != lastBakedMie_
		|| ground.x != lastBakedGround_.x || ground.y != lastBakedGround_.y || ground.z != lastBakedGround_.z) {
		atmoDirty_ = true;
	}

	AtmosphereComputeConstants cb{};
	cb.sunDirAndTime = { sunDirection_.x, sunDirection_.y, sunDirection_.z, gameTime_ };
	cb.atmoStrengths = { rayleigh, mie, ProceduralSkyMath::kAerialMaxDistanceMeters, (std::max)(procedural_.heightFogStart, 0.0f) };
	cb.groundAndFog = { ground.x, ground.y, ground.z, (std::max)(procedural_.heightFogDensity, 0.0f) };
	cb.cameraPosAndFalloff = { cameraPos.x, cameraPos.y, cameraPos.z, (std::max)(procedural_.heightFogFalloff, 0.0f) };
	cb.invViewProj = Mathematics::MakeIdentity4x4();
	const D3D12_GPU_VIRTUAL_ADDRESS cbAddr = dxCommon_->UploadConstants(cb);
	if (cbAddr == 0) return;

	RIZE_PROFILE_GPU(cmdList, "Procedural Sky LUTs");
	ID3D12DescriptorHeap* heaps[] = { dxCommon_->GetSrvDescriptorHeap() };
	cmdList->SetDescriptorHeaps(1, heaps);
	cmdList->SetComputeRootSignature(atmoComputeRootSignature_.Get());
	cmdList->SetComputeRootConstantBufferView(0, cbAddr);

	if (atmoDirty_) {
		// 1. Transmittance LUT (256x64)
		TransitionResource(cmdList, transmittanceLut_.Get(), kLutReadState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		cmdList->SetPipelineState(transmittancePso_.Get());
		cmdList->SetComputeRootDescriptorTable(4, transmittanceUav_);
		cmdList->Dispatch(256 / 8, 64 / 8, 1);
		TransitionResource(cmdList, transmittanceLut_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kLutReadState);

		// 2. Multi-scattering LUT (32x32)
		TransitionResource(cmdList, multiScatterLut_.Get(), kLutReadState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		cmdList->SetPipelineState(multiScatterPso_.Get());
		cmdList->SetComputeRootDescriptorTable(1, transmittanceSrv_);
		cmdList->SetComputeRootDescriptorTable(4, multiScatterUav_);
		cmdList->Dispatch(32 / 8, 32 / 8, 1);
		TransitionResource(cmdList, multiScatterLut_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kLutReadState);

		lastBakedRayleigh_ = rayleigh;
		lastBakedMie_ = mie;
		lastBakedGround_ = ground;
		atmoDirty_ = false;
	}

	// 3. Sky-view LUT (192x108) per frame
	TransitionResource(cmdList, skyViewLut_.Get(), kLutReadState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	cmdList->SetPipelineState(skyViewPso_.Get());
	cmdList->SetComputeRootDescriptorTable(1, transmittanceSrv_);
	cmdList->SetComputeRootDescriptorTable(2, multiScatterSrv_);
	cmdList->SetComputeRootDescriptorTable(4, skyViewUav_);
	cmdList->Dispatch((192 + 7) / 8, (108 + 7) / 8, 1);
	TransitionResource(cmdList, skyViewLut_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kLutReadState);
}

void Skybox::UpdateAerialPerspective(ID3D12GraphicsCommandList* cmdList, const Camera& camera)
{
	if (mode_ != SkyboxMode::Procedural) return;
	if (!dxCommon_ || !cmdList || !atmoComputeRootSignature_ || !aerialPerspectivePso_ || !aerialPerspectiveLut_) return;

	AtmosphereComputeConstants cb{};
	cb.sunDirAndTime = { sunDirection_.x, sunDirection_.y, sunDirection_.z, gameTime_ };
	cb.atmoStrengths = {
		(std::max)(procedural_.rayleighStrength, 0.0f),
		(std::max)(procedural_.mieStrength, 0.0f),
		ProceduralSkyMath::kAerialMaxDistanceMeters,
		(std::max)(procedural_.heightFogStart, 0.0f)
	};
	cb.groundAndFog = {
		procedural_.groundAlbedo.x,
		procedural_.groundAlbedo.y,
		procedural_.groundAlbedo.z,
		(std::max)(procedural_.heightFogDensity, 0.0f)
	};
	cb.cameraPosAndFalloff = {
		camera.translation.x,
		camera.translation.y,
		camera.translation.z,
		(std::max)(procedural_.heightFogFalloff, 0.0f)
	};
	cb.invViewProj = Mathematics::Inverse(camera.GetViewProjectionMatrix());
	const D3D12_GPU_VIRTUAL_ADDRESS cbAddr = dxCommon_->UploadConstants(cb);
	if (cbAddr == 0) return;

	RIZE_PROFILE_GPU(cmdList, "Aerial Perspective");
	ID3D12DescriptorHeap* heaps[] = { dxCommon_->GetSrvDescriptorHeap() };
	cmdList->SetDescriptorHeaps(1, heaps);
	cmdList->SetComputeRootSignature(atmoComputeRootSignature_.Get());
	cmdList->SetComputeRootConstantBufferView(0, cbAddr);
	cmdList->SetComputeRootDescriptorTable(1, transmittanceSrv_);
	cmdList->SetComputeRootDescriptorTable(2, multiScatterSrv_);
	cmdList->SetComputeRootDescriptorTable(3, skyViewSrv_);

	TransitionResource(cmdList, aerialPerspectiveLut_.Get(), kLutReadState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	cmdList->SetPipelineState(aerialPerspectivePso_.Get());
	cmdList->SetComputeRootDescriptorTable(4, aerialUav_);
	cmdList->Dispatch(32 / 8, 32 / 8, 1);
	TransitionResource(cmdList, aerialPerspectiveLut_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kLutReadState);
}

SkyboxConstants Skybox::BuildConstants(const Matrix4x4& invViewProj) const
{
	SkyboxConstants constants{};
	constants.invViewProj = invViewProj;
	constants.topColor = topColor_;
	constants.horizonColor = horizonColor_;
	constants.bottomColor = bottomColor_;
	constants.solidColor = solidColor_;
	constants.rotation = rotation_;
	constants.exposure = exposure_;
	SkyboxMode activeMode = mode_;
	if (activeMode == SkyboxMode::Cubemap && !hasValidCubemap_) {
		activeMode = SkyboxMode::Gradient;
	}
	constants.mode = static_cast<int32_t>(activeMode);
	constants.time = gameTime_;
	const Vector3 moonDir = ProceduralSkyMath::ComputeMoonDirection(procedural_.timeOfDay, procedural_.latitude);
	constants.sunDirection = { sunDirection_.x, sunDirection_.y, sunDirection_.z, procedural_.starsIntensity };
	constants.moonDirection = { moonDir.x, moonDir.y, moonDir.z, procedural_.moonSize };
	constants.proceduralParams = {
		procedural_.moonPhase,
		procedural_.rayleighStrength,
		procedural_.mieStrength,
		(hasValidStarTexture_ && starTextureHandle_ != 0) ? 1.0f : 0.0f
	};
	constants.groundAlbedoAndPad = { procedural_.groundAlbedo.x, procedural_.groundAlbedo.y, procedural_.groundAlbedo.z, 0.0f };
	return constants;
}

uint64_t Skybox::GetProbeKey() const
{
	uint64_t h = 14695981039346656037ull;
	SkyboxMode activeMode = mode_;
	if (activeMode == SkyboxMode::Cubemap && !hasValidCubemap_) {
		activeMode = SkyboxMode::Gradient;
	}
	const int32_t modeInt = static_cast<int32_t>(activeMode);
	HashValue(h, modeInt);
	HashValue(h, exposure_);
	if (activeMode == SkyboxMode::Procedural) {
		const int32_t timeBucket = ProceduralSkyMath::QuantizeTimeBucket(procedural_.timeOfDay);
		const int32_t sx = static_cast<int32_t>(std::floor(sunDirection_.x * 100.0f + 0.5f));
		const int32_t sy = static_cast<int32_t>(std::floor(sunDirection_.y * 100.0f + 0.5f));
		const int32_t sz = static_cast<int32_t>(std::floor(sunDirection_.z * 100.0f + 0.5f));
		HashValue(h, timeBucket);
		HashValue(h, sx);
		HashValue(h, sy);
		HashValue(h, sz);
		HashValue(h, procedural_.latitude);
		HashValue(h, procedural_.rayleighStrength);
		HashValue(h, procedural_.mieStrength);
		HashValue(h, procedural_.groundAlbedo);
		HashValue(h, procedural_.starsIntensity);
		HashValue(h, procedural_.moonSize);
		HashValue(h, procedural_.moonPhase);
		HashValue(h, starTextureHandle_);
	} else {
		HashValue(h, topColor_);
		HashValue(h, horizonColor_);
		HashValue(h, bottomColor_);
		HashValue(h, solidColor_);
		HashValue(h, rotation_);
		HashValue(h, cubemapTextureHandle_);
	}
	return h;
}

void Skybox::Draw(ID3D12GraphicsCommandList* cmdList, const Camera& camera)
{
	if (!pso_ || !rootSignature_ || !dxCommon_ || dxCommon_->IsDeviceLost()) return;

	// Remove camera translation for skybox view matrix
	Matrix4x4 cameraWorldRotOnly = Mathematics::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, camera.rotation, { 0.0f, 0.0f, 0.0f });
	Matrix4x4 viewRotOnly = Mathematics::Inverse(cameraWorldRotOnly);
	Matrix4x4 viewProjNoTranslation = Mathematics::Multiply(viewRotOnly, camera.GetProjectionMatrix());
	DrawWith(cmdList, pso_.Get(), Mathematics::Inverse(viewProjNoTranslation));
}

void Skybox::DrawToTarget(ID3D12GraphicsCommandList* cmdList, const Matrix4x4& invViewProj)
{
	if (psoNoDepth_ && rootSignature_ && dxCommon_ && !dxCommon_->IsDeviceLost()) DrawWith(cmdList, psoNoDepth_.Get(), invViewProj);
}

void Skybox::DrawWith(ID3D12GraphicsCommandList* cmdList, ID3D12PipelineState* pso, const Matrix4x4& invViewProj)
{
	const SkyboxConstants constantsData = BuildConstants(invViewProj);

	// Bind root signature and PSO
	cmdList->SetGraphicsRootSignature(rootSignature_.Get());
	cmdList->SetPipelineState(pso);
	// Ensure SRV descriptor heap is set
	TextureManager::GetInstance()->SetDescriptorHeaps(cmdList);

	// Bind root parameters
	D3D12_GPU_VIRTUAL_ADDRESS cbvAddr = dxCommon_->UploadConstants(constantsData);
	if (cbvAddr == 0) return;
	cmdList->SetGraphicsRootConstantBufferView(0, cbvAddr);

	uint32_t texHandle = (hasValidCubemap_ && cubemapTextureHandle_ != 0)
		? cubemapTextureHandle_
		: TextureManager::GetInstance()->GetDefaultCubemapTexture();
	cmdList->SetGraphicsRootDescriptorTable(1, TextureManager::GetInstance()->GetGPUHandle(texHandle));

	const D3D12_GPU_DESCRIPTOR_HANDLE fallback2d = TextureManager::GetInstance()->GetGPUHandle(TextureManager::GetInstance()->GetDefaultWhiteTexture());
	cmdList->SetGraphicsRootDescriptorTable(2, skyViewSrv_.ptr != 0 ? skyViewSrv_ : fallback2d);
	cmdList->SetGraphicsRootDescriptorTable(3, transmittanceSrv_.ptr != 0 ? transmittanceSrv_ : fallback2d);
	const uint32_t starHandle = (hasValidStarTexture_ && starTextureHandle_ != 0)
		? starTextureHandle_
		: TextureManager::GetInstance()->GetDefaultWhiteTexture();
	cmdList->SetGraphicsRootDescriptorTable(4, TextureManager::GetInstance()->GetGPUHandle(starHandle));

	// Draw fullscreen triangle (SV_VertexID generates vertices at far plane)
	cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	cmdList->DrawInstanced(3, 1, 0, 0);
	Profiler::GetInstance()->CountDrawCall();
}
