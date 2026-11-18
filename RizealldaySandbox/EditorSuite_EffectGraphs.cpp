#include "EditorSuiteInternal.h"
#include "GraphDomain.h"
#include "render/GpuParticles.h"
#include "base/GraphicPipeline.h"
#include "base/TextureManager.h"
#include <chrono>
#include <format>
#include <fstream>
#include <sstream>

// Effect node graphs at runtime: material graphs (.vfxmat.json) become particle pixel shaders.
// The graph model and its code generator are pure (NodeGraph.h); this file loads, builds and caches them.

namespace {
	constexpr std::string_view kGuidSuffix = " Guid";
}

void EditorSuite::SetMaterialTexture(GraphNode& node, const std::string& param, const std::string& assetPath)
{
	node.texts[param] = assetPath;
	node.texts[param + std::string(kGuidSuffix)] = assetPath.empty() ? std::string() : AssetDb().GuidForPath(assetPath);
}

void EditorSuite::ResolveGraphTextures(NodeGraph& graph)
{
	for (GraphNode& node : graph.nodes) {
		for (auto& [key, guid] : node.texts) {
			if (guid.empty() || !key.ends_with(kGuidSuffix)) continue;
			const std::string now = AssetDb().PathForGuid(guid);
			if (!now.empty()) node.texts[key.substr(0, key.size() - kGuidSuffix.size())] = now;
		}
	}
}

std::vector<uint32_t> EditorSuite::LoadGraphTextures(const std::vector<std::string>& textures, const char* label, const std::string& assetPath)
{
	std::vector<uint32_t> handles;
	for (const std::string& texture : textures) {
		uint32_t handle = 0; // 0 = the emitter's / object's own texture
		if (!texture.empty()) {
			namespace fs = std::filesystem;
			std::error_code ec;
			const fs::path path = ResolveAssetPath(texture);
			if (fs::exists(path, ec)) handle = TextureManager::GetInstance()->LoadTexture(path.string());
			else LogMessage(std::format("[{}] {}: texture not found: {}", label, assetPath, texture), 1);
		}
		handles.push_back(handle);
	}
	return handles;
}

bool EditorSuite::ReloadGraphFile(EffectMaterialEntry& entry, const std::string& assetPath, const char* label, NodeGraph& graph)
{
	// Files are checked twice a second at most: saving from the graph editor or another program shows up on its own
	const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	if (entry.lastCheck >= 0.0 && now - entry.lastCheck < 0.5) return false;
	entry.lastCheck = now;

	namespace fs = std::filesystem;
	const fs::path file = ResolveAssetPath(assetPath);
	std::error_code ec;
	const fs::file_time_type writeTime = fs::last_write_time(file, ec);
	if (ec) {
		if (entry.ok || entry.errors.empty()) LogMessage(std::format("[{}] Not found: {}", label, assetPath), 2);
		entry = EffectMaterialEntry{};
		entry.lastCheck = now;
		entry.errors = { { 0, "The graph file was not found." } };
		return false;
	}
	if (entry.loaded && writeTime == entry.writeTime) return false;
	entry.loaded = true;
	entry.writeTime = writeTime;
	entry.ok = false;
	entry.key = 0;
	entry.errors.clear();
	entry.textureHandles.clear();
	entry.parameters.clear();

	std::ifstream in(file, std::ios::binary);
	std::stringstream text;
	text << in.rdbuf();
	std::string why;
	if (!NodeGraph::FromJson(text.str(), graph, &why)) {
		entry.errors = { { 0, why } };
		LogMessage(std::format("[{}] {}: {}", label, assetPath, why), 2);
		return false;
	}
	return true;
}

const EffectMaterialEntry* EditorSuite::GetParticleGraph(const std::string& assetPath)
{
	if (assetPath.empty()) return nullptr;
	EffectMaterialEntry& entry = graphCaches_[static_cast<size_t>(GraphKind::Particle)][assetPath];
	const uint64_t before = entry.key;
	NodeGraph graph;
	if (!ReloadGraphFile(entry, assetPath, "Particle Graph", graph)) {
		ReleaseReplacedGraph(before, entry.key, GraphKind::Particle); // a broken or deleted file
		return &entry;
	}
	if (graph.kind != GraphKind::Particle) { // a material file put into a Graph field
		entry.errors = { { 0, "This file is not a particle graph." } };
		ReleaseReplacedGraph(before, entry.key, GraphKind::Particle);
		return &entry;
	}
	const GraphStagesCode code = GenerateGraphStages(graph, NodeLibrary::Effects());
	const GeneratedGraphCode& spawn = code.stages[0];
	const GeneratedGraphCode& update = code.stages[1];
	entry.errors = code.errors;
	if (graph.parameters.size() > GpuParticles::kGraphParameters) {
		entry.errors.push_back({ 0, std::format("A particle graph can have at most {} parameters.", GpuParticles::kGraphParameters) });
	}
	if (entry.errors.empty()) {
		const uint64_t key = std::hash<std::string>{}(spawn.body + "\n// update\n" + update.body) | 1u;
		std::string why;
		if (GpuParticles::GetInstance()->BuildParticleGraph(key, spawn.body, update.body, &why)) {
			entry.ok = true;
			entry.key = key;
			entry.parameters = graph.parameters;
		} else {
			entry.errors = { { 0, "The particle graph does not compile: " + why } };
		}
	}
	for (const GraphError& e : entry.errors) LogMessage("[Particle Graph] " + assetPath + ": " + e.message, 2);
	ReleaseReplacedGraph(before, entry.key, GraphKind::Particle);
	return &entry;
}

std::string EditorSuite::EffectGraphProblem()
{
	for (const GameObject& obj : gameObjects_) {
		const auto check = [&](const char* path, GraphKind kind) -> std::string {
			if (path[0] == '\0') return {};
			const EffectMaterialEntry* entry = GetGraph(kind, path);
			if (entry && entry->ok) return {};
			const std::string why = !entry ? "not found" : entry->errors.empty() ? "did not compile" : entry->errors.front().message;
			return std::format("{} '{}' on '{}': {}", GraphDomainFor(kind).title, path, obj.name, why);
		};
		std::string problem;
		if (const auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent)) {
			problem = check(p->graph, GraphKind::Particle);
			if (problem.empty()) problem = check(p->material, GraphKind::Material);
		}
		if (const auto* t = obj.components.Get<TrailComponent>(kTrailComponent); problem.empty() && t) problem = check(t->material, GraphKind::Material);
		if (const auto* m = obj.components.Get<MeshMaterialComponent>(kMeshMaterialComponent); problem.empty() && m) problem = check(m->graph, GraphKind::Mesh);
		if (!problem.empty()) return problem;
	}
	return {};
}

bool EditorSuite::SetEffectParameter(uint32_t objectId, const std::string& name, const Vector4& value)
{
	const GameObject* obj = FindGameObjectById(objectId);
	const auto* p = obj ? obj->components.Get<GpuParticlesComponent>(kGpuParticlesComponent) : nullptr;
	const EffectMaterialEntry* graph = p && p->graph[0] != '\0' ? GetParticleGraph(p->graph) : nullptr;
	if (!graph) return false;
	bool known = false;
	for (const GraphParameter& parameter : graph->parameters) known |= parameter.name == name;
	if (!known) return false;
	effectParameterOverrides_[objectId][kGpuParticlesComponent][name] = value;
	return true;
}

const std::map<std::string, Vector4>* EditorSuite::GraphParameterOverrides(uint32_t objectId, const char* component) const
{
	const auto object = effectParameterOverrides_.find(objectId);
	if (object == effectParameterOverrides_.end()) return nullptr;
	const auto values = object->second.find(component);
	return values != object->second.end() ? &values->second : nullptr;
}

const EffectMaterialEntry* EditorSuite::GetEffectMaterial(const std::string& assetPath)
{
	if (assetPath.empty()) return nullptr;
	EffectMaterialEntry& entry = graphCaches_[static_cast<size_t>(GraphKind::Material)][assetPath];
	const uint64_t before = entry.key;
	NodeGraph graph;
	if (!ReloadGraphFile(entry, assetPath, "Material", graph)) {
		ReleaseReplacedGraph(before, entry.key, GraphKind::Material);
		return &entry;
	}
	if (graph.kind != GraphKind::Material) { // a particle graph put into a Material field
		entry.errors = { { 0, "This file is not a material graph." } };
		ReleaseReplacedGraph(before, entry.key, GraphKind::Material);
		return &entry;
	}
	std::string why;
	{
		ResolveGraphTextures(graph);
		const GeneratedGraphCode code = GenerateGraphCode(graph, NodeLibrary::Effects(), kDomainMaterial);
		entry.errors = code.errors;
		if (code.ok) {
			// The key is the shader itself: two files with the same graph share one pipeline, an edit makes a new one
			const uint64_t key = std::hash<std::string>{}(code.body) | 1u;
			if (GpuParticles::GetInstance()->BuildMaterial(key, code.body, &why)) {
				entry.ok = true;
				entry.key = key;
				entry.body = code.body;
			} else {
				entry.errors = { { 0, "The material does not compile: " + why } };
			}
			entry.textureHandles = LoadGraphTextures(code.textures, "Material", assetPath);
		}
	}
	for (const GraphError& e : entry.errors) LogMessage("[Material] " + assetPath + ": " + e.message, 2);
	ReleaseReplacedGraph(before, entry.key, GraphKind::Material);
	return &entry;
}

const EffectMaterialEntry* EditorSuite::GetMeshMaterial(const std::string& assetPath)
{
	if (assetPath.empty()) return nullptr;
	EffectMaterialEntry& entry = graphCaches_[static_cast<size_t>(GraphKind::Mesh)][assetPath];
	const uint64_t before = entry.key;
	NodeGraph graph;
	if (!ReloadGraphFile(entry, assetPath, "Mesh Graph", graph)) {
		ReleaseReplacedGraph(before, entry.key, GraphKind::Mesh);
		return &entry;
	}
	if (graph.kind != GraphKind::Mesh) { // a particle material or particle graph put into a Mesh Material
		entry.errors = { { 0, "This file is not a mesh graph." } };
		ReleaseReplacedGraph(before, entry.key, GraphKind::Mesh);
		return &entry;
	}
	ResolveGraphTextures(graph); // a moved texture is found by its GUID
	const GraphStagesCode code = GenerateGraphStages(graph, NodeLibrary::Effects());
	entry.errors = code.errors;
	if (code.ok) {
		entry.textureHandles = LoadGraphTextures(code.stages[0].textures, "Mesh Graph", assetPath);
		// The key is the shader itself: two files with the same graph share one pipeline, an edit makes a new one
		const std::string& body = code.stages[0].body;
		const uint64_t key = std::hash<std::string>{}(body) | 1u;
		GraphicPipeline* pipeline = RizeEngine::GetGraphicPipeline();
		std::string why;
		const auto output = std::find_if(graph.nodes.begin(), graph.nodes.end(), [](const GraphNode& n) { return n.type == "Mesh Output"; });
		const MeshBlend blend = output != graph.nodes.end() ? MeshOutputBlend(*output) : MeshBlend::Opaque;
		const bool castsShadow = !IsTranslucent(blend) || (output != graph.nodes.end() && MeshOutputCastsShadow(*output));
		MeshGraphOptions options;
		options.blend = blend == MeshBlend::AlphaBlend ? BlendMode::AlphaBlend : blend == MeshBlend::Additive ? BlendMode::Add : BlendMode::Opaque;
		options.outlineRunsGraph = blend == MeshBlend::Masked;
		options.shadowRunsGraph = blend == MeshBlend::Masked || (IsTranslucent(blend) && castsShadow);
		if (pipeline && pipeline->BuildMeshGraph(key, body, options, &shadowMap_, &dxc_, &why)) {
			entry.ok = true;
			entry.key = key;
			entry.body = body;
			entry.masked = blend == MeshBlend::Masked;
			entry.blend = blend;
			entry.castsShadow = castsShadow;
		} else {
			entry.errors = { { 0, "The mesh graph does not compile: " + (pipeline ? why : std::string("no object pipeline")) } };
		}
	}
	for (const GraphError& e : entry.errors) LogMessage("[Mesh Graph] " + assetPath + ": " + e.message, 2);
	ReleaseReplacedGraph(before, entry.key, GraphKind::Mesh);
	return &entry;
}

const EffectMaterialEntry* EditorSuite::GetGraph(GraphKind kind, const std::string& assetPath)
{
	switch (kind) {
	case GraphKind::Particle: return GetParticleGraph(assetPath);
	case GraphKind::Mesh: return GetMeshMaterial(assetPath);
	case GraphKind::Material: break;
	}
	return GetEffectMaterial(assetPath);
}

void EditorSuite::ReleaseReplacedGraph(uint64_t oldKey, uint64_t newKey, GraphKind kind)
{
	if (oldKey == 0 || oldKey == newKey) return;
	// Two files with the same graph share one pipeline
	for (const auto& [path, entry] : graphCaches_[static_cast<size_t>(kind)]) {
		if (entry.key == oldKey) return;
	}
	if (kind == GraphKind::Mesh) {
		std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> retired;
		if (GraphicPipeline* pipeline = RizeEngine::GetGraphicPipeline()) pipeline->ReleaseMeshGraph(oldKey, retired);
		for (auto& pso : retired) dxCommon_->DeferRelease(pso); // frames in flight may still draw with it
	} else if (kind == GraphKind::Particle) {
		GpuParticles::GetInstance()->ReleaseParticleGraph(oldKey);
	} else {
		GpuParticles::GetInstance()->ReleaseMaterial(oldKey);
	}
}
