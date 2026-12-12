#pragma once
#include <d3d12.h>
#include <dxcapi.h>
#include <wrl.h>
#include <string>
#include <unordered_map>
#include <vector>
#include "base/BlendMode.h"
#include "base/GeometryShaderMode.h"

class DXCManager;
class ShadowMap;

/// Which shader of a Mesh-domain graph: the object pass, or the shadow / outline passes that only cut its holes
enum class MeshGraphPass { Main, Shadow, Outline };
/// How a Mesh-domain graph draws: its blend, and which passes run the graph to cut its holes
struct MeshGraphOptions {
    BlendMode blend = BlendMode::Opaque; // Opaque (also Masked), AlphaBlend or Add
    bool outlineRunsGraph = false;       // Masked
    bool shadowRunsGraph = false;        // Masked, see-through graphs with a Full shadow, and any Vertex offset
    bool hasShells = false;              // Ticket 23: shell layer extrusion in the vertex stage
    std::string vertexBody;              // the Vertex offset stage; empty = the vertices stay where they are
};

class GraphicPipeline
{
public:
    void Initialize(ID3D12Device* pDevice, DXCManager* dxc);
    void Bind(ID3D12GraphicsCommandList* commandList, BlendMode mode = BlendMode::Opaque, GeometryShaderMode gsMode = GeometryShaderMode::None);
    void Bind(ID3D12GraphicsCommandList* commandList, BlendMode mode, bool useGeometryShader);
    /// Switches Bind/BindInstanced/BindOutline/BindMeshGraph* between 3-RTV MRT (color+normal+ambient) and 1-RTV PSOs.
    void SetMrtActive(bool active) { mrtActive_ = active; }
    bool IsMrtActive() const { return mrtActive_; }
    /// Same shaders for the 8-bit back buffer; Bind() targets the HDR scene format
    void BindForBackBuffer(ID3D12GraphicsCommandList* commandList, BlendMode mode = BlendMode::Opaque);
    ID3D12RootSignature* GetRootSignature() const { return rootSignature.Get(); }
    /// Switches to the outline PSO after a mesh was drawn with Bind() (root arguments stay bound)
    void BindOutline(ID3D12GraphicsCommandList* commandList);
    void BindInstanced(ID3D12GraphicsCommandList* commandList);
    bool HasOutline() const { return psos_.outline != nullptr; }

    /// Shader hot reload: recompiles the Object3d shaders from `shaderDir` and swaps in new PSOs only when every
    /// shader and PSO succeeds (otherwise the old ones stay and `error` says why). Replaced PSOs go to `retired`
    /// for the caller to DeferRelease, because frames in flight may still use them.
    bool Reload(DXCManager* dxc, const std::wstring& shaderDir, std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired, std::string* error);

    // Mesh-domain Material Graphs: the object pixel shader with a generated surface function, one PSO per `key`
    // (the hash of the generated code, so two files with the same graph share one)
    static std::string MeshGraphShaderSource(const std::string& surfaceBody, MeshGraphPass pass = MeshGraphPass::Main, bool mrt = false);
    /// One of the object vertex shaders (`shaderFile`) with the graph's Vertex offset function after it
    static std::string MeshGraphVertexSource(const std::string& vertexBody, const char* shaderFile);
    /// The outline and the shadow (built through `shadowMap`) run the graph when `options` say so, to get the same holes
    bool BuildMeshGraph(uint64_t key, const std::string& surfaceBody, const MeshGraphOptions& options, const ShadowMap* shadowMap, DXCManager* dxc, std::string* error);
    bool HasMeshGraph(uint64_t key) const { return meshGraphs_.count(key) > 0; }
    /// Replaced or dropped graphs go to `retired` for the caller to DeferRelease
    void ReleaseMeshGraph(uint64_t key, std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired);
    /// Every graph (after a shader reload they are built from the new object shader)
    void ReleaseAllMeshGraphs(std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired);
    /// Binds the graph's PSO instead of Bind(); false when `key` is not built
    bool BindMeshGraph(ID3D12GraphicsCommandList* commandList, uint64_t key);
    bool BindMeshGraphInstanced(ID3D12GraphicsCommandList* commandList, uint64_t key);
    /// After a mesh was drawn with BindMeshGraph; false = the graph keeps the plain outline (it cuts no holes)
    bool BindMeshGraphOutline(ID3D12GraphicsCommandList* commandList, uint64_t key);
    /// The shadow caster PSO of a graph that cuts holes; nullptr = cast with the plain shadow PSO
    ID3D12PipelineState* MeshGraphShadowPso(uint64_t key) const;

private:
    struct ShaderBlobs {
        Microsoft::WRL::ComPtr<IDxcBlob> vs, ps, psMrt, gs, explode, outlineVs, outlinePs, outlinePsMrt, instancedVs;
    };
    struct PsoSet {
        Microsoft::WRL::ComPtr<ID3D12PipelineState> standard[static_cast<int>(BlendMode::Count)];
        Microsoft::WRL::ComPtr<ID3D12PipelineState> standardMrt[static_cast<int>(BlendMode::Count)];
        Microsoft::WRL::ComPtr<ID3D12PipelineState> backBuffer[static_cast<int>(BlendMode::Count)];
        Microsoft::WRL::ComPtr<ID3D12PipelineState> gs[static_cast<int>(BlendMode::Count)];
        Microsoft::WRL::ComPtr<ID3D12PipelineState> gsMrt[static_cast<int>(BlendMode::Count)];
        Microsoft::WRL::ComPtr<ID3D12PipelineState> explode[static_cast<int>(BlendMode::Count)];
        Microsoft::WRL::ComPtr<ID3D12PipelineState> explodeMrt[static_cast<int>(BlendMode::Count)];
        Microsoft::WRL::ComPtr<ID3D12PipelineState> outline;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> outlineMrt;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> instanced; // opaque only
        Microsoft::WRL::ComPtr<ID3D12PipelineState> instancedMrt; // opaque only, 3-RTV MRT
    };

    void CreateRootSignature();
    bool CreatePso(BlendMode mode, const ShaderBlobs& blobs, PsoSet& out);
    D3D12_BLEND_DESC MakeBlendDesc(BlendMode mode);

    ID3D12Device* device = nullptr;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature;
    PsoSet psos_;
    ShaderBlobs blobs_; // the object shaders the graph PSOs pair with (their pixel shader is replaced)
    bool mrtActive_ = false;
    struct MeshGraphPsos {
        Microsoft::WRL::ComPtr<ID3D12PipelineState> main, mainMrt, instanced, instancedMrt, shadow, outline, outlineMrt;
    };
    std::unordered_map<uint64_t, MeshGraphPsos> meshGraphs_;
};
