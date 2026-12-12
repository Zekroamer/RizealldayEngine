#include "base/GraphicPipeline.h"
#include "render/GraphPreamble.h"
#include "render/SceneGbuffer.h"
#include "base/DXCManager.h"
#include "base/DirectXCommon.h"
#include "base/Log.h"
#include "3d/ShadowMap.h"
#include <algorithm>
#include <memory>

void GraphicPipeline::Initialize(ID3D12Device* pDevice, DXCManager* dxc)
{
	this->device = pDevice;
	CreateRootSignature();
	if (!rootSignature) {
		return;
	}
	// Compile once, then create PSOs for all blend modes
	ShaderBlobs blobs;
	blobs.vs = dxc->CompileShader(L"shaders/Object3d.VS.hlsl", L"vs_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	blobs.ps = dxc->CompileShader(L"shaders/Object3d.PS.hlsl", L"ps_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	blobs.psMrt = dxc->TryCompileShaderSource("#define RIZE_SCENE_MRT 1\n#include \"Object3d.PS.hlsl\"\n", L"Object3d.Mrt.PS.hlsl", L"ps_6_0", nullptr);
	blobs.gs = dxc->CompileShader(L"shaders/Object3d.GS.hlsl", L"gs_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	blobs.explode = dxc->CompileShader(L"shaders/Object3d.Explode.GS.hlsl", L"gs_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	blobs.outlineVs = dxc->CompileShader(L"shaders/Object3d.Outline.VS.hlsl", L"vs_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	blobs.outlinePs = dxc->CompileShader(L"shaders/Object3d.Outline.PS.hlsl", L"ps_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	blobs.outlinePsMrt = dxc->TryCompileShaderSource("#define RIZE_SCENE_MRT 1\n#include \"Object3d.Outline.PS.hlsl\"\n", L"Object3d.Outline.Mrt.PS.hlsl", L"ps_6_0", nullptr);
	blobs.instancedVs = dxc->CompileShader(L"shaders/Object3d.Instanced.VS.hlsl", L"vs_6_0", dxc->GetDxcUtils(), dxc->GetDxcCompiler(), dxc->GetIncludeHandler());
	assert(blobs.vs != nullptr && blobs.ps != nullptr && blobs.psMrt != nullptr);
	blobs_ = blobs;
	for (int i = 0; i < static_cast<int>(BlendMode::Count); i++) {
		const bool created = CreatePso(static_cast<BlendMode>(i), blobs, psos_);
		assert(created);
		(void)created;
	}
}

bool GraphicPipeline::Reload(DXCManager* dxc, const std::wstring& shaderDir, std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired, std::string* error)
{
	if (!dxc || !device || !rootSignature) {
		if (error) *error = "Pipeline is not initialised.";
		return false;
	}
	ShaderBlobs blobs;
	struct Stage { const wchar_t* file; const wchar_t* profile; Microsoft::WRL::ComPtr<IDxcBlob>* out; };
	const Stage stages[] = {
		{ L"Object3d.VS.hlsl", L"vs_6_0", &blobs.vs },
		{ L"Object3d.PS.hlsl", L"ps_6_0", &blobs.ps },
		{ L"Object3d.GS.hlsl", L"gs_6_0", &blobs.gs },
		{ L"Object3d.Explode.GS.hlsl", L"gs_6_0", &blobs.explode },
		{ L"Object3d.Outline.VS.hlsl", L"vs_6_0", &blobs.outlineVs },
		{ L"Object3d.Outline.PS.hlsl", L"ps_6_0", &blobs.outlinePs },
		{ L"Object3d.Instanced.VS.hlsl", L"vs_6_0", &blobs.instancedVs },
	};
	for (const Stage& stage : stages) {
		*stage.out = dxc->TryCompileShader(shaderDir + L"/" + stage.file, stage.profile, error);
		if (!*stage.out) return false;
	}
	blobs.psMrt = dxc->TryCompileShaderSource("#define RIZE_SCENE_MRT 1\n#include \"Object3d.PS.hlsl\"\n", L"Object3d.Mrt.PS.hlsl", L"ps_6_0", error, shaderDir);
	if (!blobs.psMrt) return false;
	blobs.outlinePsMrt = dxc->TryCompileShaderSource("#define RIZE_SCENE_MRT 1\n#include \"Object3d.Outline.PS.hlsl\"\n", L"Object3d.Outline.Mrt.PS.hlsl", L"ps_6_0", error, shaderDir);
	if (!blobs.outlinePsMrt) return false;
	PsoSet fresh;
	for (int i = 0; i < static_cast<int>(BlendMode::Count); i++) {
		if (!CreatePso(static_cast<BlendMode>(i), blobs, fresh)) {
			if (error) *error = "CreateGraphicsPipelineState failed (does the shader still match the root signature and input layout?)";
			return false;
		}
	}
	for (int i = 0; i < static_cast<int>(BlendMode::Count); i++) {
		for (Microsoft::WRL::ComPtr<ID3D12PipelineState>* pso : { psos_.standard + i, psos_.standardMrt + i, psos_.backBuffer + i, psos_.gs + i, psos_.gsMrt + i, psos_.explode + i, psos_.explodeMrt + i }) {
			if (*pso) retired.push_back(*pso);
		}
	}
	if (psos_.outline) retired.push_back(psos_.outline);
	if (psos_.outlineMrt) retired.push_back(psos_.outlineMrt);
	if (psos_.instanced) retired.push_back(psos_.instanced);
	if (psos_.instancedMrt) retired.push_back(psos_.instancedMrt);
	psos_ = std::move(fresh);
	blobs_ = blobs;
	ReleaseAllMeshGraphs(retired); // built from the old object shader
	return true;
}

std::string GraphicPipeline::MeshGraphShaderSource(const std::string& surfaceCode, MeshGraphPass pass, bool mrt)
{
	const auto [preamble, surfaceBody] = SplitGraphPreamble(surfaceCode); // functions of shader files go before the surface
	// The object pixel shader first (its declarations), then the graph's surface function it calls. The shadow and
	// outline passes only run the surface for its clip(): their own main() follows it.
	std::string source = mrt ? "#define RIZE_SCENE_MRT 1\n" : "";
	source += pass == MeshGraphPass::Main ? "#define RIZE_MESH_GRAPH 1\n" : "#define RIZE_MESH_GRAPH 1\n#define RIZE_MESH_GRAPH_NO_MAIN 1\n";
	if (pass == MeshGraphPass::Shadow) source += "#define RIZE_MESH_GRAPH_SHADOW 1\n"; // see-through graphs clip only here
	source += "#include \"Object3d.PS.hlsl\"\n"
		"#include \"GraphCommon.hlsli\"\n"
		// The object's transform (root parameter 1, visible to every stage) for Object Position
		"struct MeshGraphObject { float4x4 WVP; float4x4 World; float4x4 WorldInverseTranspose; };\n"
		"ConstantBuffer<MeshGraphObject> gMeshObject : register(b0);\n"
		"#define gMeshClampSampler gClampSampler\n"
		// Object3d::MeshGraphConstants: this object's Graph parameter values, VAT playback and shell extrusion
		"cbuffer MeshGraphConstants : register(b4) { float4 gParams[8]; float4 gVat; float4 gShell; };\n"
		"#define gTime gCamera.time\n"
		// Graph texture slots: 0 = the object's texture (t0), 1..3 use the object's map slots t2..t4
		"#define gTexture0 gTexture\n"
		"#define gTexture1 gNormalMap\n"
		"#define gTexture2 gOrmMap\n"
		"#define gTexture3 gEmissiveMap\n"
		+ preamble +
		"MeshSurface MeshGraphSurface(VertexShaderOutput input)\n"
		"{\n"
		"    const float2 uv = input.texcoord;\n"
		"    const float2 screenPosition = input.position.xy;\n"
		"    const float2 screenUV = input.position.xy / max(screenSize, float2(1.0, 1.0));\n"
		"    const float3 worldPosition = input.worldPosition;\n"
		"    const float3 worldNormal = normalize(input.normal);\n"
		"    const float3 viewDirection = normalize(gCamera.worldPosition - input.worldPosition);\n"
		"    const float3 objectPosition = gMeshObject.World[3].xyz;\n"
		"    const float4 vertexColor = float4(1.0, 1.0, 1.0, 1.0);\n"
		"    const float objectRandom = gVat.w;\n"
		"    const float shellLayer = input.shellData.x;\n"
		"    const float shellIndex = input.shellData.y;\n"
		"    float3 worldTangent, worldBitangent;\n"
		"    MeshWorldTangentFrame(worldNormal, input.tangent, worldPosition, uv, worldTangent, worldBitangent);\n"
		"    float3 baseColor = float3(1.0, 1.0, 1.0);\n"
		"    float alpha = 1.0;\n"
		"    float3 normal = float3(0.0, 0.0, 1.0);\n"
		"    float roughness = 0.5;\n"
		"    float metallic = 0.0;\n"
		"    float occlusion = 1.0;\n"
		"    float3 emissive = float3(0.0, 0.0, 0.0);\n"
		"    int unlit = 0;\n"
		"    int receivesSsr = 0;\n"
		"    int subsurface = 0;\n"
		"    {\n" + surfaceBody + "\n    }\n"
		"    MeshSurface surface;\n"
		"    surface.baseColor = baseColor;\n"
		"    surface.alpha = alpha;\n"
		"    surface.normal = normal;\n"
		"    surface.roughness = roughness;\n"
		"    surface.metallic = metallic;\n"
		"    surface.occlusion = occlusion;\n"
		"    surface.emissive = emissive;\n"
		"    surface.unlit = unlit;\n"
		"    surface.receivesSsr = receivesSsr;\n"
		"    surface.subsurface = subsurface;\n"
		"    return surface;\n"
		"}\n";
	if (pass == MeshGraphPass::Shadow) source += "void main(VertexShaderOutput input) { MeshGraphSurface(input); }\n";
	if (pass == MeshGraphPass::Outline) {
		source += mrt
			? "PixelShaderOutput main(VertexShaderOutput input) { MeshGraphSurface(input); PixelShaderOutput o; o.color = gMaterial.outlineColor; o.normal = 0; o.ambient = 0; o.motion = ComputeScreenMotion(input.currClip, input.prevClip); return o; }\n"
			: "PixelShaderOutput main(VertexShaderOutput input) { MeshGraphSurface(input); PixelShaderOutput o; o.color = gMaterial.outlineColor; return o; }\n";
	}
	return source;
}

std::string GraphicPipeline::MeshGraphVertexSource(const std::string& vertexCode, const char* shaderFile)
{
	const auto [preamble, vertexBody] = SplitGraphPreamble(vertexCode); // functions of shader files go before the vertex function
	return std::string("#define RIZE_MESH_GRAPH_VERTEX 1\n#include \"") + shaderFile + "\"\n"
		"#include \"GraphCommon.hlsli\"\n"
		"struct MeshGraphCamera { float3 worldPosition; float time; };\n"
		"ConstantBuffer<MeshGraphCamera> gMeshCamera : register(b2);\n"
		"cbuffer MeshGraphConstants : register(b4) { float4 gParams[8]; float4 gVat; float4 gShell; };\n"
		"#define gTime gMeshCamera.time\n"
		// The graph's texture slots (VAT textures are read texel by texel here)
		"Texture2D<float4> gTexture0 : register(t0);\n"
		"Texture2D<float4> gTexture1 : register(t2);\n"
		"Texture2D<float4> gTexture2 : register(t3);\n"
		"Texture2D<float4> gTexture3 : register(t4);\n"
		+ preamble +
		"void MeshGraphVertex(VertexShaderInput input, inout ObjectVertex v, float4x4 world, float32_t3x3 worldInverseTranspose, uint instanceId, out float32_t2 outShellData)\n"
		"{\n"
		"    const float shellCount = gShell.x;\n"
		"    const float shellIndex = shellCount > 1.5 ? float(instanceId) : 0.0;\n"
		"    const float shellLayer = shellCount > 1.5 ? saturate(shellIndex / (shellCount - 1.0)) : 0.0;\n"
		"    outShellData = float32_t2(shellLayer, shellIndex);\n"
		"    if (shellLayer > 0.0 && gShell.y != 0.0) {\n"
		"        const float3 shellWorldN = normalize(mul(v.normal, worldInverseTranspose));\n"
		"        const float3 shellObjOffset = mul(worldInverseTranspose, shellWorldN * (shellLayer * gShell.y));\n"
		"        v.position.xyz += shellObjOffset;\n"
		"    }\n"
		"    const float2 uv = input.texcoord;\n"
		"    const float3 worldPosition = mul(v.position, world).xyz;\n"
		"    const float3 worldNormal = normalize(mul(v.normal, worldInverseTranspose));\n"
		"    const float3 viewDirection = normalize(gMeshCamera.worldPosition - worldPosition);\n"
		"    const float3 objectPosition = world[3].xyz;\n"
		"    const float4 vertexColor = float4(1.0, 1.0, 1.0, 1.0);\n"
		"    const float objectRandom = gVat.w;\n"
		"    float3 worldTangent, worldBitangent;\n"
		"    {\n"
		"        const float4 wt = TransformWorldTangent(v.tangent, world);\n"
		"        if (dot(wt.xyz, wt.xyz) > 1e-6) {\n"
		"            float3 t = wt.xyz - worldNormal * dot(wt.xyz, worldNormal);\n"
		"            const float lenT = length(t);\n"
		"            if (lenT > 1e-4) {\n"
		"                worldTangent = t / lenT;\n"
		"                worldBitangent = cross(worldNormal, worldTangent) * (wt.w < 0.0 ? -1.0 : 1.0);\n"
		"            } else {\n"
		"                GraphTangents(worldNormal, worldTangent, worldBitangent);\n"
		"            }\n"
		"        } else {\n"
		"            GraphTangents(worldNormal, worldTangent, worldBitangent);\n"
		"        }\n"
		"    }\n"
		"    float3 vertexOffset = float3(0.0, 0.0, 0.0);\n"
		"    float3 vertexNormal = float3(0.0, 0.0, 0.0);\n"
		"    {\n" + vertexBody + "\n    }\n"
		"    v.position.xyz += vertexOffset;\n"
		"    if (dot(vertexNormal, vertexNormal) > 1e-8) v.normal = normalize(vertexNormal);\n"
		"}\n";
}

bool GraphicPipeline::BuildMeshGraph(uint64_t key, const std::string& surfaceBody, const MeshGraphOptions& options, const ShadowMap* shadowMap, DXCManager* dxc, std::string* error)
{
	if (meshGraphs_.count(key)) return true;
	if (!dxc || !device || !rootSignature || !blobs_.vs) {
		if (error) *error = "Pipeline is not initialised.";
		return false;
	}
	const auto compile = [&](MeshGraphPass pass, const wchar_t* name, bool mrt = false) {
		return dxc->TryCompileShaderSource(MeshGraphShaderSource(surfaceBody, pass, mrt), name, L"ps_6_0", error);
	};
	ShaderBlobs blobs = blobs_;
	blobs.gs = nullptr;
	blobs.explode = nullptr;
	blobs.ps = compile(MeshGraphPass::Main, L"MeshGraph.PS.hlsl", false);
	if (!blobs.ps) return false;
	const BlendMode blend = options.blend;
	if (blend == BlendMode::Opaque) {
		blobs.psMrt = compile(MeshGraphPass::Main, L"MeshGraph.Mrt.PS.hlsl", true);
		if (!blobs.psMrt) return false;
	} else {
		blobs.psMrt = nullptr; // translucent mesh graphs draw after EndOpaqueMrt (1 RTV)
	}
	// A Vertex offset or Shell extrusion runs the custom vertex stage
	const bool moves = !options.vertexBody.empty() || options.hasShells;
	if (moves) {
		const auto compileVs = [&](const char* file, const wchar_t* name) {
			return dxc->TryCompileShaderSource(MeshGraphVertexSource(options.vertexBody, file), name, L"vs_6_0", error);
		};
		blobs.vs = compileVs("Object3d.VS.hlsl", L"MeshGraph.VS.hlsl");
		blobs.instancedVs = compileVs("Object3d.Instanced.VS.hlsl", L"MeshGraph.Instanced.VS.hlsl");
		blobs.outlineVs = compileVs("Object3d.Outline.VS.hlsl", L"MeshGraph.Outline.VS.hlsl");
		if (!blobs.vs || !blobs.instancedVs || !blobs.outlineVs) return false;
	}
	// Opaque graphs keep the plain outline and shadow; a graph that cuts holes needs them to cut the same holes
	Microsoft::WRL::ComPtr<IDxcBlob> shadowPs;
	if (options.outlineRunsGraph) {
		blobs.outlinePs = compile(MeshGraphPass::Outline, L"MeshGraph.Outline.PS.hlsl", false);
		blobs.outlinePsMrt = (blend == BlendMode::Opaque) ? compile(MeshGraphPass::Outline, L"MeshGraph.Outline.Mrt.PS.hlsl", true) : nullptr;
		if (!blobs.outlinePs || (blend == BlendMode::Opaque && !blobs.outlinePsMrt)) return false;
	} else if (!moves) {
		blobs.outlineVs = nullptr;
		blobs.outlinePs = nullptr;
		blobs.outlinePsMrt = nullptr;
	}
	if (options.shadowRunsGraph) {
		shadowPs = compile(MeshGraphPass::Shadow, L"MeshGraph.Shadow.PS.hlsl");
		if (!shadowPs) return false;
	}
	// See-through graphs: blended, depth read but not written (CreatePso), never instanced or outlined
	if (blend != BlendMode::Opaque) blobs.instancedVs = nullptr;
	PsoSet set;
	if (!CreatePso(blend, blobs, set)) {
		if (error) *error = "CreateGraphicsPipelineState failed for the mesh graph.";
		return false;
	}
	MeshGraphPsos psos;
	psos.main = set.standard[static_cast<int>(blend)];
	psos.mainMrt = set.standardMrt[static_cast<int>(blend)];
	psos.instanced = set.instanced;
	psos.instancedMrt = set.instancedMrt;
	psos.outline = set.outline;
	psos.outlineMrt = set.outlineMrt;
	if (options.shadowRunsGraph && shadowMap) {
		psos.shadow = shadowMap->CreateCasterPso(blobs.vs.Get(), shadowPs.Get());
		if (!psos.shadow) {
			if (error) *error = "CreateGraphicsPipelineState failed for the mesh graph's shadow.";
			return false;
		}
	}
	meshGraphs_[key] = std::move(psos);
	return true;
}

void GraphicPipeline::ReleaseMeshGraph(uint64_t key, std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired)
{
	const auto it = meshGraphs_.find(key);
	if (it == meshGraphs_.end()) return;
	for (auto* pso : { std::addressof(it->second.main), std::addressof(it->second.mainMrt), std::addressof(it->second.instanced), std::addressof(it->second.instancedMrt), std::addressof(it->second.shadow), std::addressof(it->second.outline), std::addressof(it->second.outlineMrt) }) {
		if (*pso) retired.push_back(*pso);
	}
	meshGraphs_.erase(it);
}

void GraphicPipeline::ReleaseAllMeshGraphs(std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired)
{
	while (!meshGraphs_.empty()) ReleaseMeshGraph(meshGraphs_.begin()->first, retired);
}

bool GraphicPipeline::BindMeshGraph(ID3D12GraphicsCommandList* commandList, uint64_t key)
{
	const auto it = meshGraphs_.find(key);
	if (it == meshGraphs_.end()) return false;
	ID3D12PipelineState* pso = (mrtActive_ && it->second.mainMrt) ? it->second.mainMrt.Get() : it->second.main.Get();
	commandList->SetGraphicsRootSignature(rootSignature.Get());
	commandList->SetPipelineState(pso);
	return true;
}

bool GraphicPipeline::BindMeshGraphInstanced(ID3D12GraphicsCommandList* commandList, uint64_t key)
{
	const auto it = meshGraphs_.find(key);
	if (it == meshGraphs_.end() || !it->second.instanced) return false;
	ID3D12PipelineState* pso = (mrtActive_ && it->second.instancedMrt) ? it->second.instancedMrt.Get() : it->second.instanced.Get();
	commandList->SetGraphicsRootSignature(rootSignature.Get());
	commandList->SetPipelineState(pso);
	return true;
}

bool GraphicPipeline::BindMeshGraphOutline(ID3D12GraphicsCommandList* commandList, uint64_t key)
{
	const auto it = meshGraphs_.find(key);
	if (it == meshGraphs_.end() || !it->second.outline) return false;
	ID3D12PipelineState* pso = (mrtActive_ && it->second.outlineMrt) ? it->second.outlineMrt.Get() : it->second.outline.Get();
	commandList->SetPipelineState(pso);
	return true;
}

ID3D12PipelineState* GraphicPipeline::MeshGraphShadowPso(uint64_t key) const
{
	const auto it = meshGraphs_.find(key);
	return it != meshGraphs_.end() ? it->second.shadow.Get() : nullptr;
}

void GraphicPipeline::Bind(ID3D12GraphicsCommandList* commandList, BlendMode mode, GeometryShaderMode gsMode)
{
	commandList->SetGraphicsRootSignature(rootSignature.Get());
	int idx = std::clamp(static_cast<int>(mode), 0, static_cast<int>(BlendMode::Count) - 1);
	if (gsMode == GeometryShaderMode::PassThrough && psos_.gs[idx]) {
		commandList->SetPipelineState((mrtActive_ && psos_.gsMrt[idx]) ? psos_.gsMrt[idx].Get() : psos_.gs[idx].Get());
	} else if (gsMode == GeometryShaderMode::Explode && psos_.explode[idx]) {
		commandList->SetPipelineState((mrtActive_ && psos_.explodeMrt[idx]) ? psos_.explodeMrt[idx].Get() : psos_.explode[idx].Get());
	} else {
		commandList->SetPipelineState((mrtActive_ && psos_.standardMrt[idx]) ? psos_.standardMrt[idx].Get() : psos_.standard[idx].Get());
	}
}

void GraphicPipeline::BindForBackBuffer(ID3D12GraphicsCommandList* commandList, BlendMode mode)
{
	commandList->SetGraphicsRootSignature(rootSignature.Get());
	commandList->SetPipelineState(psos_.backBuffer[std::clamp(static_cast<int>(mode), 0, static_cast<int>(BlendMode::Count) - 1)].Get());
}

void GraphicPipeline::Bind(ID3D12GraphicsCommandList* commandList, BlendMode mode, bool useGeometryShader)
{
	Bind(commandList, mode, useGeometryShader ? GeometryShaderMode::PassThrough : GeometryShaderMode::None);
}

D3D12_BLEND_DESC GraphicPipeline::MakeBlendDesc(BlendMode mode)
{
	D3D12_BLEND_DESC blendDesc{};
	D3D12_RENDER_TARGET_BLEND_DESC& rt = blendDesc.RenderTarget[0];
	rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

	switch (mode) {
	case BlendMode::AlphaBlend:
		rt.BlendEnable    = TRUE;
		rt.SrcBlend       = D3D12_BLEND_SRC_ALPHA;
		rt.DestBlend      = D3D12_BLEND_INV_SRC_ALPHA;
		rt.BlendOp        = D3D12_BLEND_OP_ADD;
		rt.SrcBlendAlpha  = D3D12_BLEND_ONE;
		rt.DestBlendAlpha = D3D12_BLEND_ZERO;
		rt.BlendOpAlpha   = D3D12_BLEND_OP_ADD;
		break;
	case BlendMode::Add:
		rt.BlendEnable    = TRUE;
		rt.SrcBlend       = D3D12_BLEND_SRC_ALPHA;
		rt.DestBlend      = D3D12_BLEND_ONE;
		rt.BlendOp        = D3D12_BLEND_OP_ADD;
		rt.SrcBlendAlpha  = D3D12_BLEND_ONE;
		rt.DestBlendAlpha = D3D12_BLEND_ZERO;
		rt.BlendOpAlpha   = D3D12_BLEND_OP_ADD;
		break;
	case BlendMode::Multiply:
		rt.BlendEnable    = TRUE;
		rt.SrcBlend       = D3D12_BLEND_ZERO;
		rt.DestBlend      = D3D12_BLEND_SRC_COLOR;
		rt.BlendOp        = D3D12_BLEND_OP_ADD;
		rt.SrcBlendAlpha  = D3D12_BLEND_ONE;
		rt.DestBlendAlpha = D3D12_BLEND_ZERO;
		rt.BlendOpAlpha   = D3D12_BLEND_OP_ADD;
		break;
	default: // Opaque
		rt.BlendEnable = FALSE;
		break;
	}
	return blendDesc;
}

void GraphicPipeline::CreateRootSignature()
{
	D3D12_ROOT_SIGNATURE_DESC descriptionRootSignature{};
	Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob = nullptr;
	Microsoft::WRL::ComPtr<ID3DBlob> errorBlob = nullptr;
	Log* logger = Log::GetInstance();
	HRESULT hr;
	D3D12_DESCRIPTOR_RANGE descriptorRange[1] = {};
	descriptorRange[0].BaseShaderRegister = 0;
	descriptorRange[0].NumDescriptors = 1;
	descriptorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	descriptorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

	D3D12_DESCRIPTOR_RANGE shadowRange[1] = {};
	shadowRange[0].BaseShaderRegister = 1; // t1
	shadowRange[0].NumDescriptors = 1;
	shadowRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	shadowRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

	// Root Parameter Layout (index -> type -> register -> visibility):
	// [0] -> CBV              -> register(b3) -> D3D12_SHADER_VISIBILITY_ALL    (Material: Object3d.PS.hlsl & Object3d.Explode.GS.hlsl)
	// [1] -> CBV              -> register(b0) -> D3D12_SHADER_VISIBILITY_VERTEX (TransformationMatrix: Object3d.VS.hlsl)
	// [2] -> DESCRIPTOR_TABLE -> register(t0) -> D3D12_SHADER_VISIBILITY_PIXEL  (Texture SRV: Object3d.PS.hlsl)
	// [3] -> CBV              -> register(b1) -> D3D12_SHADER_VISIBILITY_PIXEL  (LightGroup: Object3d.PS.hlsl)
	// [4] -> CBV              -> register(b1) -> D3D12_SHADER_VISIBILITY_VERTEX (BonePalette: Object3d.VS.hlsl)
	// [5] -> CBV              -> register(b2) -> D3D12_SHADER_VISIBILITY_PIXEL  (CameraForGPU: Object3d.PS.hlsl)
	// [6] -> DESCRIPTOR_TABLE -> register(t1) -> D3D12_SHADER_VISIBILITY_PIXEL  (ShadowMap SRV: Object3d.PS.hlsl)
	// [7..9] -> DESCRIPTOR_TABLE -> register(t2..t4) -> PIXEL (normal, occlusion/roughness/metallic, emissive maps)
	// [10] -> DESCRIPTOR_TABLE -> register(t5) -> PIXEL (environment cube)
	// [11..13] -> SRV -> register(t6..t8) -> PIXEL (lights, clusters, cluster light lists)
	// [14] -> SRV -> register(t0, space1) -> VERTEX (instance transforms of the instanced vertex shaders)
	// [15] -> CBV -> register(b4) -> ALL (Mesh-domain graphs: Graph parameters and VAT playback, Object3d::MeshGraphConstants)
	// [16] -> DESCRIPTOR_TABLE -> register(t0..t7, space2) -> PIXEL (ViewTextures contiguous 8-SRV table)
	// [17] -> DESCRIPTOR_TABLE -> register(t9) -> PIXEL (Stylized Material ramp texture)
	// [18] -> DESCRIPTOR_TABLE -> register(t10) -> PIXEL (Stylized Material part texture: Face SDF / Hair shift / Eye MatCap)
	// [19] -> DESCRIPTOR_TABLE -> register(t11..t12) -> PIXEL (Local shadows: t11 spot 2x2 atlas, t12 point shadow cube)
	// [20] -> CBV              -> register(b5) -> VERTEX (PrevBonePalette: previous frame skinning for motion vectors)
	// Root signature cost: 7 CBVs (14) + 4 SRVs (8) + 10 Descriptor Tables (10) = 32 DWORDs (budget: 64 DWORDs)
	D3D12_DESCRIPTOR_RANGE mapRanges[4] = {};
	D3D12_DESCRIPTOR_RANGE viewTexturesRange[1] = {};
	viewTexturesRange[0].BaseShaderRegister = 0;
	viewTexturesRange[0].RegisterSpace = 2;
	viewTexturesRange[0].NumDescriptors = static_cast<UINT>(SceneGbuffer::ViewTextureSlot::Count);
	viewTexturesRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	viewTexturesRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

	D3D12_DESCRIPTOR_RANGE stylizedRanges[2] = {};
	for (UINT i = 0; i < 2; ++i) {
		stylizedRanges[i].BaseShaderRegister = 9 + i;
		stylizedRanges[i].NumDescriptors = 1;
		stylizedRanges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		stylizedRanges[i].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
	}

	D3D12_DESCRIPTOR_RANGE localShadowsRange[1] = {};
	localShadowsRange[0].BaseShaderRegister = 11; // t11 (spot atlas), t12 (point cube)
	localShadowsRange[0].NumDescriptors = 2;
	localShadowsRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	localShadowsRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

	D3D12_ROOT_PARAMETER rootParamaters[21] = {};
	rootParamaters[20].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParamaters[20].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParamaters[20].Descriptor.ShaderRegister = 5;
	rootParamaters[15].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParamaters[15].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
	rootParamaters[15].Descriptor.ShaderRegister = 4;
	rootParamaters[16].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	rootParamaters[16].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParamaters[16].DescriptorTable.pDescriptorRanges = viewTexturesRange;
	rootParamaters[16].DescriptorTable.NumDescriptorRanges = _countof(viewTexturesRange);
	for (UINT i = 0; i < 2; ++i) {
		rootParamaters[17 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParamaters[17 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParamaters[17 + i].DescriptorTable.pDescriptorRanges = &stylizedRanges[i];
		rootParamaters[17 + i].DescriptorTable.NumDescriptorRanges = 1;
	}
	rootParamaters[19].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	rootParamaters[19].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParamaters[19].DescriptorTable.pDescriptorRanges = localShadowsRange;
	rootParamaters[19].DescriptorTable.NumDescriptorRanges = _countof(localShadowsRange);
	for (UINT i = 0; i < 4; ++i) {
		mapRanges[i].BaseShaderRegister = 2 + i;
		mapRanges[i].NumDescriptors = 1;
		mapRanges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		mapRanges[i].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
		rootParamaters[7 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParamaters[7 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL; // Mesh-domain graphs read VAT textures in the vertex stage
		rootParamaters[7 + i].DescriptorTable.pDescriptorRanges = &mapRanges[i];
		rootParamaters[7 + i].DescriptorTable.NumDescriptorRanges = 1;
	}
	for (UINT i = 0; i < 3; ++i) {
		rootParamaters[11 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		rootParamaters[11 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParamaters[11 + i].Descriptor.ShaderRegister = 6 + i;
	}
	rootParamaters[14].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	rootParamaters[14].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParamaters[14].Descriptor.ShaderRegister = 0;
	rootParamaters[14].Descriptor.RegisterSpace = 1;
	rootParamaters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParamaters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
	rootParamaters[0].Descriptor.ShaderRegister = 3;
	rootParamaters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParamaters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL; // Mesh-domain graphs read the object's position in the pixel shader
	rootParamaters[1].Descriptor.ShaderRegister = 0;
	rootParamaters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	rootParamaters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL; // graph texture slot 0, also read by a VAT in the vertex stage
	rootParamaters[2].DescriptorTable.pDescriptorRanges = descriptorRange;
	rootParamaters[2].DescriptorTable.NumDescriptorRanges = _countof(descriptorRange);
	rootParamaters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParamaters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParamaters[3].Descriptor.ShaderRegister = 1;
	rootParamaters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParamaters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParamaters[4].Descriptor.ShaderRegister = 1;
	rootParamaters[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParamaters[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL; // a Vertex offset reads the graph time and the camera
	rootParamaters[5].Descriptor.ShaderRegister = 2;
	rootParamaters[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	rootParamaters[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParamaters[6].DescriptorTable.pDescriptorRanges = shadowRange;
	rootParamaters[6].DescriptorTable.NumDescriptorRanges = _countof(shadowRange);

	D3D12_STATIC_SAMPLER_DESC staticSamplers[4] = {};
	staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	staticSamplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	staticSamplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	staticSamplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
	staticSamplers[0].ShaderRegister = 0;
	staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	staticSamplers[1].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
	staticSamplers[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	staticSamplers[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	staticSamplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	staticSamplers[1].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
	staticSamplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	staticSamplers[1].MaxLOD = D3D12_FLOAT32_MAX;
	staticSamplers[1].ShaderRegister = 1; // s1
	staticSamplers[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	// s2: clamped linear, for the Clamp choice of a Mesh-domain graph's Texture Sample
	staticSamplers[2] = staticSamplers[0];
	staticSamplers[2].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	staticSamplers[2].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	staticSamplers[2].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	staticSamplers[2].ShaderRegister = 2;

	// s3: clamped point, for sampling view textures (depth, normals)
	staticSamplers[3] = staticSamplers[2];
	staticSamplers[3].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
	staticSamplers[3].ShaderRegister = 3;

	descriptionRootSignature.pStaticSamplers = staticSamplers;
	descriptionRootSignature.NumStaticSamplers = _countof(staticSamplers);
	descriptionRootSignature.pParameters = rootParamaters;
	descriptionRootSignature.NumParameters = _countof(rootParamaters);
	descriptionRootSignature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

	hr = D3D12SerializeRootSignature(&descriptionRootSignature, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
	if (FAILED(hr) || !signatureBlob)
	{
		if (errorBlob) {
			logger->logOutput(reinterpret_cast<char*>(errorBlob->GetBufferPointer()));
		}
		assert(false);
		return;
	}
	hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(), IID_PPV_ARGS(&rootSignature));
	assert(SUCCEEDED(hr));
}

bool GraphicPipeline::CreatePso(BlendMode mode, const ShaderBlobs& blobs, PsoSet& out)
{
	HRESULT hr;

	// DEPTH STENCIL STATE
	D3D12_DEPTH_STENCIL_DESC depthStencilDesc{};
	depthStencilDesc.DepthEnable = true;
	depthStencilDesc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	// Transparent objects (AlphaBlend / Add) do not write to the depth buffer
	// so they do not occlude objects behind them
	if (mode == BlendMode::AlphaBlend || mode == BlendMode::Add) {
		depthStencilDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
	}
	else {
		depthStencilDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
	}

	// Input Layout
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
	// Vertex tangent (VertexData::tangent): xyz = tangent (+u), w = handedness (+1/-1)
	inputElementDescs[6].SemanticName = "TANGENT";
	inputElementDescs[6].SemanticIndex = 0;
	inputElementDescs[6].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	inputElementDescs[6].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

	D3D12_INPUT_LAYOUT_DESC inputLayoutDesc{};
	inputLayoutDesc.pInputElementDescs = inputElementDescs;
	inputLayoutDesc.NumElements = _countof(inputElementDescs);

	// Rasterizer State
	D3D12_RASTERIZER_DESC rasterizerDesc{};
	rasterizerDesc.CullMode = D3D12_CULL_MODE_BACK;
	rasterizerDesc.FillMode = D3D12_FILL_MODE_SOLID;

	// Shaders (compiled by the caller)
	IDxcBlob* vertexShaderBlob = blobs.vs.Get();
	IDxcBlob* pixelShaderBlob = blobs.ps.Get();
	IDxcBlob* geometryShaderBlob = blobs.gs.Get();
	if (!vertexShaderBlob || !pixelShaderBlob) return false;

	// Build Standard PSO (No GS)
	D3D12_GRAPHICS_PIPELINE_STATE_DESC graphicsPipelineStateDesc{};
	graphicsPipelineStateDesc.pRootSignature = rootSignature.Get();
	graphicsPipelineStateDesc.InputLayout = inputLayoutDesc;
	graphicsPipelineStateDesc.VS = { vertexShaderBlob->GetBufferPointer(), vertexShaderBlob->GetBufferSize() };
	graphicsPipelineStateDesc.PS = { pixelShaderBlob->GetBufferPointer(), pixelShaderBlob->GetBufferSize() };
	graphicsPipelineStateDesc.BlendState = MakeBlendDesc(mode);
	graphicsPipelineStateDesc.RasterizerState = rasterizerDesc;

	graphicsPipelineStateDesc.NumRenderTargets = 1;
	graphicsPipelineStateDesc.RTVFormats[0] = DirectXCommon::kSceneColorFormat;
	graphicsPipelineStateDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

	graphicsPipelineStateDesc.SampleDesc.Count = 1;
	graphicsPipelineStateDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

	graphicsPipelineStateDesc.DepthStencilState = depthStencilDesc;
	graphicsPipelineStateDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

	const auto makeMrtDesc = [](D3D12_GRAPHICS_PIPELINE_STATE_DESC desc, IDxcBlob* psMrtBlob, bool writeGbuffer, bool writeMotion) {
		desc.PS = { psMrtBlob->GetBufferPointer(), psMrtBlob->GetBufferSize() };
		desc.NumRenderTargets = 4;
		desc.RTVFormats[0] = DirectXCommon::kSceneColorFormat;
		desc.RTVFormats[1] = SceneGbuffer::kNormalFormat;
		desc.RTVFormats[2] = SceneGbuffer::kAmbientFormat;
		desc.RTVFormats[3] = SceneGbuffer::kMotionFormat;
		desc.BlendState.IndependentBlendEnable = TRUE;
		desc.BlendState.RenderTarget[1].BlendEnable = FALSE;
		desc.BlendState.RenderTarget[1].RenderTargetWriteMask = writeGbuffer ? D3D12_COLOR_WRITE_ENABLE_ALL : 0;
		desc.BlendState.RenderTarget[2].BlendEnable = FALSE;
		desc.BlendState.RenderTarget[2].RenderTargetWriteMask = writeGbuffer ? D3D12_COLOR_WRITE_ENABLE_ALL : 0;
		desc.BlendState.RenderTarget[3].BlendEnable = FALSE;
		desc.BlendState.RenderTarget[3].RenderTargetWriteMask = writeMotion ? D3D12_COLOR_WRITE_ENABLE_ALL : 0;
		return desc;
	};
	const bool writeGbuffer = (mode == BlendMode::Opaque);
	IDxcBlob* psMrtBlob = blobs.psMrt.Get();

	hr = device->CreateGraphicsPipelineState(&graphicsPipelineStateDesc, IID_PPV_ARGS(&out.standard[static_cast<int>(mode)]));
	if (FAILED(hr)) return false;
	if (psMrtBlob) {
		D3D12_GRAPHICS_PIPELINE_STATE_DESC standardMrtDesc = makeMrtDesc(graphicsPipelineStateDesc, psMrtBlob, writeGbuffer, writeGbuffer);
		hr = device->CreateGraphicsPipelineState(&standardMrtDesc, IID_PPV_ARGS(&out.standardMrt[static_cast<int>(mode)]));
		if (FAILED(hr)) return false;
	}

	// Sprites of the title screen draw directly into the back buffer
	D3D12_GRAPHICS_PIPELINE_STATE_DESC backBufferDesc = graphicsPipelineStateDesc;
	backBufferDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	hr = device->CreateGraphicsPipelineState(&backBufferDesc, IID_PPV_ARGS(&out.backBuffer[static_cast<int>(mode)]));
	if (FAILED(hr)) return false;

	// Build Geometry Shader PSO (Pass-Through)
	if (geometryShaderBlob) {
		D3D12_GRAPHICS_PIPELINE_STATE_DESC gsDesc = graphicsPipelineStateDesc;
		gsDesc.GS = { geometryShaderBlob->GetBufferPointer(), geometryShaderBlob->GetBufferSize() };
		hr = device->CreateGraphicsPipelineState(&gsDesc, IID_PPV_ARGS(&out.gs[static_cast<int>(mode)]));
		if (FAILED(hr)) return false;
		if (psMrtBlob) {
			D3D12_GRAPHICS_PIPELINE_STATE_DESC gsMrtDesc = makeMrtDesc(gsDesc, psMrtBlob, writeGbuffer, writeGbuffer);
			hr = device->CreateGraphicsPipelineState(&gsMrtDesc, IID_PPV_ARGS(&out.gsMrt[static_cast<int>(mode)]));
			if (FAILED(hr)) return false;
		}
	}

	// Build Geometry Shader PSO (Explode Faces Along Normals)
	IDxcBlob* explodeShaderBlob = blobs.explode.Get();
	if (explodeShaderBlob) {
		D3D12_GRAPHICS_PIPELINE_STATE_DESC gsExplodeDesc = graphicsPipelineStateDesc;
		gsExplodeDesc.GS = { explodeShaderBlob->GetBufferPointer(), explodeShaderBlob->GetBufferSize() };
		gsExplodeDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; // Allow seeing both sides of exploded faces
		hr = device->CreateGraphicsPipelineState(&gsExplodeDesc, IID_PPV_ARGS(&out.explode[static_cast<int>(mode)]));
		if (FAILED(hr)) return false;
		if (psMrtBlob) {
			D3D12_GRAPHICS_PIPELINE_STATE_DESC gsExplodeMrtDesc = makeMrtDesc(gsExplodeDesc, psMrtBlob, writeGbuffer, writeGbuffer);
			hr = device->CreateGraphicsPipelineState(&gsExplodeMrtDesc, IID_PPV_ARGS(&out.explodeMrt[static_cast<int>(mode)]));
			if (FAILED(hr)) return false;
		}
	}

	// Outline (inverted hull): opaque, back faces only, depth tested and written like the mesh; writes motion vectors for TAA, never normal/ambient
	if (mode == BlendMode::Opaque && blobs.outlineVs && blobs.outlinePs) {
		D3D12_GRAPHICS_PIPELINE_STATE_DESC outlineDesc = graphicsPipelineStateDesc;
		outlineDesc.VS = { blobs.outlineVs->GetBufferPointer(), blobs.outlineVs->GetBufferSize() };
		outlineDesc.PS = { blobs.outlinePs->GetBufferPointer(), blobs.outlinePs->GetBufferSize() };
		outlineDesc.RasterizerState.CullMode = D3D12_CULL_MODE_FRONT;
		hr = device->CreateGraphicsPipelineState(&outlineDesc, IID_PPV_ARGS(&out.outline));
		if (FAILED(hr)) return false;
		if (blobs.outlinePsMrt) {
			D3D12_GRAPHICS_PIPELINE_STATE_DESC outlineMrtDesc = makeMrtDesc(outlineDesc, blobs.outlinePsMrt.Get(), false, true);
			hr = device->CreateGraphicsPipelineState(&outlineMrtDesc, IID_PPV_ARGS(&out.outlineMrt));
			if (FAILED(hr)) return false;
		}
	}

	if (mode == BlendMode::Opaque && blobs.instancedVs) {
		D3D12_GRAPHICS_PIPELINE_STATE_DESC instancedDesc = graphicsPipelineStateDesc;
		instancedDesc.VS = { blobs.instancedVs->GetBufferPointer(), blobs.instancedVs->GetBufferSize() };
		hr = device->CreateGraphicsPipelineState(&instancedDesc, IID_PPV_ARGS(&out.instanced));
		if (FAILED(hr)) return false;
		if (psMrtBlob) {
			D3D12_GRAPHICS_PIPELINE_STATE_DESC instancedMrtDesc = makeMrtDesc(instancedDesc, psMrtBlob, true, true);
			hr = device->CreateGraphicsPipelineState(&instancedMrtDesc, IID_PPV_ARGS(&out.instancedMrt));
			if (FAILED(hr)) return false;
		}
	}
	return true;
}

void GraphicPipeline::BindInstanced(ID3D12GraphicsCommandList* commandList)
{
	commandList->SetGraphicsRootSignature(rootSignature.Get());
	commandList->SetPipelineState((mrtActive_ && psos_.instancedMrt) ? psos_.instancedMrt.Get() : psos_.instanced.Get());
}

void GraphicPipeline::BindOutline(ID3D12GraphicsCommandList* commandList)
{
	// Same root signature as the mesh pass, so the bound material / transform / bones stay valid
	ID3D12PipelineState* pso = (mrtActive_ && psos_.outlineMrt) ? psos_.outlineMrt.Get() : psos_.outline.Get();
	if (pso) commandList->SetPipelineState(pso);
}
