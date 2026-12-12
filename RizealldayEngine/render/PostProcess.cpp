#include "base/DirectXCommon.h"
#include "render/GraphPreamble.h"
#include "base/DXCManager.h"
#include "render/PostProcess.h"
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
	if (historyTex_) dxCommon_->DeferRelease(historyTex_);
	if (capturedTex_) dxCommon_->DeferRelease(capturedTex_);
	if (ssaoPass_) dxCommon_->DeferRelease(ssaoPass_);
	if (ssaoBlur_) dxCommon_->DeferRelease(ssaoBlur_);
	for (auto& [file, pso] : effectPsos_) {
		if (pso) dxCommon_->DeferRelease(pso);
	}
	if (compositeFinal_) dxCommon_->DeferRelease(compositeFinal_);
	if (compositeTemp_) dxCommon_->DeferRelease(compositeTemp_);
	if (compositeToEffect_) dxCommon_->DeferRelease(compositeToEffect_);
	if (fxaaFinal_) dxCommon_->DeferRelease(fxaaFinal_);
	if (bloomDown_) dxCommon_->DeferRelease(bloomDown_);
	if (bloomUp_) dxCommon_->DeferRelease(bloomUp_);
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

	auto freshCompositeFinal = CreatePso(composite.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, true, false, vs.Get());
	auto freshCompositeTemp = CreatePso(composite.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, false, false, vs.Get());
	auto freshCompositeToEffect = CreatePso(composite.Get(), DirectXCommon::kSceneColorFormat, false, false, vs.Get());
	auto freshFxaaFinal = CreatePso(fxaa.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, true, false, vs.Get());
	auto freshBloomDown = CreatePso(down.Get(), DirectXCommon::kSceneColorFormat, false, false, vs.Get());
	auto freshBloomUp = CreatePso(up.Get(), DirectXCommon::kSceneColorFormat, false, true, vs.Get());
	auto freshSsao = CreatePso(ssao.Get(), DXGI_FORMAT_R8_UNORM, false, false, vs.Get());
	auto freshSsaoBlur = CreatePso(ssaoBlur.Get(), DXGI_FORMAT_R8_UNORM, false, false, vs.Get());
	if (!freshCompositeFinal || !freshCompositeTemp || !freshCompositeToEffect || !freshFxaaFinal ||
		!freshBloomDown || !freshBloomUp || !freshSsao || !freshSsaoBlur) {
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
	vertexShader_ = std::move(vs);
	compositeFinal_ = std::move(freshCompositeFinal);
	compositeTemp_ = std::move(freshCompositeTemp);
	compositeToEffect_ = std::move(freshCompositeToEffect);
	fxaaFinal_ = std::move(freshFxaaFinal);
	bloomDown_ = std::move(freshBloomDown);
	bloomUp_ = std::move(freshBloomUp);
	ssaoPass_ = std::move(freshSsao);
	ssaoBlur_ = std::move(freshSsaoBlur);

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
	// [10] = t0..t7, space1: ViewTextures contiguous 8-SRV table.
	// Root signature cost: 1 CBV (2) + 10 Descriptor Tables (10) = 12 DWORDs (budget: 64 DWORDs).
	D3D12_DESCRIPTOR_RANGE ranges[9] = {};
	D3D12_DESCRIPTOR_RANGE viewTexturesRange{};
	viewTexturesRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	viewTexturesRange.NumDescriptors = static_cast<UINT>(SceneGbuffer::ViewTextureSlot::Count);
	viewTexturesRange.BaseShaderRegister = 0;
	viewTexturesRange.RegisterSpace = 1;

	D3D12_ROOT_PARAMETER params[11] = {};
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

void PostProcess::Prepare(ID3D12GraphicsCommandList* cmdList, RenderTexture& scene, const PostProcessSettings& settings, float gameTime)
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
	}

	// Screen effects run even with the look settings off: they are gameplay, not a look
	source = RunEffects(cmdList, constants, source, depth, false);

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
	if (settings.enabled && settings.fogEnabled && settings.fogDensity > 0.0f && cameraPerspective_) {
		composite_.flags |= 16u;
		const float fog[kScreenEffectParams] = {
			settings.fogColor.x, settings.fogColor.y, settings.fogColor.z, settings.fogDensity,
			settings.fogHeight, settings.fogHeightFalloff, cameraHeight_[0], 0.0f,
			cameraHeight_[1] * cameraInfo_[0], cameraHeight_[2] * cameraInfo_[1], cameraHeight_[3], 0.0f,
			cameraInfo_[0], cameraInfo_[1], cameraInfo_[2], cameraInfo_[3] };
		std::memcpy(composite_.params, fog, sizeof(fog));
	}
	compositeBloom_ = bloom ? bloom_[0].srv : source;
	compositeDepth_ = depth;
	compositeSource_ = source;

	useFxaa_ = settings.enabled && settings.fxaa;
	compositeCopy_ = std::any_of(std::begin(effects_), std::end(effects_), [](const ScreenEffect& e) { return e.pso && e.options.afterToneMapping; });
	Target* finishedTarget = nullptr;
	if (compositeCopy_) {
		// Effects after tone mapping: the finished picture into an effect target, the effects over it; Composite then only copies it
		Target& target = FreeEffectTarget(compositeSource_, compositeSource_);
		BeginPass(cmdList, target, false);
		DrawFullscreen(cmdList, compositeToEffect_.Get(), composite_, compositeSource_, compositeBloom_, compositeDepth_);
		EndPass(cmdList, target);
		finishedTarget = &target;
		compositeSource_ = RunEffects(cmdList, constants, target.srv, depth, true, &finishedTarget);
	} else if (useFxaa_) {
		BeginPass(cmdList, fxaaSource_, false);
		DrawFullscreen(cmdList, compositeTemp_.Get(), composite_, compositeSource_, compositeBloom_, compositeDepth_);
		EndPass(cmdList, fxaaSource_);
		compositeSource_ = fxaaSource_.srv;
	}

	// Capture finished pre-UI frame for Previous Frame (slot 5) / CaptureScreen() only when needed
	if (recordHistory_ || captureRequested_) {
		Target* historySrc = finishedTarget;
		if (!historySrc) {
			Target& target = FreeEffectTarget(compositeSource_, compositeSource_);
			BeginPass(cmdList, target, false);
			DrawFullscreen(cmdList, compositeToEffect_.Get(), composite_, compositeSource_, compositeBloom_, compositeDepth_);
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
	if (compositeCopy_ && !useFxaa_) {
		Constants copy{}; // flags 0 = pass-through: the picture is finished already
		DrawFullscreen(cmdList, compositeFinal_.Get(), copy, compositeSource_, compositeSource_, compositeDepth_);
		return;
	}
	DrawFullscreen(cmdList, useFxaa_ ? fxaaFinal_.Get() : compositeFinal_.Get(), composite_, compositeSource_, compositeBloom_, compositeDepth_);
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
	DrawFullscreen(cmdList, compositeFinal_.Get(), constants, source, source, depth);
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
