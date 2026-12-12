#include "3d/ShadowMap.h"
#include "base/DirectXCommon.h"
#include "base/DXCManager.h"
#include "base/Log.h"
#include <algorithm>
#include <cassert>
#include <iterator>

ShadowMap::~ShadowMap()
{
	if (dxCommon_) {
		if (textureResource_) dxCommon_->DeferRelease(textureResource_);
		if (spotShadowResource_) dxCommon_->DeferRelease(spotShadowResource_);
		if (pointShadowResource_) dxCommon_->DeferRelease(pointShadowResource_);
		if (pipelineState_) dxCommon_->DeferRelease(pipelineState_);
		if (instancedPipelineState_) dxCommon_->DeferRelease(instancedPipelineState_);
		if (depthPrepassPso_) dxCommon_->DeferRelease(depthPrepassPso_);
		if (depthPrepassInstancedPso_) dxCommon_->DeferRelease(depthPrepassInstancedPso_);
		if (rootSignature_) dxCommon_->DeferRelease(rootSignature_);
	}
	textureResource_.Reset();
	pipelineState_.Reset();
	instancedPipelineState_.Reset();
	depthPrepassPso_.Reset();
	depthPrepassInstancedPso_.Reset();
	rootSignature_.Reset();
}

void ShadowMap::Initialize(
	DirectXCommon* dxCommon,
	DXCManager* dxc,
	ID3D12RootSignature* rootSignature,
	uint32_t dsvIndex,
	uint32_t srvIndex)
{
	assert(dxCommon != nullptr);
	assert(dxc != nullptr);
	dxCommon_ = dxCommon;

	viewport_.TopLeftX = 0.0f;
	viewport_.TopLeftY = 0.0f;
	viewport_.Width = static_cast<float>(kShadowMapWidth);
	viewport_.Height = static_cast<float>(kShadowMapHeight);
	viewport_.MinDepth = 0.0f;
	viewport_.MaxDepth = 1.0f;

	scissorRect_.left = 0;
	scissorRect_.top = 0;
	scissorRect_.right = static_cast<LONG>(kShadowMapWidth);
	scissorRect_.bottom = static_cast<LONG>(kShadowMapHeight);

	CreateResource();
	CreateViews(dsvIndex, srvIndex);
	CreatePipeline(dxc, rootSignature);
}

void ShadowMap::CreateResource()
{
	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = kShadowMapWidth;
	desc.Height = kShadowMapHeight;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_R32_TYPELESS;
	desc.SampleDesc.Count = 1;
	desc.SampleDesc.Quality = 0;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

	D3D12_HEAP_PROPERTIES heapProps{};
	heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

	D3D12_CLEAR_VALUE clearVal{};
	clearVal.Format = DXGI_FORMAT_D32_FLOAT;
	clearVal.DepthStencil.Depth = 1.0f;
	clearVal.DepthStencil.Stencil = 0;

	HRESULT hr = dxCommon_->GetDevice()->CreateCommittedResource(
		&heapProps,
		D3D12_HEAP_FLAG_NONE,
		&desc,
		D3D12_RESOURCE_STATE_DEPTH_WRITE,
		&clearVal,
		IID_PPV_ARGS(&textureResource_)
	);
	assert(SUCCEEDED(hr));
	currentState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;

	// Spot shadow 2x2 atlas (2048x2048, 4 x 1024^2 tiles)
	constexpr D3D12_RESOURCE_STATES kShadowReadState =
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	D3D12_RESOURCE_DESC spotDesc = desc;
	spotDesc.Width = kSpotAtlasWidth;
	spotDesc.Height = kSpotAtlasHeight;
	spotDesc.DepthOrArraySize = 1;
	hr = dxCommon_->GetDevice()->CreateCommittedResource(
		&heapProps, D3D12_HEAP_FLAG_NONE, &spotDesc,
		kShadowReadState, &clearVal, IID_PPV_ARGS(&spotShadowResource_));
	assert(SUCCEEDED(hr));
	spotState_ = kShadowReadState;

	// Point shadow cube map (512^2 x 6 faces)
	D3D12_RESOURCE_DESC pointDesc = desc;
	pointDesc.Width = kPointFaceSize;
	pointDesc.Height = kPointFaceSize;
	pointDesc.DepthOrArraySize = 6;
	hr = dxCommon_->GetDevice()->CreateCommittedResource(
		&heapProps, D3D12_HEAP_FLAG_NONE, &pointDesc,
		kShadowReadState, &clearVal, IID_PPV_ARGS(&pointShadowResource_));
	assert(SUCCEEDED(hr));
	pointState_ = kShadowReadState;
}

void ShadowMap::CreateViews(uint32_t dsvIndex, uint32_t srvIndex)
{
	ID3D12Device* device = dxCommon_->GetDevice();

	// DSV (D32_FLOAT)
	D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
	dsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
	dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	dsvDesc.Flags = D3D12_DSV_FLAG_NONE;

	dsvHandle_ = dxCommon_->GetDsvCPUDescriptorHandle(dsvIndex);
	device->CreateDepthStencilView(textureResource_.Get(), &dsvDesc, dsvHandle_);

	// SRV (R32_FLOAT)
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
	srvDesc.Format = DXGI_FORMAT_R32_FLOAT;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Texture2D.MipLevels = 1;
	srvDesc.Texture2D.MostDetailedMip = 0;

	srvCpuHandle_ = dxCommon_->GetSrvCPUDescriptorHandle(srvIndex);
	srvGpuHandle_ = dxCommon_->GetSrvGPUDescriptorHandle(srvIndex);
	device->CreateShaderResourceView(textureResource_.Get(), &srvDesc, srvCpuHandle_);

	// Spot shadow atlas DSV + SRV (fixed slot kSpotShadowSrvIndex = 137)
	if (spotShadowResource_) {
		spotDsvHandle_ = dxCommon_->GetDsvCPUDescriptorHandle(DirectXCommon::kSpotShadowDsvIndex);
		device->CreateDepthStencilView(spotShadowResource_.Get(), &dsvDesc, spotDsvHandle_);
		D3D12_CPU_DESCRIPTOR_HANDLE spotSrvCpu = dxCommon_->GetSrvCPUDescriptorHandle(DirectXCommon::kSpotShadowSrvIndex);
		spotSrvGpuHandle_ = dxCommon_->GetSrvGPUDescriptorHandle(DirectXCommon::kSpotShadowSrvIndex);
		device->CreateShaderResourceView(spotShadowResource_.Get(), &srvDesc, spotSrvCpu);
	}

	// Point shadow cube 6 face DSVs + TextureCube SRV (fixed slot kPointShadowSrvIndex = 138, contiguous with 137)
	if (pointShadowResource_) {
		for (UINT face = 0; face < 6; ++face) {
			D3D12_DEPTH_STENCIL_VIEW_DESC faceDsv{};
			faceDsv.Format = DXGI_FORMAT_D32_FLOAT;
			faceDsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
			faceDsv.Texture2DArray.MipSlice = 0;
			faceDsv.Texture2DArray.FirstArraySlice = face;
			faceDsv.Texture2DArray.ArraySize = 1;
			pointDsvHandles_[face] = dxCommon_->GetDsvCPUDescriptorHandle(DirectXCommon::kPointShadowDsvBaseIndex + face);
			device->CreateDepthStencilView(pointShadowResource_.Get(), &faceDsv, pointDsvHandles_[face]);
		}
		D3D12_SHADER_RESOURCE_VIEW_DESC cubeSrv{};
		cubeSrv.Format = DXGI_FORMAT_R32_FLOAT;
		cubeSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
		cubeSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		cubeSrv.TextureCube.MipLevels = 1;
		cubeSrv.TextureCube.MostDetailedMip = 0;
		D3D12_CPU_DESCRIPTOR_HANDLE pointSrvCpu = dxCommon_->GetSrvCPUDescriptorHandle(DirectXCommon::kPointShadowSrvIndex);
		pointSrvGpuHandle_ = dxCommon_->GetSrvGPUDescriptorHandle(DirectXCommon::kPointShadowSrvIndex);
		device->CreateShaderResourceView(pointShadowResource_.Get(), &cubeSrv, pointSrvCpu);
	}
}

void ShadowMap::CreatePipeline(DXCManager* dxc, ID3D12RootSignature* rootSignature)
{
	ID3D12Device* device = dxCommon_->GetDevice();

	assert(rootSignature != nullptr);
	rootSignature_ = rootSignature; // the object pipeline's: casters bind the same transform, bones and instances

	// Input Elements
	D3D12_INPUT_ELEMENT_DESC inputElementDescs[7] = {};
	inputElementDescs[0].SemanticName = "POSITION";
	inputElementDescs[0].SemanticIndex = 0;
	inputElementDescs[0].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	inputElementDescs[0].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

	inputElementDescs[1].SemanticName = "TEXCOORD";
	inputElementDescs[1].SemanticIndex = 0;
	inputElementDescs[1].Format = DXGI_FORMAT_R32G32_FLOAT;
	inputElementDescs[1].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

	inputElementDescs[2].SemanticName = "NORMAL";
	inputElementDescs[2].SemanticIndex = 0;
	inputElementDescs[2].Format = DXGI_FORMAT_R32G32B32_FLOAT;
	inputElementDescs[2].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

	inputElementDescs[3].SemanticName = "BLENDINDICES";
	inputElementDescs[3].SemanticIndex = 0;
	inputElementDescs[3].Format = DXGI_FORMAT_R32G32B32A32_UINT;
	inputElementDescs[3].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

	inputElementDescs[4].SemanticName = "BLENDWEIGHT";
	inputElementDescs[4].SemanticIndex = 0;
	inputElementDescs[4].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	inputElementDescs[4].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	// Second UV set (VertexData::texcoord2): the VAT index of Mesh-domain graphs
	inputElementDescs[5].SemanticName = "TEXCOORD";
	inputElementDescs[5].SemanticIndex = 1;
	inputElementDescs[5].Format = DXGI_FORMAT_R32G32_FLOAT;
	inputElementDescs[5].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	// Vertex tangent (VertexData::tangent)
	inputElementDescs[6].SemanticName = "TANGENT";
	inputElementDescs[6].SemanticIndex = 0;
	inputElementDescs[6].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	inputElementDescs[6].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

	// Rasterizer with Depth Bias
	D3D12_RASTERIZER_DESC rasterizerDesc{};
	rasterizerDesc.FillMode = D3D12_FILL_MODE_SOLID;
	rasterizerDesc.CullMode = D3D12_CULL_MODE_BACK;
	rasterizerDesc.FrontCounterClockwise = FALSE;
	rasterizerDesc.DepthBias = 1000;
	rasterizerDesc.DepthBiasClamp = 0.0f;
	rasterizerDesc.SlopeScaledDepthBias = 1.5f;
	rasterizerDesc.DepthClipEnable = TRUE;

	// Depth Stencil: Depth write enabled
	D3D12_DEPTH_STENCIL_DESC depthStencilDesc{};
	depthStencilDesc.DepthEnable = TRUE;
	depthStencilDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
	depthStencilDesc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	depthStencilDesc.StencilEnable = FALSE;

	// Compile Shadow.VS.hlsl
	Microsoft::WRL::ComPtr<IDxcBlob> vsBlob = dxc->CompileShader(
		L"shaders/Shadow.VS.hlsl",
		L"vs_6_0",
		dxc->GetDxcUtils(),
		dxc->GetDxcCompiler(),
		dxc->GetIncludeHandler()
	);
	assert(vsBlob != nullptr);

	D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
	psoDesc.pRootSignature = rootSignature_.Get();
	psoDesc.InputLayout = { inputElementDescs, _countof(inputElementDescs) };
	psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
	psoDesc.PS = { nullptr, 0 }; // Depth-only pass, no pixel shader
	psoDesc.RasterizerState = rasterizerDesc;
	psoDesc.DepthStencilState = depthStencilDesc;
	psoDesc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
	psoDesc.NumRenderTargets = 0; // No color render targets
	psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	psoDesc.SampleDesc.Count = 1;
	psoDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

	HRESULT hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pipelineState_));
	assert(SUCCEEDED(hr));
	std::copy(std::begin(inputElementDescs), std::end(inputElementDescs), std::begin(inputElements_));
	casterDesc_ = psoDesc;
	casterDesc_.InputLayout = { inputElements_, _countof(inputElements_) };

	Microsoft::WRL::ComPtr<IDxcBlob> instancedBlob = dxc->CompileShader(L"shaders/Shadow.Instanced.VS.hlsl", L"vs_6_0",
		dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	assert(instancedBlob != nullptr);
	psoDesc.VS = { instancedBlob->GetBufferPointer(), instancedBlob->GetBufferSize() };
	hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&instancedPipelineState_));
	assert(SUCCEEDED(hr));

	// Zero-bias depth-only PSOs for the view-space character depth prepass (contact shadows)
	D3D12_GRAPHICS_PIPELINE_STATE_DESC prepassDesc = casterDesc_;
	prepassDesc.RasterizerState.DepthBias = 0;
	prepassDesc.RasterizerState.SlopeScaledDepthBias = 0.0f;
	hr = device->CreateGraphicsPipelineState(&prepassDesc, IID_PPV_ARGS(&depthPrepassPso_));
	assert(SUCCEEDED(hr));
	prepassDesc.VS = { instancedBlob->GetBufferPointer(), instancedBlob->GetBufferSize() };
	hr = device->CreateGraphicsPipelineState(&prepassDesc, IID_PPV_ARGS(&depthPrepassInstancedPso_));
	assert(SUCCEEDED(hr));
}

bool ShadowMap::Reload(DXCManager* dxc, const std::wstring& shaderDir, std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired, std::string* error)
{
	if (!dxc || !dxCommon_ || !dxCommon_->GetDevice() || !rootSignature_) {
		if (error) *error = "ShadowMap is not initialised.";
		return false;
	}
	Microsoft::WRL::ComPtr<IDxcBlob> vsBlob = dxc->TryCompileShader(shaderDir + L"/Shadow.VS.hlsl", L"vs_6_0", error);
	if (!vsBlob) return false;
	Microsoft::WRL::ComPtr<IDxcBlob> instancedBlob = dxc->TryCompileShader(shaderDir + L"/Shadow.Instanced.VS.hlsl", L"vs_6_0", error);
	if (!instancedBlob) return false;

	ID3D12Device* device = dxCommon_->GetDevice();
	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = casterDesc_;
	desc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
	Microsoft::WRL::ComPtr<ID3D12PipelineState> freshMain, freshInstanced, freshPrepass, freshPrepassInstanced;
	if (FAILED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&freshMain)))) {
		if (error) *error = "CreateGraphicsPipelineState failed for ShadowMap.";
		return false;
	}
	desc.VS = { instancedBlob->GetBufferPointer(), instancedBlob->GetBufferSize() };
	if (FAILED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&freshInstanced)))) {
		if (error) *error = "CreateGraphicsPipelineState failed for ShadowMap (instanced).";
		return false;
	}
	D3D12_GRAPHICS_PIPELINE_STATE_DESC prepassDesc = casterDesc_;
	prepassDesc.RasterizerState.DepthBias = 0;
	prepassDesc.RasterizerState.SlopeScaledDepthBias = 0.0f;
	prepassDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
	if (FAILED(device->CreateGraphicsPipelineState(&prepassDesc, IID_PPV_ARGS(&freshPrepass)))) {
		if (error) *error = "CreateGraphicsPipelineState failed for ShadowMap (depth prepass).";
		return false;
	}
	prepassDesc.VS = { instancedBlob->GetBufferPointer(), instancedBlob->GetBufferSize() };
	if (FAILED(device->CreateGraphicsPipelineState(&prepassDesc, IID_PPV_ARGS(&freshPrepassInstanced)))) {
		if (error) *error = "CreateGraphicsPipelineState failed for ShadowMap (depth prepass instanced).";
		return false;
	}

	if (pipelineState_) retired.push_back(pipelineState_);
	if (instancedPipelineState_) retired.push_back(instancedPipelineState_);
	if (depthPrepassPso_) retired.push_back(depthPrepassPso_);
	if (depthPrepassInstancedPso_) retired.push_back(depthPrepassInstancedPso_);
	pipelineState_ = std::move(freshMain);
	instancedPipelineState_ = std::move(freshInstanced);
	depthPrepassPso_ = std::move(freshPrepass);
	depthPrepassInstancedPso_ = std::move(freshPrepassInstanced);
	return true;
}

Microsoft::WRL::ComPtr<ID3D12PipelineState> ShadowMap::CreateCasterPso(IDxcBlob* vs, IDxcBlob* ps) const
{
	Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
	if (!dxCommon_ || !vs || !ps || !casterDesc_.pRootSignature) return pso;
	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = casterDesc_;
	desc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
	desc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
	if (FAILED(dxCommon_->GetDevice()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso)))) pso.Reset();
	return pso;
}

void ShadowMap::BeginShadowPass(ID3D12GraphicsCommandList* cmdList)
{
	if (currentState_ != D3D12_RESOURCE_STATE_DEPTH_WRITE) {
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
		barrier.Transition.pResource = textureResource_.Get();
		barrier.Transition.StateBefore = currentState_;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
		barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		cmdList->ResourceBarrier(1, &barrier);
		currentState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
	}

	cmdList->RSSetViewports(1, &viewport_);
	cmdList->RSSetScissorRects(1, &scissorRect_);
	cmdList->OMSetRenderTargets(0, nullptr, FALSE, &dsvHandle_);
	cmdList->ClearDepthStencilView(dsvHandle_, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

	cmdList->SetGraphicsRootSignature(rootSignature_.Get());
	cmdList->SetPipelineState(pipelineState_.Get());
}

void ShadowMap::SetCascadeTile(ID3D12GraphicsCommandList* cmdList, int cascade)
{
	const LONG x = static_cast<LONG>((cascade % 2) * kTileSize);
	const LONG y = static_cast<LONG>((cascade / 2) * kTileSize);
	const D3D12_VIEWPORT viewport{ static_cast<float>(x), static_cast<float>(y), static_cast<float>(kTileSize), static_cast<float>(kTileSize), 0.0f, 1.0f };
	const D3D12_RECT scissor{ x, y, x + static_cast<LONG>(kTileSize), y + static_cast<LONG>(kTileSize) };
	cmdList->RSSetViewports(1, &viewport);
	cmdList->RSSetScissorRects(1, &scissor);
}

void ShadowMap::EndShadowPass(ID3D12GraphicsCommandList* cmdList)
{
	constexpr D3D12_RESOURCE_STATES kShadowReadState =
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	if (currentState_ != kShadowReadState) {
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
		barrier.Transition.pResource = textureResource_.Get();
		barrier.Transition.StateBefore = currentState_;
		barrier.Transition.StateAfter = kShadowReadState;
		barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		cmdList->ResourceBarrier(1, &barrier);
		currentState_ = kShadowReadState;
	}
}

void ShadowMap::BeginSpotShadowPass(ID3D12GraphicsCommandList* cmdList)
{
	if (!spotShadowResource_) return;
	if (spotState_ != D3D12_RESOURCE_STATE_DEPTH_WRITE) {
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = spotShadowResource_.Get();
		barrier.Transition.StateBefore = spotState_;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
		barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		cmdList->ResourceBarrier(1, &barrier);
		spotState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
	}
	cmdList->OMSetRenderTargets(0, nullptr, FALSE, &spotDsvHandle_);
	cmdList->ClearDepthStencilView(spotDsvHandle_, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
	cmdList->SetGraphicsRootSignature(rootSignature_.Get());
	cmdList->SetPipelineState(pipelineState_.Get());
}

void ShadowMap::SetSpotTile(ID3D12GraphicsCommandList* cmdList, int slot)
{
	const int s = std::clamp(slot, 0, static_cast<int>(kMaxSpotShadows) - 1);
	const LONG x = static_cast<LONG>((s % 2) * kSpotTileSize);
	const LONG y = static_cast<LONG>((s / 2) * kSpotTileSize);
	const D3D12_VIEWPORT vp{ static_cast<float>(x), static_cast<float>(y), static_cast<float>(kSpotTileSize), static_cast<float>(kSpotTileSize), 0.0f, 1.0f };
	const D3D12_RECT sc{ x, y, x + static_cast<LONG>(kSpotTileSize), y + static_cast<LONG>(kSpotTileSize) };
	cmdList->RSSetViewports(1, &vp);
	cmdList->RSSetScissorRects(1, &sc);
}

void ShadowMap::EndSpotShadowPass(ID3D12GraphicsCommandList* cmdList)
{
	if (!spotShadowResource_) return;
	constexpr D3D12_RESOURCE_STATES kShadowReadState =
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	if (spotState_ != kShadowReadState) {
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = spotShadowResource_.Get();
		barrier.Transition.StateBefore = spotState_;
		barrier.Transition.StateAfter = kShadowReadState;
		barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		cmdList->ResourceBarrier(1, &barrier);
		spotState_ = kShadowReadState;
	}
}

void ShadowMap::BeginPointShadowPass(ID3D12GraphicsCommandList* cmdList)
{
	if (!pointShadowResource_) return;
	if (pointState_ != D3D12_RESOURCE_STATE_DEPTH_WRITE) {
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = pointShadowResource_.Get();
		barrier.Transition.StateBefore = pointState_;
		barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
		barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		cmdList->ResourceBarrier(1, &barrier);
		pointState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
	}
	cmdList->SetGraphicsRootSignature(rootSignature_.Get());
	cmdList->SetPipelineState(pipelineState_.Get());
}

void ShadowMap::SetPointFace(ID3D12GraphicsCommandList* cmdList, int face)
{
	const int f = std::clamp(face, 0, 5);
	const D3D12_VIEWPORT vp{ 0.0f, 0.0f, static_cast<float>(kPointFaceSize), static_cast<float>(kPointFaceSize), 0.0f, 1.0f };
	const D3D12_RECT sc{ 0, 0, static_cast<LONG>(kPointFaceSize), static_cast<LONG>(kPointFaceSize) };
	cmdList->RSSetViewports(1, &vp);
	cmdList->RSSetScissorRects(1, &sc);
	cmdList->OMSetRenderTargets(0, nullptr, FALSE, &pointDsvHandles_[f]);
	cmdList->ClearDepthStencilView(pointDsvHandles_[f], D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
}

void ShadowMap::EndPointShadowPass(ID3D12GraphicsCommandList* cmdList)
{
	if (!pointShadowResource_) return;
	constexpr D3D12_RESOURCE_STATES kShadowReadState =
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	if (pointState_ != kShadowReadState) {
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = pointShadowResource_.Get();
		barrier.Transition.StateBefore = pointState_;
		barrier.Transition.StateAfter = kShadowReadState;
		barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		cmdList->ResourceBarrier(1, &barrier);
		pointState_ = kShadowReadState;
	}
}
