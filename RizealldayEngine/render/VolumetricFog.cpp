#include "render/VolumetricFog.h"
#include "base/DirectXCommon.h"
#include "base/DXCManager.h"
#include "3d/Camera.h"
#include "3d/LightGroup.h"
#include "3d/ShadowMap.h"
#include <algorithm>
#include <cassert>
#include <cmath>

namespace {
struct VolumetricFogConstants {
	Vector4 camPos;          // xyz = cam pos, w = tanHalfFovX
	Vector4 camRight;        // xyz = right, w = tanHalfFovY
	Vector4 camUp;           // xyz = up, w = nearZ
	Vector4 camForward;      // xyz = forward, w = maxDist
	Vector4 fogColorDensity; // rgb = color, a = density
	Vector4 fogParams;       // x = height, y = falloff, z = anisotropy, w = sunScatter
	Vector4 fogParams2;      // x = localScatter, y = historyBlend, z = volumeCount, w = frameIndex
	uint32_t gridInfo[4];    // x = gridX, y = gridY, z = gridZ, w = historyValid
	Matrix4x4 prevViewProj;
	Vector4 prevViewDepthRow;
};
static_assert(sizeof(VolumetricFogConstants) == 208, "Keep VolumetricFogConstants in sync with VolumetricFog.*.CS.hlsl");
}

VolumetricFog::~VolumetricFog()
{
	ReleaseVolumes();
	if (!dxCommon_) return;
	if (injectPso_) dxCommon_->DeferRelease(injectPso_);
	if (integratePso_) dxCommon_->DeferRelease(integratePso_);
	if (rootSignature_) dxCommon_->DeferRelease(rootSignature_);
}

void VolumetricFog::Initialize(DirectXCommon* dxCommon, DXCManager* dxc)
{
	dxCommon_ = dxCommon;
	if (!dxCommon_ || !dxCommon_->GetDevice() || !dxc) return;
	CreateRootSignature();

	auto injectCs = dxc->CompileShader(L"shaders/VolumetricFog.Inject.CS.hlsl", L"cs_6_0",
		dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	auto integrateCs = dxc->CompileShader(L"shaders/VolumetricFog.Integrate.CS.hlsl", L"cs_6_0",
		dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	assert(injectCs && integrateCs);
	if (injectCs && integrateCs) {
		D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
		desc.pRootSignature = rootSignature_.Get();
		desc.CS = { injectCs->GetBufferPointer(), injectCs->GetBufferSize() };
		HRESULT hr = dxCommon_->GetDevice()->CreateComputePipelineState(&desc, IID_PPV_ARGS(&injectPso_));
		assert(SUCCEEDED(hr));
		desc.CS = { integrateCs->GetBufferPointer(), integrateCs->GetBufferSize() };
		hr = dxCommon_->GetDevice()->CreateComputePipelineState(&desc, IID_PPV_ARGS(&integratePso_));
		assert(SUCCEEDED(hr));
		(void)hr;
	}
}

void VolumetricFog::CreateRootSignature()
{
	// [0] CBV b0 VolumetricFogConstants
	// [1] CBV b1 LightGroupGPU
	// [2] SRV t0 gLights
	// [3] SRV t1 gClusters
	// [4] SRV t2 gClusterLights
	// [5] SRV t3 gVolumes
	// [6] Table t4 directional shadow map (1 SRV)
	// [7] Table t5..t6 spot + point shadow maps (2 SRVs)
	// [8] Table t7 input 3D volume (1 SRV)
	// [9] Table u0 output 3D volume (1 UAV)
	// Root signature cost: 2 CBVs (4) + 4 SRVs (8) + 4 Tables (4) = 16 DWORDs (budget: 64).
	D3D12_DESCRIPTOR_RANGE dirShadowRange{};
	dirShadowRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	dirShadowRange.NumDescriptors = 1;
	dirShadowRange.BaseShaderRegister = 4;

	D3D12_DESCRIPTOR_RANGE localShadowRange{};
	localShadowRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	localShadowRange.NumDescriptors = 2;
	localShadowRange.BaseShaderRegister = 5;

	D3D12_DESCRIPTOR_RANGE inputVolRange{};
	inputVolRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	inputVolRange.NumDescriptors = 1;
	inputVolRange.BaseShaderRegister = 7;

	D3D12_DESCRIPTOR_RANGE outVolRange{};
	outVolRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
	outVolRange.NumDescriptors = 1;
	outVolRange.BaseShaderRegister = 0;

	D3D12_ROOT_PARAMETER params[10] = {};
	params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	params[0].Descriptor.ShaderRegister = 0;
	params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	params[1].Descriptor.ShaderRegister = 1;
	for (uint32_t i = 0; i < 4; ++i) {
		params[2 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		params[2 + i].Descriptor.ShaderRegister = i;
	}
	params[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[6].DescriptorTable = { 1, &dirShadowRange };
	params[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[7].DescriptorTable = { 1, &localShadowRange };
	params[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[8].DescriptorTable = { 1, &inputVolRange };
	params[9].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[9].DescriptorTable = { 1, &outVolRange };

	D3D12_STATIC_SAMPLER_DESC samplers[2] = {};
	samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	samplers[0].AddressU = samplers[0].AddressV = samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	samplers[0].MaxLOD = D3D12_FLOAT32_MAX;
	samplers[0].ShaderRegister = 0;
	samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

	samplers[1].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
	samplers[1].AddressU = samplers[1].AddressV = samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	samplers[1].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
	samplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	samplers[1].MaxLOD = D3D12_FLOAT32_MAX;
	samplers[1].ShaderRegister = 1;
	samplers[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

	D3D12_ROOT_SIGNATURE_DESC desc{};
	desc.pParameters = params;
	desc.NumParameters = _countof(params);
	desc.pStaticSamplers = samplers;
	desc.NumStaticSamplers = _countof(samplers);

	Microsoft::WRL::ComPtr<ID3DBlob> sigBlob, errBlob;
	HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &sigBlob, &errBlob);
	assert(SUCCEEDED(hr));
	hr = dxCommon_->GetDevice()->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(), IID_PPV_ARGS(&rootSignature_));
	assert(SUCCEEDED(hr));
	(void)hr;
}

bool VolumetricFog::Reload(DXCManager* dxc, const std::wstring& shaderDir,
	std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired, std::string* error)
{
	if (!dxc || !dxCommon_ || !dxCommon_->GetDevice() || !rootSignature_) {
		if (error) *error = "VolumetricFog is not initialised.";
		return false;
	}
	auto injectCs = dxc->TryCompileShader(shaderDir + L"/VolumetricFog.Inject.CS.hlsl", L"cs_6_0", error);
	if (!injectCs) return false;
	auto integrateCs = dxc->TryCompileShader(shaderDir + L"/VolumetricFog.Integrate.CS.hlsl", L"cs_6_0", error);
	if (!integrateCs) return false;

	D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
	desc.pRootSignature = rootSignature_.Get();
	desc.CS = { injectCs->GetBufferPointer(), injectCs->GetBufferSize() };
	Microsoft::WRL::ComPtr<ID3D12PipelineState> freshInject, freshIntegrate;
	if (FAILED(dxCommon_->GetDevice()->CreateComputePipelineState(&desc, IID_PPV_ARGS(&freshInject)))) {
		if (error) *error = "CreateComputePipelineState failed for VolumetricFog.Inject.";
		return false;
	}
	desc.CS = { integrateCs->GetBufferPointer(), integrateCs->GetBufferSize() };
	if (FAILED(dxCommon_->GetDevice()->CreateComputePipelineState(&desc, IID_PPV_ARGS(&freshIntegrate)))) {
		if (error) *error = "CreateComputePipelineState failed for VolumetricFog.Integrate.";
		return false;
	}
	if (injectPso_) retired.push_back(injectPso_);
	if (integratePso_) retired.push_back(integratePso_);
	injectPso_ = std::move(freshInject);
	integratePso_ = std::move(freshIntegrate);
	historyValid_ = false;
	return true;
}

bool VolumetricFog::EnsureVolumesAllocated()
{
	if (integratedTex_ && injectTex_[0] && injectTex_[1]) return true;
	if (!dxCommon_ || !dxCommon_->GetDevice() || dxCommon_->IsDeviceLost()) return false;
	ID3D12Device* device = dxCommon_->GetDevice();

	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
	desc.Width = kGridX;
	desc.Height = kGridY;
	desc.DepthOrArraySize = kGridZ;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
	desc.SampleDesc.Count = 1;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;

	auto createVol = [&](Microsoft::WRL::ComPtr<ID3D12Resource>& res, uint32_t& srvIdx, uint32_t& uavIdx,
		D3D12_GPU_DESCRIPTOR_HANDLE& srvGpu, D3D12_GPU_DESCRIPTOR_HANDLE& uavGpu, D3D12_RESOURCE_STATES initState) -> bool {
		HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, initState, nullptr, IID_PPV_ARGS(&res));
		if (dxCommon_->CheckDeviceLost(hr, "VolumetricFog::EnsureVolumesAllocated") || !res) return false;
		srvIdx = dxCommon_->AllocateSrvIndex();
		uavIdx = dxCommon_->AllocateSrvIndex();
		if (srvIdx == DirectXCommon::kInvalidSrvIndex || uavIdx == DirectXCommon::kInvalidSrvIndex) return false;

		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
		srvDesc.Format = desc.Format;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Texture3D.MipLevels = 1;
		device->CreateShaderResourceView(res.Get(), &srvDesc, dxCommon_->GetSrvCPUDescriptorHandle(srvIdx));
		srvGpu = dxCommon_->GetSrvGPUDescriptorHandle(srvIdx);

		D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc{};
		uavDesc.Format = desc.Format;
		uavDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE3D;
		uavDesc.Texture3D.MipSlice = 0;
		uavDesc.Texture3D.FirstWSlice = 0;
		uavDesc.Texture3D.WSize = kGridZ;
		device->CreateUnorderedAccessView(res.Get(), nullptr, &uavDesc, dxCommon_->GetSrvCPUDescriptorHandle(uavIdx));
		uavGpu = dxCommon_->GetSrvGPUDescriptorHandle(uavIdx);
		return true;
	};

	if (!createVol(injectTex_[0], injectSrvIdx_[0], injectUavIdx_[0], injectSrv_[0], injectUav_[0], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE)
		|| !createVol(injectTex_[1], injectSrvIdx_[1], injectUavIdx_[1], injectSrv_[1], injectUav_[1], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE)
		|| !createVol(integratedTex_, integratedSrvIdx_, integratedUavIdx_, integratedSrv_, integratedUav_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)) {
		ReleaseVolumes();
		return false;
	}
	historyValid_ = false;
	return true;
}

void VolumetricFog::ReleaseVolumes()
{
	if (!dxCommon_) return;
	for (int i = 0; i < 2; ++i) {
		if (injectTex_[i]) { dxCommon_->DeferRelease(injectTex_[i]); injectTex_[i].Reset(); }
		if (injectSrvIdx_[i] != DirectXCommon::kInvalidSrvIndex) { dxCommon_->FreeSrvIndex(injectSrvIdx_[i]); injectSrvIdx_[i] = DirectXCommon::kInvalidSrvIndex; }
		if (injectUavIdx_[i] != DirectXCommon::kInvalidSrvIndex) { dxCommon_->FreeSrvIndex(injectUavIdx_[i]); injectUavIdx_[i] = DirectXCommon::kInvalidSrvIndex; }
		injectSrv_[i] = {};
		injectUav_[i] = {};
	}
	if (integratedTex_) { dxCommon_->DeferRelease(integratedTex_); integratedTex_.Reset(); }
	if (integratedSrvIdx_ != DirectXCommon::kInvalidSrvIndex) { dxCommon_->FreeSrvIndex(integratedSrvIdx_); integratedSrvIdx_ = DirectXCommon::kInvalidSrvIndex; }
	if (integratedUavIdx_ != DirectXCommon::kInvalidSrvIndex) { dxCommon_->FreeSrvIndex(integratedUavIdx_); integratedUavIdx_ = DirectXCommon::kInvalidSrvIndex; }
	integratedSrv_ = {};
	integratedUav_ = {};
	historyValid_ = false;
}

bool VolumetricFog::Render(ID3D12GraphicsCommandList* cmdList, const Camera& camera, LightGroup& lights, ShadowMap& shadowMap,
	const VolumetricFogSettings& settings, const std::vector<FogVolumeGPU>& volumes)
{
	if (!cmdList || !dxCommon_ || dxCommon_->IsDeviceLost() || !rootSignature_ || !injectPso_ || !integratePso_) return false;
	const Matrix4x4& proj = camera.GetProjectionMatrix();
	if (proj.m[3][3] != 0.0f) return false; // perspective views only
	if (!EnsureVolumesAllocated()) return false;

	const Matrix4x4& view = camera.GetViewMatrix();
	const Vector3 right{ view.m[0][0], view.m[1][0], view.m[2][0] };
	const Vector3 up{ view.m[0][1], view.m[1][1], view.m[2][1] };
	const Vector3 forward{ view.m[0][2], view.m[1][2], view.m[2][2] };
	const Vector4 viewDepthRow{ view.m[0][2], view.m[1][2], view.m[2][2], view.m[3][2] };

	const float tanHalfFovX = (std::abs(proj.m[0][0]) > 1e-6f) ? (1.0f / proj.m[0][0]) : 1.0f;
	const float tanHalfFovY = (std::abs(proj.m[1][1]) > 1e-6f) ? (1.0f / proj.m[1][1]) : 1.0f;
	const float nearZ = (std::max)(camera.nearClip, 0.1f);
	const float maxDist = (std::max)(settings.distance, nearZ + 1.0f);
	lastNearZ_ = nearZ;
	lastMaxDistance_ = maxDist;

	const size_t volCount = (std::min)(volumes.size(), kMaxVolumes);
	static const FogVolumeGPU kDummyVolume{};
	const D3D12_GPU_VIRTUAL_ADDRESS volAddr = volCount > 0
		? dxCommon_->UploadData(volumes.data(), volCount * sizeof(FogVolumeGPU))
		: dxCommon_->UploadData(&kDummyVolume, sizeof(kDummyVolume));
	if (volAddr == 0) return false;

	VolumetricFogConstants cb{};
	cb.camPos = { camera.translation.x, camera.translation.y, camera.translation.z, tanHalfFovX };
	cb.camRight = { right.x, right.y, right.z, tanHalfFovY };
	cb.camUp = { up.x, up.y, up.z, nearZ };
	cb.camForward = { forward.x, forward.y, forward.z, maxDist };
	cb.fogColorDensity = { settings.fogColor.x, settings.fogColor.y, settings.fogColor.z, (std::max)(settings.density, 0.0f) };
	cb.fogParams = { settings.fogHeight, (std::max)(settings.fogHeightFalloff, 0.0f), std::clamp(settings.anisotropy, -0.85f, 0.85f), (std::max)(settings.sunScattering, 0.0f) };
	cb.fogParams2 = { (std::max)(settings.localScattering, 0.0f), std::clamp(settings.historyBlend, 0.0f, 0.95f),
		static_cast<float>(volCount), static_cast<float>(dxCommon_->GetFrameIndex() & 63ull) };
	cb.gridInfo[0] = kGridX;
	cb.gridInfo[1] = kGridY;
	cb.gridInfo[2] = kGridZ;
	cb.gridInfo[3] = historyValid_ ? 1u : 0u;
	cb.prevViewProj = prevViewProj_;
	cb.prevViewDepthRow = prevViewDepthRow_;

	const D3D12_GPU_VIRTUAL_ADDRESS cbAddr = dxCommon_->UploadConstants(cb);
	if (cbAddr == 0) return false;

	const uint32_t curIdx = historyIndex_;
	const uint32_t prevIdx = 1u - historyIndex_;

	D3D12_RESOURCE_BARRIER toUav{};
	toUav.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	toUav.Transition = { injectTex_[curIdx].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
		D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS };
	cmdList->ResourceBarrier(1, &toUav);

	ID3D12DescriptorHeap* heaps[] = { dxCommon_->GetSrvDescriptorHeap() };
	cmdList->SetDescriptorHeaps(1, heaps);
	cmdList->SetComputeRootSignature(rootSignature_.Get());
	cmdList->SetComputeRootConstantBufferView(0, cbAddr);
	lights.BindCompute(cmdList, 1, 2, 3, 4);
	cmdList->SetComputeRootShaderResourceView(5, volAddr);
	cmdList->SetComputeRootDescriptorTable(6, shadowMap.GetSrvGPUHandle());
	cmdList->SetComputeRootDescriptorTable(7, shadowMap.GetLocalShadowsSrvGPUHandle());
	cmdList->SetComputeRootDescriptorTable(8, injectSrv_[prevIdx]);
	cmdList->SetComputeRootDescriptorTable(9, injectUav_[curIdx]);

	// Pass 1: Inject medium + directional/local scattering + temporal reprojection
	cmdList->SetPipelineState(injectPso_.Get());
	cmdList->Dispatch((kGridX + 7u) / 8u, (kGridY + 7u) / 8u, kGridZ);

	D3D12_RESOURCE_BARRIER midBarriers[2] = {};
	midBarriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	midBarriers[0].Transition = { injectTex_[curIdx].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE };
	midBarriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	midBarriers[1].Transition = { integratedTex_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS };
	cmdList->ResourceBarrier(2, midBarriers);

	// Pass 2: Front-to-back analytical integration along Z
	cmdList->SetPipelineState(integratePso_.Get());
	cmdList->SetComputeRootDescriptorTable(8, injectSrv_[curIdx]);
	cmdList->SetComputeRootDescriptorTable(9, integratedUav_);
	cmdList->Dispatch((kGridX + 7u) / 8u, (kGridY + 7u) / 8u, 1u);

	D3D12_RESOURCE_BARRIER doneBarrier{};
	doneBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	doneBarrier.Transition = { integratedTex_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE };
	cmdList->ResourceBarrier(1, &doneBarrier);

	historyIndex_ = prevIdx;
	prevViewProj_ = camera.GetViewProjectionMatrix();
	prevViewDepthRow_ = viewDepthRow;
	historyValid_ = true;
	return true;
}
