#include "GraphDomain.h"
#include "GraphEditorModel.h"
#include <algorithm>
#include <iterator>

uint32_t GraphDomainInfo::NodeDomains() const
{
	uint32_t domains = 0;
	for (const GraphStage& stage : stages) domains |= stage.nodeDomain;
	return domains;
}

std::span<const GraphDomainInfo> GraphDomains()
{
	static const GraphDomainInfo domains[] = {
		{
			GraphKind::Material, ".vfxmat.json", "Material Graph", "Material", "New Material", "[MAT]",
			"A material decides the colour and opacity of every pixel of a particle. Start from a template or open one.",
			{ { kDomainMaterial, "Material Output", false } },
			std::vector<const char*>(std::begin(kMaterialTemplates), std::end(kMaterialTemplates)),
			&MakeMaterialTemplate,
		},
		{
			GraphKind::Particle, ".vfxparticle.json", "Particle Graph", "Particle Graph", "New Particle Graph", "[PFX]",
			"A particle graph decides how particles start and move: where they appear, forces, size and colour over their life.",
			// Update is optional: without an Update Output particles keep flying as they were born
			{ { kDomainParticleSpawn, "Spawn Output", false }, { kDomainParticleUpdate, "Update Output", true } },
			std::vector<const char*>(std::begin(kParticleTemplates), std::end(kParticleTemplates)),
			&MakeParticleTemplate,
		},
		{
			GraphKind::Mesh, ".vfxmesh.json", "Mesh Graph", "Mesh Graph", "New Mesh Material", "[MSH]",
			"A mesh graph decides the surface of a 3D object (its Mesh Material): colour and glow. Lights, shadows and fog still apply.",
			// The vertex stage generates only what reaches Vertex Offset
			{ { kDomainMesh, "Mesh Output", false }, { kDomainMeshVertex, "Mesh Output", false } },
			std::vector<const char*>(std::begin(kMeshTemplates), std::end(kMeshTemplates)),
			&MakeMeshTemplate,
		},
		{
			GraphKind::Screen, ".vfxscreen.json", "Screen Graph", "Screen Effect", "New Screen Effect", "[SCR]",
			"A screen graph changes the whole picture after the scene is drawn: blur, colour, outlines, distortion.",
			{ { kDomainScreen, "Screen Output", false } },
			std::vector<const char*>(std::begin(kScreenTemplates), std::end(kScreenTemplates)),
			&MakeScreenTemplate,
		},
	};
	return domains;
}

const GraphDomainInfo& GraphDomainFor(GraphKind kind)
{
	for (const GraphDomainInfo& d : GraphDomains()) {
		if (d.kind == kind) return d;
	}
	return GraphDomains().front();
}

const GraphDomainInfo* GraphDomainForFile(std::string_view assetPath)
{
	for (const GraphDomainInfo& d : GraphDomains()) {
		if (assetPath.ends_with(d.extension)) return &d;
	}
	return nullptr;
}

GraphStagesCode GenerateGraphStages(const NodeGraph& graph, const NodeLibrary& library)
{
	GraphStagesCode result;
	for (const GraphStage& stage : GraphDomainFor(graph.kind).stages) {
		const bool present = std::any_of(graph.nodes.begin(), graph.nodes.end(), [&](const GraphNode& n) { return n.type == stage.outputNode; });
		if (stage.optional && !present) {
			result.stages.push_back(GeneratedGraphCode{ true });
			continue;
		}
		// A mesh graph's vertex stage shares the texture slots of its pixel stage (one set of bound textures)
		const bool sharesTextures = stage.nodeDomain == kDomainMeshVertex && !result.stages.empty();
		GeneratedGraphCode code = GenerateGraphCode(graph, library, stage.nodeDomain, sharesTextures ? &result.stages.front().textures : nullptr);
		for (const GraphError& e : code.errors) {
			// A node used by two stages reports its problem once
			const bool seen = std::any_of(result.errors.begin(), result.errors.end(), [&](const GraphError& o) { return o.nodeId == e.nodeId && o.message == e.message; });
			if (!seen) result.errors.push_back(e);
		}
		result.stages.push_back(std::move(code));
	}
	result.ok = result.errors.empty() && std::all_of(result.stages.begin(), result.stages.end(), [](const GeneratedGraphCode& c) { return c.ok; });
	return result;
}
