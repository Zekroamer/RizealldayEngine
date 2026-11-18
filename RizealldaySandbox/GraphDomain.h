#pragma once
#include "NodeGraph.h"
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Graph domains (pure): everything that differs between a material graph and a particle graph, in one table.
// The graph window, the graph caches, the Project panel and the scene problem scan ask this table instead of
// testing the kind themselves, so a new kind of graph is one more entry here.

/// One generated shader stage of a graph: the nodes of `nodeDomain` that reach `outputNode`
struct GraphStage {
	uint32_t nodeDomain = kDomainMaterial;
	const char* outputNode = "";
	bool optional = false; // generated only when the graph has its output node
};

struct GraphDomainInfo {
	GraphKind kind = GraphKind::Material;
	const char* extension = "";     // file name ending, e.g. ".vfxmat.json"
	const char* title = "";         // window title and problem prefix, e.g. "Material Graph"
	const char* logLabel = "";      // Console prefix, e.g. "Material"
	const char* newFileName = "";   // name of a new file when none is given
	const char* projectTag = "";    // Project panel badge, e.g. "[MAT]"
	const char* description = "";   // one sentence for the graph window's start page
	std::vector<GraphStage> stages;
	std::vector<const char*> templates;
	NodeGraph (*makeTemplate)(const std::string& name) = nullptr;

	/// Every node domain of its stages: what the palette and the add-node menu offer
	uint32_t NodeDomains() const;
};

/// Every graph domain, in the order the start page lists them
std::span<const GraphDomainInfo> GraphDomains();
const GraphDomainInfo& GraphDomainFor(GraphKind kind);
/// The domain whose extension `assetPath` ends with; nullptr for any other file
const GraphDomainInfo* GraphDomainForFile(std::string_view assetPath);

/// The code of every stage `graph` has (an optional stage without its output node is skipped and stays ok),
/// in the domain's stage order, plus their errors merged without repeats
struct GraphStagesCode {
	std::vector<GeneratedGraphCode> stages;
	std::vector<GraphError> errors;
	bool ok = false;
};
GraphStagesCode GenerateGraphStages(const NodeGraph& graph, const NodeLibrary& library);
