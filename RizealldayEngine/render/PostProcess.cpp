#include "base/DirectXCommon.h"
#include "render/GraphPreamble.h"
#include "base/DXCManager.h"
#include "render/PostProcess.h"
#include "render/AutoExposureMath.h"
#include "base/RenderTexture.h"
#include <algorithm>
#include <cassert>
#include <cstring>

PostProcess::~PostProcess()
{
	if (!dxCommon_) return;
	for (Target& t : effectTargets_) ReleaseTarget(t);
	ReleaseTarget(fxaaSource_);
	for (Target& t : bloom_) ReleaseTarget(t);
	for (Target& t : ssao_) ReleaseTarget(t);
	ReleaseTarget(diffusion_);
	ReleaseTarget(dofHalf_);
	ReleaseTarget(dofNear_);
	ReleaseTarget(dofFar_);
	ReleaseTarget(ssr_);
	for (Target& t : taaHistory_) ReleaseTarget(t);
	if (historyTex_) dxCommon_->DeferRelease(historyTex_);
	if (capturedTex_) dxCommon_->DeferRelease(capturedTex_);
	if (ssaoPass_) dxCommon_->DeferRelease(ssaoPass_);
	if (ssaoBlur_) dxCommon_->DeferRelease(ssaoBlur_);
	if (dofDown_) dxCommon_->DeferRelease(dofDown_);
	if (dofGather_) dxCommon_->DeferRelease(dofGather_);
	if (dofComposite_) dxCommon_->DeferRelease(dofComposite_);
	if (ssrPass_) dxCommon_->DeferRelease(ssrPass_);
	if (ssrComposite_) dxCommon_->DeferRelease(ssrComposite_);
	if (sssPass_) dxCommon_->DeferRelease(sssPass_);
	if (taaPass_) dxCommon_->DeferRelease(taaPass_);
	if (motionBlurPass_) dxCommon_->DeferRelease(motionBlurPass_);
	for (auto& [file, pso] : effectPsos_) {
		if (pso) dxCommon_->DeferRelease(pso);
	}
	if (compositeFinal_) dxCommon_->DeferRelease(compositeFinal_);
	if (compositeTemp_) dxCommon_->DeferRelease(compositeTemp_);
	if (compositeToEffect_) dxCommon_->DeferRelease(compositeToEffect_);
	if (fxaaFinal_) dxCommon_->DeferRelease(fxaaFinal_);
	if (bloomDown_) dxCommon_->DeferRelease(bloomDown_);
	if (bloomUp_) dxCommon_->DeferRelease(bloomUp_);
	if (autoExposureHistPso_) dxCommon_->DeferRelease(autoExposureHistPso_);
	if (autoExposureAdaptPso_) dxCommon_->DeferRelease(autoExposureAdaptPso_);
	if (autoExposureRootSignature_) dxCommon_->DeferRelease(autoExposureRootSignature_);
	if (histogramBuffer_) dxCommon_->DeferRelease(histogramBuffer_);
	if (exposureBuffer_) dxCommon_->DeferRelease(exposureBuffer_);
	for (auto& rb : exposureReadback_) {
		if (rb) dxCommon_->DeferRelease(rb);
	}
	if (neutral3dTex_) dxCommon_->DeferRelease(neutral3dTex_);
	if (neutral3dSrvIndex_ != DirectXCommon::kInvalidSrvIndex) {
		dxCommon_->FreeSrvIndex(neutral3dSrvIndex_);
		neutral3dSrvIndex_ = DirectXCommon::kInvalidSrvIndex;
	}
	if (rootSignature_) dxCommon_->DeferRelease(rootSignature_);
}

static_assert(DirectXCommon::kPostRtvBaseIndex + PostProcess::kRtvCount <= DirectXCommon::kScenePostRtvBaseIndex);
static_assert(DirectXCommon::kScenePostRtvBaseIndex + PostProcess::kRtvCount <= DirectXCommon::kSceneGbufferRtvBaseIndex);
static_assert(DirectXCommon::kSceneGbufferRtvBaseIndex + 6 <= DirectXCommon::kMaxRtvDescriptors);

void PostProcess::Initialize(DirectXCommon* dxCommon, DXCManager* dxc, uint32_t rtvBase)
{
	dxCommon_ = dxCommon;
	dxc_ = dxc;
	rtvBase_ = rtvBase;
	CreateRootSignature();

	auto compile = [dxc](const wchar_t* file, const wchar_t* profile) {
		auto blob = dxc->CompileShader(file, profile, dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
		assert(blob != nullptr);
		return blob;
	};
	vertexShader_ = compile(L"shaders/Post.VS.hlsl", L"vs_6_0");
	auto composite = compile(L"shaders/Post.Composite.PS.hlsl", L"ps_6_0");
	auto fxaa = compile(L"shaders/Post.Fxaa.PS.hlsl", L"ps_6_0");
	auto down = compile(L"shaders/Post.BloomDown.PS.hlsl", L"ps_6_0");
	auto up = compile(L"shaders/Post.BloomUp.PS.hlsl", L"ps_6_0");

	compositeFinal_ = CreatePso(composite.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, true, false);
	compositeTemp_ = CreatePso(composite.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, false, false);
	compositeToEffect_ = CreatePso(composite.Get(), DirectXCommon::kSceneColorFormat, false, false); // before effects after tone mapping
	fxaaFinal_ = CreatePso(fxaa.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, true, false);
	bloomDown_ = CreatePso(down.Get(), DirectXCommon::kSceneColorFormat, false, false);
	bloomUp_ = CreatePso(up.Get(), DirectXCommon::kSceneColorFormat, false, true);
	ssaoPass_ = CreatePso(compile(L"shaders/Post.Ssao.PS.hlsl", L"ps_6_0").Get(), DXGI_FORMAT_R8_UNORM, false, false);
	ssaoBlur_ = CreatePso(compile(L"shaders/Post.SsaoBlur.PS.hlsl", L"ps_6_0").Get(), DXGI_FORMAT_R8_UNORM, false, false);
	dofDown_ = CreatePso(compile(L"shaders/Post.DofDown.PS.hlsl", L"ps_6_0").Get(), DirectXCommon::kSceneColorFormat, false, false);
	dofGather_ = CreatePso(compile(L"shaders/Post.DofGather.PS.hlsl", L"ps_6_0").Get(), DirectXCommon::kSceneColorFormat, false, false);
	dofComposite_ = CreatePso(compile(L"shaders/Post.DofComposite.PS.hlsl", L"ps_6_0").Get(), DirectXCommon::kSceneColorFormat, false, false);
	ssrPass_ = CreatePso(compile(L"shaders/Post.Ssr.PS.hlsl", L"ps_6_0").Get(), DirectXCommon::kSceneColorFormat, false, false);
	ssrComposite_ = CreatePso(compile(L"shaders/Post.SsrComposite.PS.hlsl", L"ps_6_0").Get(), DirectXCommon::kSceneColorFormat, false, false);
	sssPass_ = CreatePso(compile(L"shaders/Post.Sss.PS.hlsl", L"ps_6_0").Get(), DirectXCommon::kSceneColorFormat, false, false);
	taaPass_ = CreatePso(compile(L"shaders/Post.Taa.PS.hlsl", L"ps_6_0").Get(), DirectXCommon::kSceneColorFormat, false, false);
	motionBlurPass_ = CreatePso(compile(L"shaders/Post.MotionBlur.PS.hlsl", L"ps_6_0").Get(), DirectXCommon::kSceneColorFormat, false, false);
	CreateAutoExposureResources(dxc);

	// 1x1x1 neutral Texture3D fallback so Post.Composite's Texture3D t5 always has a dimension-matched SRV bound
	if (ID3D12Device* device = dxCommon_->GetDevice()) {
		D3D12_RESOURCE_DESC d3{};
		d3.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
		d3.Width = 1;
		d3.Height = 1;
		d3.DepthOrArraySize = 1;
		d3.MipLevels = 1;
		d3.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
		d3.SampleDesc.Count = 1;
		D3D12_HEAP_PROPERTIES hp{};
		hp.Type = D3D12_HEAP_TYPE_DEFAULT;
		HRESULT hr3 = device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d3,
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&neutral3dTex_));
		assert(SUCCEEDED(hr3));
		(void)hr3;
		if (neutral3dTex_) {
			neutral3dSrvIndex_ = dxCommon_->AllocateSrvIndex();
			D3D12_SHADER_RESOURCE_VIEW_DESC sd3{};
			sd3.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
			sd3.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
			sd3.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			sd3.Texture3D.MipLevels = 1;
			device->CreateShaderResourceView(neutral3dTex_.Get(), &sd3, dxCommon_->GetSrvCPUDescriptorHandle(neutral3dSrvIndex_));
			neutral3dSrv_ = dxCommon_->GetSrvGPUDescriptorHandle(neutral3dSrvIndex_);
		}
	}
}

void PostProcess::CreateAutoExposureResources(DXCManager* dxc)
{
	ID3D12Device* device = dxCommon_->GetDevice();
	if (!device || !dxc) return;

	D3D12_DESCRIPTOR_RANGE sceneRange{};
	sceneRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	sceneRange.NumDescriptors = 1;
	sceneRange.BaseShaderRegister = 0;

	D3D12_ROOT_PARAMETER params[4] = {};
	params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	params[0].Constants.ShaderRegister = 0;
	params[0].Constants.Num32BitValues = 16;
	params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[1].DescriptorTable.NumDescriptorRanges = 1;
	params[1].DescriptorTable.pDescriptorRanges = &sceneRange;
	params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
	params[2].Descriptor.ShaderRegister = 0;
	params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
	params[3].Descriptor.ShaderRegister = 1;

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
	hr = device->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(), IID_PPV_ARGS(&autoExposureRootSignature_));
	assert(SUCCEEDED(hr));

	auto histCs = dxc->CompileShader(L"shaders/Post.AutoExposureHistogram.CS.hlsl", L"cs_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	auto adaptCs = dxc->CompileShader(L"shaders/Post.AutoExposureAdapt.CS.hlsl", L"cs_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	assert(histCs && adaptCs);
	if (histCs && adaptCs) {
		D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
		desc.pRootSignature = autoExposureRootSignature_.Get();
		desc.CS = { histCs->GetBufferPointer(), histCs->GetBufferSize() };
		hr = device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&autoExposureHistPso_));
		assert(SUCCEEDED(hr));
		desc.CS = { adaptCs->GetBufferPointer(), adaptCs->GetBufferSize() };
		hr = device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&autoExposureAdaptPso_));
		assert(SUCCEEDED(hr));
	}

	D3D12_HEAP_PROPERTIES defaultHeap{};
	defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC bufDesc{};
	bufDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	bufDesc.Width = 256;
	bufDesc.Height = 1;
	bufDesc.DepthOrArraySize = 1;
	bufDesc.MipLevels = 1;
	bufDesc.SampleDesc.Count = 1;
	bufDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	bufDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

	hr = device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &bufDesc,
		D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&histogramBuffer_));
	assert(SUCCEEDED(hr));
	// Buffers on the DEFAULT heap start in COMMON (D3D12 ignores other initial states for buffers)
	hr = device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &bufDesc,
		D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&exposureBuffer_));
	assert(SUCCEEDED(hr));
	exposureBufferState_ = D3D12_RESOURCE_STATE_COMMON;

	D3D12_HEAP_PROPERTIES readbackHeap{};
	readbackHeap.Type = D3D12_HEAP_TYPE_READBACK;
	D3D12_RESOURCE_DESC rbDesc = bufDesc;
	rbDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
	for (uint32_t i = 0; i < 2; ++i) {
		hr = device->CreateCommittedResource(&readbackHeap, D3D12_HEAP_FLAG_NONE, &rbDesc,
			D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&exposureReadback_[i]));
		assert(SUCCEEDED(hr));
		exposureReadbackValid_[i] = false;
	}
	exposureResetPending_ = true;
	lastAdaptedExposure_ = 1.0f;
	(void)hr;
}

bool PostProcess::Reload(DXCManager* dxc, const std::wstring& shaderDir, std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired, std::string* error)
{
	if (!dxc || !dxCommon_ || !dxCommon_->GetDevice() || !rootSignature_) {
		if (error) *error = "PostProcess is not initialised.";
		return false;
	}
	auto vs = dxc->TryCompileShader(shaderDir + L"/Post.VS.hlsl", L"vs_6_0", error);
	if (!vs) return false;
	auto composite = dxc->TryCompileShader(shaderDir + L"/Post.Composite.PS.hlsl", L"ps_6_0", error);
	if (!composite) return false;
	auto fxaa = dxc->TryCompileShader(shaderDir + L"/Post.Fxaa.PS.hlsl", L"ps_6_0", error);
	if (!fxaa) return false;
	auto down = dxc->TryCompileShader(shaderDir + L"/Post.BloomDown.PS.hlsl", L"ps_6_0", error);
	if (!down) return false;
	auto up = dxc->TryCompileShader(shaderDir + L"/Post.BloomUp.PS.hlsl", L"ps_6_0", error);
	if (!up) return false;
	auto ssao = dxc->TryCompileShader(shaderDir + L"/Post.Ssao.PS.hlsl", L"ps_6_0", error);
	if (!ssao) return false;
	auto ssaoBlur = dxc->TryCompileShader(shaderDir + L"/Post.SsaoBlur.PS.hlsl", L"ps_6_0", error);
	if (!ssaoBlur) return false;
	auto dofDown = dxc->TryCompileShader(shaderDir + L"/Post.DofDown.PS.hlsl", L"ps_6_0", error);
	if (!dofDown) return false;
	auto dofGather = dxc->TryCompileShader(shaderDir + L"/Post.DofGather.PS.hlsl", L"ps_6_0", error);
	if (!dofGather) return false;
	auto dofComposite = dxc->TryCompileShader(shaderDir + L"/Post.DofComposite.PS.hlsl", L"ps_6_0", error);
	if (!dofComposite) return false;
	auto ssr = dxc->TryCompileShader(shaderDir + L"/Post.Ssr.PS.hlsl", L"ps_6_0", error);
	if (!ssr) return false;
	auto ssrComposite = dxc->TryCompileShader(shaderDir + L"/Post.SsrComposite.PS.hlsl", L"ps_6_0", error);
	if (!ssrComposite) return false;
	auto sss = dxc->TryCompileShader(shaderDir + L"/Post.Sss.PS.hlsl", L"ps_6_0", error);
	if (!sss) return false;
	auto taa = dxc->TryCompileShader(shaderDir + L"/Post.Taa.PS.hlsl", L"ps_6_0", error);
	if (!taa) return false;
	auto motionBlur = dxc->TryCompileShader(shaderDir + L"/Post.MotionBlur.PS.hlsl", L"ps_6_0", error);
	if (!motionBlur) return false;
	auto histCs = dxc->TryCompileShader(shaderDir + L"/Post.AutoExposureHistogram.CS.hlsl", L"cs_6_0", error);
	if (!histCs) return false;
	auto adaptCs = dxc->TryCompileShader(shaderDir + L"/Post.AutoExposureAdapt.CS.hlsl", L"cs_6_0", error);
	if (!adaptCs) return false;

	auto freshCompositeFinal = CreatePso(composite.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, true, false, vs.Get());
	auto freshCompositeTemp = CreatePso(composite.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, false, false, vs.Get());
	auto freshCompositeToEffect = CreatePso(composite.Get(), DirectXCommon::kSceneColorFormat, false, false, vs.Get());
	auto freshFxaaFinal = CreatePso(fxaa.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, true, false, vs.Get());
	auto freshBloomDown = CreatePso(down.Get(), DirectXCommon::kSceneColorFormat, false, false, vs.Get());
	auto freshBloomUp = CreatePso(up.Get(), DirectXCommon::kSceneColorFormat, false, true, vs.Get());
	auto freshSsao = CreatePso(ssao.Get(), DXGI_FORMAT_R8_UNORM, false, false, vs.Get());
	auto freshSsaoBlur = CreatePso(ssaoBlur.Get(), DXGI_FORMAT_R8_UNORM, false, false, vs.Get());
	auto freshDofDown = CreatePso(dofDown.Get(), DirectXCommon::kSceneColorFormat, false, false, vs.Get());
	auto freshDofGather = CreatePso(dofGather.Get(), DirectXCommon::kSceneColorFormat, false, false, vs.Get());
	auto freshDofComposite = CreatePso(dofComposite.Get(), DirectXCommon::kSceneColorFormat, false, false, vs.Get());
	auto freshSsr = CreatePso(ssr.Get(), DirectXCommon::kSceneColorFormat, false, false, vs.Get());
	auto freshSsrComposite = CreatePso(ssrComposite.Get(), DirectXCommon::kSceneColorFormat, false, false, vs.Get());
	auto freshSss = CreatePso(sss.Get(), DirectXCommon::kSceneColorFormat, false, false, vs.Get());
	auto freshTaa = CreatePso(taa.Get(), DirectXCommon::kSceneColorFormat, false, false, vs.Get());
	auto freshMotionBlur = CreatePso(motionBlur.Get(), DirectXCommon::kSceneColorFormat, false, false, vs.Get());
	Microsoft::WRL::ComPtr<ID3D12PipelineState> freshHistPso, freshAdaptPso;
	if (autoExposureRootSignature_) {
		D3D12_COMPUTE_PIPELINE_STATE_DESC csDesc{};
		csDesc.pRootSignature = autoExposureRootSignature_.Get();
		csDesc.CS = { histCs->GetBufferPointer(), histCs->GetBufferSize() };
		if (FAILED(dxCommon_->GetDevice()->CreateComputePipelineState(&csDesc, IID_PPV_ARGS(&freshHistPso)))) {
			if (error) *error = "CreateComputePipelineState failed for Post.AutoExposureHistogram.";
			return false;
		}
		csDesc.CS = { adaptCs->GetBufferPointer(), adaptCs->GetBufferSize() };
		if (FAILED(dxCommon_->GetDevice()->CreateComputePipelineState(&csDesc, IID_PPV_ARGS(&freshAdaptPso)))) {
			if (error) *error = "CreateComputePipelineState failed for Post.AutoExposureAdapt.";
			return false;
		}
	}
	if (!freshCompositeFinal || !freshCompositeTemp || !freshCompositeToEffect || !freshFxaaFinal ||
		!freshBloomDown || !freshBloomUp || !freshSsao || !freshSsaoBlur ||
		!freshDofDown || !freshDofGather || !freshDofComposite || !freshSsr || !freshSsrComposite || !freshSss ||
		!freshTaa || !freshMotionBlur) {
		if (error) *error = "CreateGraphicsPipelineState failed for PostProcess.";
		return false;
	}

	// Recompile any active file-based screen effect shaders before swapping anything
	std::map<std::wstring, Microsoft::WRL::ComPtr<ID3D12PipelineState>> freshFileEffects;
	for (const auto& [name, oldPso] : effectPsos_) {
		if (name.starts_with(L"graph:") || !oldPso) continue;
		std::wstring path = name;
		if (name.starts_with(L"shaders/") || name.starts_with(L"shaders\\")) {
			path = shaderDir + L"/" + name.substr(8);
		}
		auto blob = dxc->TryCompileShader(path, L"ps_6_0", error);
		if (!blob) return false;
		auto pso = CreatePso(blob.Get(), DirectXCommon::kSceneColorFormat, false, false, vs.Get());
		if (!pso) {
			if (error) *error = "CreateGraphicsPipelineState failed for screen effect shader.";
			return false;
		}
		freshFileEffects.emplace(name, std::move(pso));
	}

	auto retire = [&](Microsoft::WRL::ComPtr<ID3D12PipelineState>& p) { if (p) retired.push_back(p); };
	retire(compositeFinal_);
	retire(compositeTemp_);
	retire(compositeToEffect_);
	retire(fxaaFinal_);
	retire(bloomDown_);
	retire(bloomUp_);
	retire(ssaoPass_);
	retire(ssaoBlur_);
	retire(dofDown_);
	retire(dofGather_);
	retire(dofComposite_);
	retire(ssrPass_);
	retire(ssrComposite_);
	retire(sssPass_);
	retire(taaPass_);
	retire(motionBlurPass_);
	if (freshHistPso) { retire(autoExposureHistPso_); autoExposureHistPso_ = std::move(freshHistPso); }
	if (freshAdaptPso) { retire(autoExposureAdaptPso_); autoExposureAdaptPso_ = std::move(freshAdaptPso); }
	vertexShader_ = std::move(vs);
	compositeFinal_ = std::move(freshCompositeFinal);
	compositeTemp_ = std::move(freshCompositeTemp);
	compositeToEffect_ = std::move(freshCompositeToEffect);
	fxaaFinal_ = std::move(freshFxaaFinal);
	bloomDown_ = std::move(freshBloomDown);
	bloomUp_ = std::move(freshBloomUp);
	ssaoPass_ = std::move(freshSsao);
	ssaoBlur_ = std::move(freshSsaoBlur);
	dofDown_ = std::move(freshDofDown);
	dofGather_ = std::move(freshDofGather);
	dofComposite_ = std::move(freshDofComposite);
	ssrPass_ = std::move(freshSsr);
	ssrComposite_ = std::move(freshSsrComposite);
	sssPass_ = std::move(freshSss);
	taaPass_ = std::move(freshTaa);
	motionBlurPass_ = std::move(freshMotionBlur);

	// Retire every cached screen effect PSO: file effects swap in place; graph effects clear so the editor rebuilds them
	for (auto it = effectPsos_.begin(); it != effectPsos_.end();) {
		ID3D12PipelineState* oldRaw = it->second.Get();
		if (it->second) retired.push_back(it->second);
		auto found = freshFileEffects.find(it->first);
		if (found != freshFileEffects.end()) {
			ID3D12PipelineState* newRaw = found->second.Get();
			for (ScreenEffect& slot : effects_) {
				if (slot.pso == oldRaw) slot.pso = newRaw;
			}
			it->second = std::move(found->second);
			++it;
		} else {
			for (ScreenEffect& slot : effects_) {
				if (slot.pso == oldRaw) slot.pso = nullptr;
			}
			it = effectPsos_.erase(it);
		}
	}
	return true;
}

void PostProcess::CreateRootSignature()
{
	// t0..t3 scene / bloom / depth / occlusion, t4..t7 a screen effect's textures, t8 the effect's input,
	// [10] = t0..t7, space1: ViewTextures contiguous 8-SRV table, [11] = t9 root SRV: adapted exposure buffer.
	// Root signature cost: 1 CBV (2) + 10 Descriptor Tables (10) + 1 SRV (2) = 14 DWORDs (budget: 64 DWORDs).
	D3D12_DESCRIPTOR_RANGE ranges[9] = {};
	D3D12_DESCRIPTOR_RANGE viewTexturesRange{};
	viewTexturesRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	viewTexturesRange.NumDescriptors = static_cast<UINT>(SceneGbuffer::ViewTextureSlot::Count);
	viewTexturesRange.BaseShaderRegister = 0;
	viewTexturesRange.RegisterSpace = 1;

	D3D12_ROOT_PARAMETER params[12] = {};
	params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	for (uint32_t i = 0; i < 9; ++i) {
		ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		ranges[i].NumDescriptors = 1;
		ranges[i].BaseShaderRegister = i;
		params[i + 1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		params[i + 1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		params[i + 1].DescriptorTable.NumDescriptorRanges = 1;
		params[i + 1].DescriptorTable.pDescriptorRanges = &ranges[i];
	}
	params[10].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[10].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	params[10].DescriptorTable.NumDescriptorRanges = 1;
	params[10].DescriptorTable.pDescriptorRanges = &viewTexturesRange;
	params[11].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	params[11].Descriptor.ShaderRegister = 9;
	params[11].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	D3D12_STATIC_SAMPLER_DESC samplers[3] = {};
	samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	samplers[0].AddressU = samplers[0].AddressV = samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	samplers[0].MaxLOD = D3D12_FLOAT32_MAX;
	samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	samplers[1] = samplers[0];
	samplers[1].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
	samplers[1].ShaderRegister = 1;
	samplers[2] = samplers[0];
	samplers[2].AddressU = samplers[2].AddressV = samplers[2].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	samplers[2].ShaderRegister = 2;

	D3D12_ROOT_SIGNATURE_DESC desc{};
	desc.pParameters = params;
	desc.NumParameters = _countof(params);
	desc.pStaticSamplers = samplers;
	desc.NumStaticSamplers = _countof(samplers);

	Microsoft::WRL::ComPtr<ID3DBlob> blob, errorBlob;
	HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errorBlob);
	assert(SUCCEEDED(hr));
	hr = dxCommon_->GetDevice()->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&rootSignature_));
	assert(SUCCEEDED(hr));
	(void)hr;
}

Microsoft::WRL::ComPtr<ID3D12PipelineState> PostProcess::CreatePso(IDxcBlob* ps, DXGI_FORMAT format, bool withDepthFormat, bool additive, IDxcBlob* vsOverride)
{
	IDxcBlob* vs = vsOverride ? vsOverride : vertexShader_.Get();
	if (!vs || !ps) return nullptr;
	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
	desc.pRootSignature = rootSignature_.Get();
	desc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
	desc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
	desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	desc.RasterizerState.DepthClipEnable = TRUE;
	D3D12_RENDER_TARGET_BLEND_DESC& blend = desc.BlendState.RenderTarget[0];
	blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	if (additive) {
		blend.BlendEnable = TRUE;
		blend.SrcBlend = D3D12_BLEND_ONE;
		blend.DestBlend = D3D12_BLEND_ONE;
		blend.BlendOp = D3D12_BLEND_OP_ADD;
		blend.SrcBlendAlpha = D3D12_BLEND_ONE;
		blend.DestBlendAlpha = D3D12_BLEND_ZERO;
		blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	}
	desc.NumRenderTargets = 1;
	desc.RTVFormats[0] = format;
	// The final output keeps its depth buffer bound (UI uses the same target), depth stays off
	desc.DSVFormat = withDepthFormat ? DXGI_FORMAT_D24_UNORM_S8_UINT : DXGI_FORMAT_UNKNOWN;
	desc.SampleDesc.Count = 1;
	desc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

	Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
	if (FAILED(dxCommon_->GetDevice()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso)))) return nullptr;
	return pso;
}

void PostProcess::CreateTarget(Target& target, uint32_t rtvIndex, uint32_t width, uint32_t height, DXGI_FORMAT format)
{
	ReleaseTarget(target);
	ID3D12Device* device = dxCommon_->GetDevice();

	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = width;
	desc.Height = height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = format;
	desc.SampleDesc.Count = 1;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_CLEAR_VALUE clear{};
	clear.Format = format;
	HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear, IID_PPV_ARGS(&target.resource));
	if (dxCommon_->CheckDeviceLost(hr, "PostProcess::CreateTarget") || !target.resource) return;

	target.rtvIndex = rtvIndex;
	target.rtv = dxCommon_->GetRtvCPUDescriptorHandle(rtvIndex);
	device->CreateRenderTargetView(target.resource.Get(), nullptr, target.rtv);
	target.srvIndex = dxCommon_->AllocateSrvIndex();
	if (target.srvIndex == DirectXCommon::kInvalidSrvIndex) { // heap full: no target rather than a write into slot 0xFFFFFFFF
		dxCommon_->DeferRelease(target.resource);
		target.resource.Reset();
		return;
	}
	target.srv = dxCommon_->GetSrvGPUDescriptorHandle(target.srvIndex);
	device->CreateShaderResourceView(target.resource.Get(), nullptr, dxCommon_->GetSrvCPUDescriptorHandle(target.srvIndex));
	target.width = width;
	target.height = height;
	target.format = format;
}

void PostProcess::ReleaseTarget(Target& target)
{
	if (target.resource) dxCommon_->DeferRelease(target.resource);
	target.resource.Reset();
	if (target.srvIndex != DirectXCommon::kInvalidSrvIndex) dxCommon_->FreeSrvIndex(target.srvIndex);
	target.srvIndex = DirectXCommon::kInvalidSrvIndex;
	target.width = target.height = 0;
}

void PostProcess::Resize(uint32_t width, uint32_t height)
{
	if (width == 0 || height == 0 || (fxaaSource_.width == width && fxaaSource_.height == height)) return;
	if (historyTex_) { dxCommon_->DeferRelease(historyTex_); historyTex_.Reset(); hasHistory_ = false; }
	if (capturedTex_) { dxCommon_->DeferRelease(capturedTex_); capturedTex_.Reset(); hasCapturedScreen_ = false; }
	uint32_t rtv = rtvBase_;
	for (Target& target : effectTargets_) CreateTarget(target, rtv++, width, height, DirectXCommon::kSceneColorFormat);
	CreateTarget(fxaaSource_, rtv++, width, height, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
	uint32_t w = width;
	uint32_t h = height;
	for (Target& level : bloom_) {
		w = (std::max)(w / 2u, 1u);
		h = (std::max)(h / 2u, 1u);
		CreateTarget(level, rtv++, w, h, DirectXCommon::kSceneColorFormat);
	}
	const uint32_t halfWidth = (std::max)(width / 2u, 1u);
	const uint32_t halfHeight = (std::max)(height / 2u, 1u);
	CreateTarget(ssao_[0], rtv++, halfWidth, halfHeight, DXGI_FORMAT_R8_UNORM);
	CreateTarget(ssao_[1], rtv++, halfWidth, halfHeight, DXGI_FORMAT_R8_UNORM);
	CreateTarget(diffusion_, rtv++, halfWidth, halfHeight, DirectXCommon::kSceneColorFormat);
	CreateTarget(dofHalf_, rtv++, halfWidth, halfHeight, DirectXCommon::kSceneColorFormat);
	CreateTarget(dofNear_, rtv++, halfWidth, halfHeight, DirectXCommon::kSceneColorFormat);
	CreateTarget(dofFar_, rtv++, halfWidth, halfHeight, DirectXCommon::kSceneColorFormat);
	CreateTarget(ssr_, rtv++, halfWidth, halfHeight, DirectXCommon::kSceneColorFormat);
	CreateTarget(taaHistory_[0], rtv++, width, height, DirectXCommon::kSceneColorFormat);
	CreateTarget(taaHistory_[1], rtv++, width, height, DirectXCommon::kSceneColorFormat);
	taaHistoryValid_ = false;
}

void PostProcess::BeginPass(ID3D12GraphicsCommandList* cmdList, Target& target, bool clear)
{
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition.pResource = target.resource.Get();
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
	cmdList->ResourceBarrier(1, &barrier);

	const D3D12_VIEWPORT viewport{ 0.0f, 0.0f, static_cast<float>(target.width), static_cast<float>(target.height), 0.0f, 1.0f };
	const D3D12_RECT scissor{ 0, 0, static_cast<LONG>(target.width), static_cast<LONG>(target.height) };
	cmdList->RSSetViewports(1, &viewport);
	cmdList->RSSetScissorRects(1, &scissor);
	cmdList->OMSetRenderTargets(1, &target.rtv, FALSE, nullptr);
	if (clear) {
		const float black[4] = {};
		cmdList->ClearRenderTargetView(target.rtv, black, 0, nullptr);
	}
}

void PostProcess::EndPass(ID3D12GraphicsCommandList* cmdList, Target& target)
{
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition.pResource = target.resource.Get();
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	cmdList->ResourceBarrier(1, &barrier);
}

void PostProcess::DrawFullscreen(ID3D12GraphicsCommandList* cmdList, ID3D12PipelineState* pso, const Constants& constants,
	D3D12_GPU_DESCRIPTOR_HANDLE source, D3D12_GPU_DESCRIPTOR_HANDLE bloom, D3D12_GPU_DESCRIPTOR_HANDLE depth, const D3D12_GPU_DESCRIPTOR_HANDLE* extra)
{
	const D3D12_GPU_VIRTUAL_ADDRESS address = dxCommon_->UploadConstants(constants);
	if (address == 0 || !pso) return;
	ID3D12DescriptorHeap* heaps[] = { dxCommon_->GetSrvDescriptorHeap() };
	cmdList->SetDescriptorHeaps(1, heaps);
	cmdList->SetGraphicsRootSignature(rootSignature_.Get());
	cmdList->SetPipelineState(pso);
	cmdList->SetGraphicsRootConstantBufferView(0, address);
	cmdList->SetGraphicsRootDescriptorTable(1, source);
	cmdList->SetGraphicsRootDescriptorTable(2, bloom);
	cmdList->SetGraphicsRootDescriptorTable(3, depth);
	cmdList->SetGraphicsRootDescriptorTable(4, occlusion_.ptr != 0 ? occlusion_ : source); // read only with flag 8
	for (uint32_t i = 0; i < 5; ++i) cmdList->SetGraphicsRootDescriptorTable(5 + i, extra && extra[i].ptr != 0 ? extra[i] : source);
	if (viewTextures_.ptr != 0) cmdList->SetGraphicsRootDescriptorTable(10, viewTextures_);
	if (exposureBuffer_) cmdList->SetGraphicsRootShaderResourceView(11, exposureBuffer_->GetGPUVirtualAddress());
	cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	cmdList->DrawInstanced(3, 1, 0, 0);
}

void PostProcess::SetCamera(float tanHalfFovX, float tanHalfFovY, float nearZ, float farZ, bool perspective)
{
	cameraInfo_[0] = tanHalfFovX;
	cameraInfo_[1] = tanHalfFovY;
	cameraInfo_[2] = nearZ;
	cameraInfo_[3] = farZ;
	cameraPerspective_ = perspective;
}

void PostProcess::SetCameraHeight(float worldY, float rightY, float upY, float forwardY)
{
	cameraHeight_[0] = worldY;
	cameraHeight_[1] = rightY;
	cameraHeight_[2] = upY;
	cameraHeight_[3] = forwardY;
}

void PostProcess::SetViewInfo(const Vector3& cameraPos, const Vector3& cameraForward, const Matrix4x4& invViewProj,
	const Vector3& sunDirection, const Vector2& sunScreenUv, float sunVisible)
{
	cameraPos_ = cameraPos;
	cameraForward_ = cameraForward;
	invViewProj_ = invViewProj;
	sunDirection_ = sunDirection;
	sunScreenUv_ = sunScreenUv;
	sunVisible_ = sunVisible;
}

ID3D12Resource* PostProcess::GetHistoryResource() const
{
	if (hasCapturedScreen_ && capturedTex_) return capturedTex_.Get();
	if (hasHistory_ && historyTex_) return historyTex_.Get();
	return nullptr;
}

void PostProcess::CopyToHistoryTexture(ID3D12GraphicsCommandList* cmdList, ID3D12Resource* src, Microsoft::WRL::ComPtr<ID3D12Resource>& dst)
{
	if (!cmdList || !src || !dxCommon_ || dxCommon_->IsDeviceLost() || !dxCommon_->GetDevice()) return;
	const D3D12_RESOURCE_DESC srcDesc = src->GetDesc();
	if (!dst || dst->GetDesc().Width != srcDesc.Width || dst->GetDesc().Height != srcDesc.Height) {
		if (dst) { dxCommon_->DeferRelease(dst); dst.Reset(); }
		D3D12_RESOURCE_DESC desc = srcDesc;
		desc.Flags = D3D12_RESOURCE_FLAG_NONE;
		D3D12_HEAP_PROPERTIES heap{};
		heap.Type = D3D12_HEAP_TYPE_DEFAULT;
		HRESULT hr = dxCommon_->GetDevice()->CreateCommittedResource(
			&heap, D3D12_HEAP_FLAG_NONE, &desc,
			D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&dst));
		if (dxCommon_->CheckDeviceLost(hr, "PostProcess::CopyToHistoryTexture") || !dst) return;
	}
	D3D12_RESOURCE_BARRIER pre[2] = {};
	pre[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	pre[0].Transition = { src, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE };
	pre[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	pre[1].Transition = { dst.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST };
	cmdList->ResourceBarrier(2, pre);

	cmdList->CopyResource(dst.Get(), src);

	D3D12_RESOURCE_BARRIER post[2] = {};
	post[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	post[0].Transition = { src, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE };
	post[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	post[1].Transition = { dst.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE };
	cmdList->ResourceBarrier(2, post);
}

void PostProcess::RunAutoExposure(ID3D12GraphicsCommandList* cmdList, ID3D12Resource* sourceResource, D3D12_GPU_DESCRIPTOR_HANDLE source, uint32_t width, uint32_t height,
	const PostProcessSettings& settings, float realDeltaTime)
{
	if (!cmdList || !dxCommon_ || !sourceResource || !autoExposureRootSignature_ || !autoExposureHistPso_ || !autoExposureAdaptPso_ ||
		!histogramBuffer_ || !exposureBuffer_) return;

	// Harvest the completed 4-byte readback from 2 frames ago (PreDraw already waited for this frameSlot -> zero stall)
	const uint32_t slot = dxCommon_->GetFrameSlot();
	if (exposureReadback_[slot] && exposureReadbackValid_[slot]) {
		const D3D12_RANGE readRange{ 0, sizeof(float) };
		const D3D12_RANGE writeRange{ 0, 0 };
		void* mapped = nullptr;
		if (SUCCEEDED(exposureReadback_[slot]->Map(0, &readRange, &mapped)) && mapped) {
			const float v = *static_cast<const float*>(mapped);
			exposureReadback_[slot]->Unmap(0, &writeRange);
			if (std::isfinite(v) && v > 0.0f) lastAdaptedExposure_ = v;
		}
	}

	const uint32_t sampleW = (std::max)(width / 2u, 1u);
	const uint32_t sampleH = (std::max)(height / 2u, 1u);
	struct AutoExposureConstants {
		uint32_t sampleWidth, sampleHeight, frameIndex, resetFlag;
		float minLogLum, maxLogLum, lowPercent, highPercent;
		float minEV, maxEV, exposureCompensation, centerWeight;
		float deltaTime, adaptSpeedUp, adaptSpeedDown, targetKey;
	} cb{};
	static_assert(sizeof(AutoExposureConstants) == 64);
	cb.sampleWidth = sampleW;
	cb.sampleHeight = sampleH;
	cb.frameIndex = static_cast<uint32_t>(dxCommon_->GetFrameIndex() & 0xFFFFFFFFull);
	cb.resetFlag = exposureResetPending_ ? 1u : 0u;
	cb.minLogLum = AutoExposureMath::kMinLogLum;
	cb.maxLogLum = AutoExposureMath::kMaxLogLum;
	cb.lowPercent = std::clamp(settings.lowPercent, 0.0f, 0.99f);
	cb.highPercent = std::clamp(settings.highPercent, cb.lowPercent + 0.01f, 1.0f);
	cb.minEV = (std::min)(settings.minEV, settings.maxEV);
	cb.maxEV = (std::max)(settings.minEV, settings.maxEV);
	cb.exposureCompensation = settings.exposureCompensation;
	cb.centerWeight = (std::max)(settings.centerWeight, 1.0f);
	cb.deltaTime = (std::max)(realDeltaTime, 0.0f);
	cb.adaptSpeedUp = (std::max)(settings.adaptSpeedUp, 0.0f);
	cb.adaptSpeedDown = (std::max)(settings.adaptSpeedDown, 0.0f);
	cb.targetKey = AutoExposureMath::kTargetKeyLuminance;
	exposureResetPending_ = false;

	D3D12_RESOURCE_BARRIER preBarriers[2] = {};
	preBarriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	preBarriers[0].Transition = { sourceResource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE };
	preBarriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	preBarriers[1].Transition = { exposureBuffer_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
		exposureBufferState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS };
	cmdList->ResourceBarrier(2, preBarriers);
	exposureBufferState_ = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

	ID3D12DescriptorHeap* heaps[] = { dxCommon_->GetSrvDescriptorHeap() };
	cmdList->SetDescriptorHeaps(1, heaps);
	cmdList->SetComputeRootSignature(autoExposureRootSignature_.Get());
	cmdList->SetComputeRoot32BitConstants(0, 16, &cb, 0);
	cmdList->SetComputeRootDescriptorTable(1, source);
	cmdList->SetComputeRootUnorderedAccessView(2, histogramBuffer_->GetGPUVirtualAddress());
	cmdList->SetComputeRootUnorderedAccessView(3, exposureBuffer_->GetGPUVirtualAddress());

	// 1. Histogram build
	cmdList->SetPipelineState(autoExposureHistPso_.Get());
	cmdList->Dispatch((sampleW + 15u) / 16u, (sampleH + 15u) / 16u, 1u);

	D3D12_RESOURCE_BARRIER midBarriers[2] = {};
	midBarriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
	midBarriers[0].UAV.pResource = histogramBuffer_.Get();
	midBarriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	midBarriers[1].Transition = { sourceResource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
		D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE };
	cmdList->ResourceBarrier(2, midBarriers);

	// 2. Percentile average + EV adaptation (also clears histogram for next frame)
	cmdList->SetPipelineState(autoExposureAdaptPso_.Get());
	cmdList->Dispatch(1u, 1u, 1u);

	if (exposureReadback_[slot]) {
		D3D12_RESOURCE_BARRIER toCopy{};
		toCopy.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		toCopy.Transition = { exposureBuffer_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE };
		cmdList->ResourceBarrier(1, &toCopy);
		cmdList->CopyBufferRegion(exposureReadback_[slot].Get(), 0, exposureBuffer_.Get(), 0, sizeof(float));
		exposureReadbackValid_[slot] = true;
		D3D12_RESOURCE_BARRIER toSrv{};
		toSrv.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		toSrv.Transition = { exposureBuffer_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
			D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE };
		cmdList->ResourceBarrier(1, &toSrv);
	} else {
		D3D12_RESOURCE_BARRIER toSrv{};
		toSrv.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		toSrv.Transition = { exposureBuffer_.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE };
		cmdList->ResourceBarrier(1, &toSrv);
	}
	exposureBufferState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
}

void PostProcess::Prepare(ID3D12GraphicsCommandList* cmdList, RenderTexture& scene, const PostProcessSettings& settings, float gameTime, float realDeltaTime)
{
	Resize(scene.GetWidth(), scene.GetHeight());
	scene.BeginDepthRead(cmdList);

	const D3D12_GPU_DESCRIPTOR_HANDLE depth = scene.GetDepthSrvGPUHandle();
	D3D12_GPU_DESCRIPTOR_HANDLE source = scene.GetSrvGPUHandle();

	Constants constants{};
	constants.exposure = settings.exposure;
	constants.contrast = settings.contrast;
	constants.saturation = settings.saturation;
	constants.vignette = settings.vignette;
	constants.tint = settings.tint;
	constants.letterbox = settings.letterbox;
	constants.bloomIntensity = settings.bloomIntensity;
	constants.bloomThreshold = settings.bloomThreshold;
	constants.flags = (settings.enabled ? 1u : 0u) | (settings.toneMapping ? 2u : 0u) | (settings.bloom ? 4u : 0u);
	if (settings.enabled && settings.autoExposure) {
		RunAutoExposure(cmdList, scene.GetColorResource(), source, scene.GetWidth(), scene.GetHeight(), settings, realDeltaTime);
		constants.flags |= 256u;
	} else {
		lastAdaptedExposure_ = settings.exposure;
	}
	constants.time = gameTime;
	constants.texelSize[0] = 1.0f / static_cast<float>(scene.GetWidth());
	constants.texelSize[1] = 1.0f / static_cast<float>(scene.GetHeight());
	constants.cameraPos = { cameraPos_.x, cameraPos_.y, cameraPos_.z, cameraPerspective_ ? 0.0f : 1.0f };
	constants.cameraForward = { cameraForward_.x, cameraForward_.y, cameraForward_.z, cameraInfo_[2] };
	constants.sunDirection = { sunDirection_.x, sunDirection_.y, sunDirection_.z, cameraInfo_[3] };
	constants.sunScreen = { sunScreenUv_.x, sunScreenUv_.y, sunVisible_, 0.0f };
	constants.invViewProj = invViewProj_;

	occlusion_ = {};
	if (debugViewMode_ != SceneGbuffer::ViewMode::Lit) {
		// Debug view modes bypass SSAO, screen effects, bloom, fog, tone mapping and FXAA
		composite_ = constants;
		composite_.flags = (static_cast<uint32_t>(debugViewMode_) & 7u) << 5;
		std::memcpy(composite_.params + 12, cameraInfo_, sizeof(cameraInfo_));
		compositeBloom_ = source;
		compositeDepth_ = depth;
		compositeSource_ = source;
		useFxaa_ = false;
		compositeCopy_ = false;
		return;
	}
	if (settings.enabled && settings.ssao && settings.ssaoIntensity > 0.0f && cameraPerspective_) {
		Constants pass = constants;
		std::memcpy(pass.params, cameraInfo_, sizeof(cameraInfo_));
		pass.params[4] = settings.ssaoRadius;
		pass.params[5] = settings.ssaoIntensity;
		BeginPass(cmdList, ssao_[0], false);
		DrawFullscreen(cmdList, ssaoPass_.Get(), pass, source, source, depth);
		EndPass(cmdList, ssao_[0]);
		pass.texelSize[0] = 1.0f / static_cast<float>(ssao_[0].width);
		pass.texelSize[1] = 1.0f / static_cast<float>(ssao_[0].height);
		BeginPass(cmdList, ssao_[1], false);
		DrawFullscreen(cmdList, ssaoBlur_.Get(), pass, ssao_[0].srv, ssao_[0].srv, depth);
		EndPass(cmdList, ssao_[1]);
		occlusion_ = ssao_[1].srv;
		constants.flags |= 8u;
		if (settings.aoOnlyAmbient) constants.flags |= 1024u;
	}

	// Screen-Space Subsurface Scattering (Ticket 22): 2-pass separable 11-tap blur on kMaterialFlagSkinSss pixels.
	// Runs when at least one visible scene material opts into Subsurface; skipped (0 ms) otherwise.
	if (sssActive_ && sssStrength_ > 0.001f && cameraPerspective_ && sssPass_) {
		Constants sssPass = constants;
		std::memcpy(sssPass.params, cameraInfo_, sizeof(cameraInfo_));
		const float clampedStrength = std::clamp(sssStrength_, 0.0f, 1.0f);
		const float worldRadius = 0.20f * clampedStrength;
		sssPass.params[4] = 1.0f; // horizontal
		sssPass.params[5] = 0.0f;
		sssPass.params[6] = worldRadius;
		sssPass.params[7] = clampedStrength;
		sssPass.params[8] = std::clamp(sssColor_.x, 0.0f, 1.0f);
		sssPass.params[9] = std::clamp(sssColor_.y, 0.0f, 1.0f);
		sssPass.params[10] = std::clamp(sssColor_.z, 0.0f, 1.0f);
		sssPass.params[11] = 0.0f;

		Target& sssTemp = FreeEffectTarget(source, source);
		BeginPass(cmdList, sssTemp, false);
		DrawFullscreen(cmdList, sssPass_.Get(), sssPass, source, source, depth);
		EndPass(cmdList, sssTemp);

		sssPass.params[4] = 0.0f; // vertical
		sssPass.params[5] = 1.0f;
		Target& sssOut = FreeEffectTarget(sssTemp.srv, source);
		BeginPass(cmdList, sssOut, false);
		DrawFullscreen(cmdList, sssPass_.Get(), sssPass, sssTemp.srv, sssTemp.srv, depth);
		EndPass(cmdList, sssOut);
		source = sssOut.srv;
	}

	// Screen effects run even with the look settings off: they are gameplay, not a look
	source = RunEffects(cmdList, constants, source, depth, false);

	// Screen-Space Reflections (Ticket 18): half-res view-space linear+binary raymarch + full-res composite
	if (settings.enabled && settings.ssr && settings.ssrIntensity > 0.0f && cameraPerspective_
		&& ssrPass_ && ssrComposite_ && ssr_.resource) {
		Constants ssrPass = constants;
		std::memcpy(ssrPass.params, cameraInfo_, sizeof(cameraInfo_));
		ssrPass.params[4] = (std::max)(settings.ssrMaxDistance, 0.5f);
		ssrPass.params[5] = (std::max)(settings.ssrThickness, 0.02f);
		ssrPass.params[6] = std::clamp(settings.ssrRoughnessCutoff, 0.01f, 1.0f);
		ssrPass.params[7] = (std::max)(settings.ssrIntensity, 0.0f);
		ssrPass.texelSize[0] = 1.0f / static_cast<float>(ssr_.width);
		ssrPass.texelSize[1] = 1.0f / static_cast<float>(ssr_.height);

		BeginPass(cmdList, ssr_, false);
		DrawFullscreen(cmdList, ssrPass_.Get(), ssrPass, source, source, depth);
		EndPass(cmdList, ssr_);

		ssrPass.texelSize[0] = constants.texelSize[0];
		ssrPass.texelSize[1] = constants.texelSize[1];
		D3D12_GPU_DESCRIPTOR_HANDLE ssrExtra[kScreenEffectTextures + 1] = {};
		ssrExtra[0] = ssr_.srv;
		Target& ssrOut = FreeEffectTarget(source, source);
		BeginPass(cmdList, ssrOut, false);
		DrawFullscreen(cmdList, ssrComposite_.Get(), ssrPass, source, source, depth, ssrExtra);
		EndPass(cmdList, ssrOut);
		source = ssrOut.srv;
	}

	// Depth of Field (Ticket 17): half-res separated near/far bokeh gather + full-res composite before diffusion/bloom
	if (settings.enabled && settings.dof && cameraPerspective_
		&& (settings.nearBlur > 0.05f || settings.farBlur > 0.05f)
		&& dofDown_ && dofGather_ && dofComposite_ && dofHalf_.resource && dofNear_.resource && dofFar_.resource) {
		Constants dofPass = constants;
		std::memcpy(dofPass.params, cameraInfo_, sizeof(cameraInfo_));
		dofPass.params[4] = (std::max)(settings.focusDistance, 0.05f);
		dofPass.params[5] = (std::max)(settings.focusRange, 0.0f);
		dofPass.params[6] = (std::max)(settings.nearBlur, 0.0f);
		dofPass.params[7] = (std::max)(settings.farBlur, 0.0f);
		dofPass.params[8] = 0.0f; // near field
		dofPass.params[9] = static_cast<float>(scene.GetHeight()) / 1080.0f;

		// 1. Half-res color + signed CoC
		BeginPass(cmdList, dofHalf_, false);
		DrawFullscreen(cmdList, dofDown_.Get(), dofPass, source, source, depth);
		EndPass(cmdList, dofHalf_);

		// 2a. Half-res near bokeh gather (bleeds over in-focus background)
		dofPass.texelSize[0] = 1.0f / static_cast<float>(dofHalf_.width);
		dofPass.texelSize[1] = 1.0f / static_cast<float>(dofHalf_.height);
		BeginPass(cmdList, dofNear_, false);
		DrawFullscreen(cmdList, dofGather_.Get(), dofPass, dofHalf_.srv, dofHalf_.srv, depth);
		EndPass(cmdList, dofNear_);

		// 2b. Half-res far bokeh gather (never bleeds onto in-focus/near)
		dofPass.params[8] = 1.0f; // far field
		BeginPass(cmdList, dofFar_, false);
		DrawFullscreen(cmdList, dofGather_.Get(), dofPass, dofHalf_.srv, dofHalf_.srv, depth);
		EndPass(cmdList, dofFar_);

		// 3. Full-res composite into a free effect target
		dofPass.texelSize[0] = constants.texelSize[0];
		dofPass.texelSize[1] = constants.texelSize[1];
		D3D12_GPU_DESCRIPTOR_HANDLE dofExtra[kScreenEffectTextures + 1] = {};
		dofExtra[0] = dofNear_.srv;
		dofExtra[1] = dofFar_.srv;
		Target& dofOut = FreeEffectTarget(source, source);
		BeginPass(cmdList, dofOut, false);
		DrawFullscreen(cmdList, dofComposite_.Get(), dofPass, source, source, depth, dofExtra);
		EndPass(cmdList, dofOut);
		source = dofOut.srv;
	}

	// Temporal Anti-Aliasing (Ticket 25): HDR resolve with Catmull-Rom history + YCoCg variance clipping
	const AntiAliasingMode aaMode = settings.EffectiveAntiAliasing();
	const bool taaActive = settings.enabled && (aaMode == AntiAliasingMode::TAA) && cameraPerspective_
		&& taaPass_ && taaHistory_[0].resource && taaHistory_[1].resource;
	if (taaActive) {
		const uint32_t readIdx = taaHistoryIdx_;
		const uint32_t writeIdx = 1u - readIdx;
		Constants taaPass = constants;
		if (hasTemporalMatrices_) {
			taaPass.invViewProj = invUnjitteredVP_;
			std::memcpy(taaPass.params, &prevUnjitteredVP_, sizeof(Matrix4x4));
		} else {
			Matrix4x4 id{};
			id.m[0][0] = id.m[1][1] = id.m[2][2] = id.m[3][3] = 1.0f;
			std::memcpy(taaPass.params, &id, sizeof(Matrix4x4));
		}
		taaPass.params[16] = taaHistoryValid_ ? 1.0f : 0.0f;

		D3D12_GPU_DESCRIPTOR_HANDLE taaExtra[kScreenEffectTextures + 1] = {};
		taaExtra[0] = taaHistory_[readIdx].srv;
		BeginPass(cmdList, taaHistory_[writeIdx], false);
		DrawFullscreen(cmdList, taaPass_.Get(), taaPass, source, source, depth, taaExtra);
		EndPass(cmdList, taaHistory_[writeIdx]);
		source = taaHistory_[writeIdx].srv;
		taaHistoryIdx_ = writeIdx;
		taaHistoryValid_ = true;
	} else {
		taaHistoryValid_ = false;
	}

	// Camera & per-object Motion Blur (Ticket 25): runs in HDR along RG16F motion vectors before bloom
	if (settings.enabled && settings.motionBlur && settings.motionBlurStrength > 0.001f && settings.motionBlurMaxPx > 0.5f && motionBlurPass_) {
		Constants mbPass = constants;
		if (hasTemporalMatrices_) {
			mbPass.invViewProj = invUnjitteredVP_;
			std::memcpy(mbPass.params, &prevUnjitteredVP_, sizeof(Matrix4x4));
		} else {
			Matrix4x4 id{};
			id.m[0][0] = id.m[1][1] = id.m[2][2] = id.m[3][3] = 1.0f;
			std::memcpy(mbPass.params, &id, sizeof(Matrix4x4));
		}
		mbPass.params[19] = (std::max)(settings.motionBlurStrength, 0.0f);
		mbPass.params[20] = std::clamp(settings.motionBlurMaxPx, 1.0f, 128.0f);
		Target& mbOut = FreeEffectTarget(source, source);
		BeginPass(cmdList, mbOut, false);
		DrawFullscreen(cmdList, motionBlurPass_.Get(), mbPass, source, source, depth);
		EndPass(cmdList, mbOut);
		source = mbOut.srv;
	}

	// Soft anime diffusion (Ticket 15): built from pre-bloom HDR scene, reusing bloom_[1..levels-1] before bloom runs
	const bool diffusion = settings.enabled && settings.diffusion && settings.diffusionIntensity > 0.0f && diffusion_.resource;
	const int diffusionLevels = std::clamp(settings.diffusionRadius, 2, kBloomLevels);
	if (diffusion) {
		D3D12_GPU_DESCRIPTOR_HANDLE input = source;
		float inputTexel[2] = { constants.texelSize[0], constants.texelSize[1] };
		for (int i = 0; i < diffusionLevels; ++i) {
			Target& dst = (i == 0) ? diffusion_ : bloom_[i];
			Constants pass = constants;
			pass.bloomThreshold = settings.diffusionThreshold;
			pass.texelSize[0] = inputTexel[0];
			pass.texelSize[1] = inputTexel[1];
			pass.params[0] = (i == 0) ? 1.0f : 0.0f;
			BeginPass(cmdList, dst, false);
			DrawFullscreen(cmdList, bloomDown_.Get(), pass, input, input, depth);
			EndPass(cmdList, dst);
			input = dst.srv;
			inputTexel[0] = 1.0f / static_cast<float>(dst.width);
			inputTexel[1] = 1.0f / static_cast<float>(dst.height);
		}
		for (int i = diffusionLevels - 1; i > 0; --i) {
			Target& dst = (i == 1) ? diffusion_ : bloom_[i - 1];
			Constants pass = constants;
			pass.texelSize[0] = 1.0f / static_cast<float>(bloom_[i].width);
			pass.texelSize[1] = 1.0f / static_cast<float>(bloom_[i].height);
			BeginPass(cmdList, dst, false);
			DrawFullscreen(cmdList, bloomUp_.Get(), pass, bloom_[i].srv, bloom_[i].srv, depth);
			EndPass(cmdList, dst);
		}
	}

	const bool bloom = settings.enabled && settings.bloom && settings.bloomIntensity > 0.0f;
	if (bloom) {
		D3D12_GPU_DESCRIPTOR_HANDLE input = source;
		float inputTexel[2] = { constants.texelSize[0], constants.texelSize[1] };
		for (int i = 0; i < kBloomLevels; ++i) {
			Constants pass = constants;
			pass.texelSize[0] = inputTexel[0];
			pass.texelSize[1] = inputTexel[1];
			pass.params[0] = (i == 0) ? 1.0f : 0.0f;
			BeginPass(cmdList, bloom_[i], false);
			DrawFullscreen(cmdList, bloomDown_.Get(), pass, input, input, depth);
			EndPass(cmdList, bloom_[i]);
			input = bloom_[i].srv;
			inputTexel[0] = 1.0f / static_cast<float>(bloom_[i].width);
			inputTexel[1] = 1.0f / static_cast<float>(bloom_[i].height);
		}
		for (int i = kBloomLevels - 1; i > 0; --i) {
			Constants pass = constants;
			pass.texelSize[0] = 1.0f / static_cast<float>(bloom_[i].width);
			pass.texelSize[1] = 1.0f / static_cast<float>(bloom_[i].height);
			BeginPass(cmdList, bloom_[i - 1], false);
			DrawFullscreen(cmdList, bloomUp_.Get(), pass, bloom_[i].srv, bloom_[i].srv, depth);
			EndPass(cmdList, bloom_[i - 1]);
		}
	}

	composite_ = constants;
	if (!bloom) composite_.flags &= ~4u;
	const bool aerialActive = aerialEnabled_ && cameraPerspective_ && aerialLutSrv_.ptr != 0;
	const bool volumetricActive = settings.enabled && volumetricEnabled_ && cameraPerspective_ && volumetricSrv_.ptr != 0;
	if (aerialActive) {
		composite_.flags |= 2048u;
		std::memcpy(composite_.params + 12, cameraInfo_, sizeof(cameraInfo_));
		composite_.params[18] = (std::max)(aerialMaxDistance_, 1.0f);
	} else if (!volumetricActive && settings.enabled && settings.fogEnabled && settings.fogDensity > 0.0f && cameraPerspective_) {
		composite_.flags |= 16u;
		const float fog[kScreenEffectParams] = {
			settings.fogColor.x, settings.fogColor.y, settings.fogColor.z, settings.fogDensity,
			settings.fogHeight, settings.fogHeightFalloff, cameraHeight_[0], 0.0f,
			cameraHeight_[1] * cameraInfo_[0], cameraHeight_[2] * cameraInfo_[1], cameraHeight_[3], 0.0f,
			cameraInfo_[0], cameraInfo_[1], cameraInfo_[2], cameraInfo_[3] };
		std::memcpy(composite_.params, fog, sizeof(fog));
	}
	if (volumetricActive) {
		composite_.flags |= 4096u;
		std::memcpy(composite_.params + 12, cameraInfo_, sizeof(cameraInfo_));
		composite_.params[19] = (std::max)(volumetricMaxDistance_, 1.0f);
		composite_.params[20] = (std::max)(volumetricNear_, 0.1f);
	}
	if (diffusion) {
		composite_.flags |= 512u;
		composite_.params[16] = settings.diffusionIntensity;
		composite_.params[17] = 1.0f / static_cast<float>(diffusionLevels);
	}
	compositeBloom_ = bloom ? bloom_[0].srv : source;
	compositeDiffusion_ = diffusion ? diffusion_.srv : source;
	compositeDepth_ = depth;
	compositeSource_ = source;

	D3D12_GPU_DESCRIPTOR_HANDLE compositeExtra[kScreenEffectTextures + 1] = {};
	compositeExtra[0] = compositeDiffusion_;
	compositeExtra[1] = aerialActive ? aerialLutSrv_ : neutral3dSrv_;
	compositeExtra[2] = volumetricActive ? volumetricSrv_ : neutral3dSrv_;

	useFxaa_ = settings.enabled && (aaMode == AntiAliasingMode::FXAA);
	compositeCopy_ = std::any_of(std::begin(effects_), std::end(effects_), [](const ScreenEffect& e) { return e.pso && e.options.afterToneMapping; });
	Target* finishedTarget = nullptr;
	if (compositeCopy_) {
		// Effects after tone mapping: the finished picture into an effect target, the effects over it; Composite then only copies it
		Target& target = FreeEffectTarget(compositeSource_, compositeSource_);
		BeginPass(cmdList, target, false);
		DrawFullscreen(cmdList, compositeToEffect_.Get(), composite_, compositeSource_, compositeBloom_, compositeDepth_, compositeExtra);
		EndPass(cmdList, target);
		finishedTarget = &target;
		compositeSource_ = RunEffects(cmdList, constants, target.srv, depth, true, &finishedTarget);
	} else if (useFxaa_) {
		BeginPass(cmdList, fxaaSource_, false);
		DrawFullscreen(cmdList, compositeTemp_.Get(), composite_, compositeSource_, compositeBloom_, compositeDepth_, compositeExtra);
		EndPass(cmdList, fxaaSource_);
		compositeSource_ = fxaaSource_.srv;
	}

	// Capture finished pre-UI frame for Previous Frame (slot 5) / CaptureScreen() only when needed
	if (recordHistory_ || captureRequested_) {
		Target* historySrc = finishedTarget;
		if (!historySrc) {
			Target& target = FreeEffectTarget(compositeSource_, compositeSource_);
			BeginPass(cmdList, target, false);
			DrawFullscreen(cmdList, compositeToEffect_.Get(), composite_, compositeSource_, compositeBloom_, compositeDepth_, compositeExtra);
			EndPass(cmdList, target);
			historySrc = &target;
		}
		if (historySrc && historySrc->resource) {
			if (recordHistory_) {
				CopyToHistoryTexture(cmdList, historySrc->resource.Get(), historyTex_);
				hasHistory_ = (historyTex_ != nullptr);
			}
			if (captureRequested_) {
				CopyToHistoryTexture(cmdList, historySrc->resource.Get(), capturedTex_);
				hasCapturedScreen_ = (capturedTex_ != nullptr);
				captureRequested_ = false;
			}
		}
	}
}

void PostProcess::Composite(ID3D12GraphicsCommandList* cmdList)
{
	D3D12_GPU_DESCRIPTOR_HANDLE compositeExtra[kScreenEffectTextures + 1] = {};
	compositeExtra[0] = compositeDiffusion_;
	compositeExtra[1] = ((composite_.flags & 2048u) != 0 && aerialLutSrv_.ptr != 0) ? aerialLutSrv_ : neutral3dSrv_;
	compositeExtra[2] = ((composite_.flags & 4096u) != 0 && volumetricSrv_.ptr != 0) ? volumetricSrv_ : neutral3dSrv_;
	if (compositeCopy_ && !useFxaa_) {
		Constants copy{}; // flags 0 = pass-through: the picture is finished already
		compositeExtra[1] = neutral3dSrv_;
		compositeExtra[2] = neutral3dSrv_;
		DrawFullscreen(cmdList, compositeFinal_.Get(), copy, compositeSource_, compositeSource_, compositeDepth_, compositeExtra);
		return;
	}
	DrawFullscreen(cmdList, useFxaa_ ? fxaaFinal_.Get() : compositeFinal_.Get(), composite_, compositeSource_, compositeBloom_, compositeDepth_, compositeExtra);
}

PostProcess::Target& PostProcess::FreeEffectTarget(D3D12_GPU_DESCRIPTOR_HANDLE a, D3D12_GPU_DESCRIPTOR_HANDLE b)
{
	for (Target& target : effectTargets_) {
		if (target.srv.ptr != a.ptr && target.srv.ptr != b.ptr) return target;
	}
	return effectTargets_[0]; // unreachable: three targets, two to avoid
}

D3D12_GPU_DESCRIPTOR_HANDLE PostProcess::RunEffects(ID3D12GraphicsCommandList* cmdList, const Constants& constants, D3D12_GPU_DESCRIPTOR_HANDLE source,
	D3D12_GPU_DESCRIPTOR_HANDLE depth, bool afterToneMapping, Target** outTarget)
{
	for (const ScreenEffect& effect : effects_) {
		if (!effect.pso || effect.options.afterToneMapping != afterToneMapping) continue;
		Constants c = constants;
		std::memcpy(c.params, effect.params, sizeof(effect.params));
		c.effectIntensity = effect.intensity;
		c.effectWipe = effect.wipe;
		const int passes = std::clamp(effect.options.passes, 1, kMaxEffectRepeats);
		c.effectPassCount = static_cast<uint32_t>(passes);
		const D3D12_GPU_DESCRIPTOR_HANDLE input = source; // the last pass mixes the result over it (intensity, wipe)
		D3D12_GPU_DESCRIPTOR_HANDLE extra[kScreenEffectTextures + 1] = {};
		std::copy(std::begin(effect.options.textures), std::end(effect.options.textures), extra);
		extra[kScreenEffectTextures] = input;
		for (int pass = 0; pass < passes; ++pass) {
			Target& target = FreeEffectTarget(source, input);
			c.effectPass = static_cast<uint32_t>(pass);
			BeginPass(cmdList, target, false);
			DrawFullscreen(cmdList, effect.pso, c, source, source, depth, extra);
			EndPass(cmdList, target);
			source = target.srv;
			if (outTarget) *outTarget = &target;
		}
	}
	return source;
}

void PostProcess::Resolve(ID3D12GraphicsCommandList* cmdList, RenderTexture& scene, SceneGbuffer::ViewMode debugMode)
{
	Constants constants{}; // flags 0 = pass-through
	occlusion_ = {};
	const D3D12_GPU_DESCRIPTOR_HANDLE source = scene.GetSrvGPUHandle();
	D3D12_GPU_DESCRIPTOR_HANDLE depth = source;
	if (debugMode != SceneGbuffer::ViewMode::Lit) {
		scene.BeginDepthRead(cmdList);
		depth = scene.GetDepthSrvGPUHandle();
		constants.flags = (static_cast<uint32_t>(debugMode) & 7u) << 5;
		std::memcpy(constants.params + 12, cameraInfo_, sizeof(cameraInfo_));
	}
	D3D12_GPU_DESCRIPTOR_HANDLE resolveExtra[kScreenEffectTextures + 1] = {};
	resolveExtra[1] = neutral3dSrv_;
	resolveExtra[2] = neutral3dSrv_;
	DrawFullscreen(cmdList, compositeFinal_.Get(), constants, source, source, depth, resolveExtra);
}

bool PostProcess::SetScreenEffect(int slot, const std::wstring& shaderFile, const float params[kScreenEffectParams], std::string* error)
{
	if (slot < 0 || slot >= kMaxScreenEffects) {
		if (error) *error = "Screen effect slot out of range";
		return false;
	}
	return SetEffectPass(kFirstSlotPass + slot, shaderFile, params, error);
}

bool PostProcess::SetEffectPass(int slot, const std::wstring& shaderFile, const float params[kScreenEffectParams], std::string* error)
{
	if (slot < 0 || slot >= kEffectPasses) {
		if (error) *error = "Screen effect pass out of range";
		return false;
	}
	auto it = effectPsos_.find(shaderFile);
	if (it == effectPsos_.end()) {
		Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
		std::string compileError;
		auto blob = dxc_->TryCompileShader(shaderFile, L"ps_6_0", &compileError);
		if (blob) pso = CreatePso(blob.Get(), DirectXCommon::kSceneColorFormat, false, false);
		if (!pso && error) *error = blob ? "Could not create the pipeline" : compileError;
		// A broken file is remembered too: a script calling this every frame must not recompile every frame
		it = effectPsos_.emplace(shaderFile, pso).first;
		if (!pso) {
			effects_[slot] = {};
			return false;
		}
	}
	if (!it->second) {
		effects_[slot] = {};
		return false;
	}
	effects_[slot].pso = it->second.Get();
	if (params) std::memcpy(effects_[slot].params, params, sizeof(effects_[slot].params));
	effects_[slot].options = {}; // shader files: one pass on the HDR scene
	return true;
}

bool PostProcess::SetScreenEffectSource(int slot, uint64_t key, const std::string& source, const float params[kScreenEffectParams], std::string* error)
{
	if (slot < 0 || slot >= kMaxScreenEffects) {
		if (error) *error = "Screen effect slot out of range";
		return false;
	}
	return SetEffectPassSource(kFirstSlotPass + slot, key, source, params, error);
}

bool PostProcess::SetEffectPassSource(int slot, uint64_t key, const std::string& source, const float params[kScreenEffectParams], std::string* error)
{
	if (slot < 0 || slot >= kEffectPasses) {
		if (error) *error = "Screen effect pass out of range";
		return false;
	}
	const std::wstring name = L"graph:" + std::to_wstring(key);
	auto it = effectPsos_.find(name);
	if (it == effectPsos_.end()) {
		Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
		std::string compileError;
		auto blob = dxc_->TryCompileShaderSource(source, L"ScreenGraph.PS.hlsl", L"ps_6_0", &compileError);
		if (blob) pso = CreatePso(blob.Get(), DirectXCommon::kSceneColorFormat, false, false);
		if (!pso && error) *error = blob ? "Could not create the pipeline" : compileError;
		it = effectPsos_.emplace(name, pso).first;
	}
	if (!it->second) {
		effects_[slot] = {};
		return false;
	}
	effects_[slot].pso = it->second.Get();
	if (params) std::memcpy(effects_[slot].params, params, sizeof(effects_[slot].params));
	ReleaseUnusedGraphPsos(name);
	return true;
}

void PostProcess::ReleaseUnusedGraphPsos(const std::wstring& keep)
{
	// Older versions of edited graphs: released once no pass draws with them (frames in flight may still)
	for (auto old = effectPsos_.begin(); old != effectPsos_.end();) {
		const bool graph = old->first.starts_with(L"graph:");
		const bool used = std::any_of(std::begin(effects_), std::end(effects_), [&](const ScreenEffect& e) { return e.pso == old->second.Get(); });
		if (graph && !used && old->first != keep) {
			if (old->second) dxCommon_->DeferRelease(old->second);
			old = effectPsos_.erase(old);
		} else {
			++old;
		}
	}
}

void PostProcess::SetEffectPassBlend(int pass, float intensity, float wipe)
{
	if (pass < 0 || pass >= kEffectPasses) return;
	effects_[pass].intensity = intensity;
	effects_[pass].wipe = wipe;
}

void PostProcess::SetEffectPassParameter(int pass, int index, const float value[4])
{
	if (pass < 0 || pass >= kEffectPasses || index < 0 || index >= kScreenEffectParams / 4 || !value) return;
	std::copy(value, value + 4, effects_[pass].params + index * 4);
}

void PostProcess::SetEffectPassOptions(int pass, const ScreenEffectOptions& options)
{
	if (pass >= 0 && pass < kEffectPasses) effects_[pass].options = options;
}

void PostProcess::ClearEffectPass(int pass)
{
	if (pass >= 0 && pass < kEffectPasses) effects_[pass] = {};
}

bool PostProcess::HasEffectPass(int pass) const
{
	return pass >= 0 && pass < kEffectPasses && effects_[pass].pso != nullptr;
}

void PostProcess::ClearScreenEffect(int slot)
{
	if (slot >= 0 && slot < kMaxScreenEffects) effects_[kFirstSlotPass + slot] = {};
}

void PostProcess::ClearScreenEffects()
{
	for (int slot = 0; slot < kMaxScreenEffects; ++slot) effects_[kFirstSlotPass + slot] = {};
	std::erase_if(effectPsos_, [](const auto& entry) { return entry.second == nullptr; }); // retry broken files in the next session
}

bool PostProcess::HasScreenEffect(int slot) const
{
	return slot >= 0 && slot < kMaxScreenEffects && effects_[kFirstSlotPass + slot].pso != nullptr;
}

std::string PostProcess::ScreenGraphShaderSource(const std::string& code)
{
	const auto [preamble, body] = SplitGraphPreamble(code); // functions of shader files go before main
	return "#include \"Post.hlsli\"\n"
		"#include \"GraphCommon.hlsli\"\n"
		"#include \"ScreenGraph.hlsli\"\n"
		"Texture2D<float4> gTexture0 : register(t4);\nTexture2D<float4> gTexture1 : register(t5);\n"
		"Texture2D<float4> gTexture2 : register(t6);\nTexture2D<float4> gTexture3 : register(t7);\n"
		"#define gSampler gLinearSampler\n" // Texture Sample: clamp = gSampler, repeat = gWrapSampler
		+ preamble +
		"float4 main(PostVSOutput input) : SV_TARGET\n{\n"
		"const float2 uv = input.uv;\n"
		"const float2 screenUV = input.uv;\n"
		"const float2 screenPosition = input.position.xy;\n"
		"const float4 sceneColor = gScene.SampleLevel(gLinearSampler, uv, 0);\n"
		"float3 screenColor = sceneColor.rgb;\n"
		"float screenIntensity = 1.0;\n"
		+ body +
		"\nif (gEffectPass + 1 < gEffectPassCount) return float4(screenColor, sceneColor.a);\n" // earlier passes feed the next one
		"const float3 before = gEffectInput.SampleLevel(gPointSampler, uv, 0).rgb;\n" // the last one mixes over the effect's input
		"return float4(lerp(before, screenColor, saturate(screenIntensity) * EffectAmount(uv)), sceneColor.a);\n}\n";
}
