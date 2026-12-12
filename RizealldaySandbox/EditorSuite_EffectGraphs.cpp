#include "EditorSuiteInternal.h"
#include "GraphDomain.h"
#include "render/GpuParticles.h"
#include "base/GraphicPipeline.h"
#include "VatBounds.h"
#include "base/TextureManager.h"
#include <chrono>
#include <format>
#include <fstream>
#include <sstream>

// Effect node graphs at runtime: material graphs (.vfxmat.json) become particle pixel shaders.
// The graph model and its code generator are pure (NodeGraph.h); this file loads, builds and caches them.

namespace {
	constexpr std::string_view kGuidSuffix = " Guid";

	/// A failed GPU compile: errors in a Custom Code node go to that node, anything else to the whole graph
	std::vector<GraphError> CompileErrors(const char* what, const std::string& why)
	{
		std::vector<GraphError> errors = GraphErrorsFromCompiler(why);
		if (errors.empty()) errors.push_back({ 0, what + why });
		return errors;
	}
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
	for (const std::string& slot : textures) {
		uint32_t handle = 0; // 0 = the emitter's / object's own texture
		const bool data = slot.starts_with(kDataTexturePrefix); // a VAT: linear, full precision
		const std::string texture = data ? slot.substr(std::string_view(kDataTexturePrefix).size()) : slot;
		if (!texture.empty()) {
			namespace fs = std::filesystem;
			std::error_code ec;
			const fs::path path = ResolveAssetPath(texture);
			if (!fs::exists(path, ec)) LogMessage(std::format("[{}] {}: texture not found: {}", label, assetPath, texture), 1);
			else handle = data ? TextureManager::GetInstance()->LoadDataTexture(path.string()) : TextureManager::GetInstance()->LoadTexture(path.string());
		}
		handles.push_back(handle);
	}
	return handles;
}

std::vector<GraphError> EditorSuite::ResolveVatBounds(NodeGraph& graph)
{
	std::vector<GraphError> problems;
	for (GraphNode& node : graph.nodes) {
		if (node.type != "VAT Sample") continue;
		const auto file = node.texts.find("Bounds File");
		if (file == node.texts.end() || file->second.empty()) continue; // the node itself asks for one
		std::ifstream in(ResolveAssetPath(file->second), std::ios::binary);
		std::stringstream text;
		text << in.rdbuf();
		VatBounds bounds;
		std::string why;
		if (!in || !ParseVatBounds(text.str(), bounds, &why)) {
			problems.push_back({ node.id, !in ? std::format("The VAT bounds file was not found: {}", file->second) : why });
			continue;
		}
		node.values["Vertex Count"] = { static_cast<float>(bounds.vertexCount), 0.0f, 0.0f, 0.0f };
		node.values["Frames"] = { static_cast<float>(bounds.frames), 0.0f, 0.0f, 0.0f };
		node.values["FPS"] = { bounds.fps, 0.0f, 0.0f, 0.0f };
		node.values["Bounds Min"] = { bounds.min.x, bounds.min.y, bounds.min.z, 0.0f };
		node.values["Bounds Max"] = { bounds.max.x, bounds.max.y, bounds.max.z, 0.0f };
	}
	return problems;
}

std::string EditorSuite::GraphShaderPreamble(const NodeGraph& graph, EffectMaterialEntry& entry)
{
	// The functions of the shader files the graph calls, read now; their write times tell when to rebuild
	namespace fs = std::filesystem;
	std::vector<std::pair<std::string, std::string>> files;
	for (const std::string& path : GraphShaderFiles(graph)) {
		const fs::path file = ResolveAssetPath(path);
		std::error_code ec;
		entry.shaderFiles.emplace_back(path, fs::last_write_time(file, ec));
		std::ifstream in(file, std::ios::binary);
		if (!in) {
			entry.errors.push_back({ 0, "Shader file not found: " + path });
			continue;
		}
		std::stringstream text;
		text << in.rdbuf();
		std::string content = text.str();
		if (content.starts_with("\xEF\xBB\xBF")) content.erase(0, 3); // a BOM is not HLSL
		files.emplace_back(path, std::move(content));
	}
	return FormatGraphPreamble(files);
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
	const bool shaderFileChanged = std::any_of(entry.shaderFiles.begin(), entry.shaderFiles.end(), [&](const auto& shaderFile) {
		std::error_code fileEc;
		return fs::last_write_time(ResolveAssetPath(shaderFile.first), fileEc) != shaderFile.second;
	});
	if (entry.loaded && writeTime == entry.writeTime && !shaderFileChanged) return false;
	entry.loaded = true;
	entry.shaderFiles.clear();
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
	ResolveGraphTextures(graph); // a moved texture is found by its GUID
	const GraphStagesCode code = GenerateGraphStages(graph, NodeLibrary::Effects());
	const GeneratedGraphCode& spawn = code.stages[0];
	const GeneratedGraphCode& update = code.stages[1];
	entry.errors = code.errors;
	if (graph.parameters.size() > GpuParticles::kGraphParameters) {
		entry.errors.push_back({ 0, std::format("A particle graph can have at most {} parameters.", GpuParticles::kGraphParameters) });
	}
	const std::string spawnCode = GraphShaderPreamble(graph, entry) + spawn.body;
	if (entry.errors.empty()) {
		const uint64_t key = std::hash<std::string>{}(spawnCode + "\n// update\n" + update.body) | 1u;
		std::string why;
		if (GpuParticles::GetInstance()->BuildParticleGraph(key, spawnCode, update.body, &why)) {
			entry.ok = true;
			entry.key = key;
			entry.parameters = graph.parameters;
		} else {
			entry.errors = CompileErrors("The particle graph does not compile: ", why);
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
		if (const auto* c = obj.components.Get<ScreenEffectComponent>(kScreenEffectComponent); problem.empty() && c && std::string_view(c->effect).ends_with(".vfxscreen.json")) {
			problem = check(c->effect, GraphKind::Screen);
		}
		if (!problem.empty()) return problem;
	}
	return {};
}

bool EditorSuite::SetEffectParameter(uint32_t objectId, const std::string& name, const Vector4& value)
{
	// The GPU Particles graph, the Mesh Material graph and the Screen Effect of the object, whichever has a parameter of this name
	const GameObject* obj = FindGameObjectById(objectId);
	if (!obj) return false;
	const auto has = [&](const EffectMaterialEntry* graph) {
		if (!graph) return false;
		for (const GraphParameter& parameter : graph->parameters) {
			if (parameter.name == name) return true;
		}
		return false;
	};
	bool set = false;
	if (const auto* p = obj->components.Get<GpuParticlesComponent>(kGpuParticlesComponent); p && p->graph[0] != '\0' && has(GetParticleGraph(p->graph))) {
		effectParameterOverrides_[objectId][kGpuParticlesComponent][name] = value;
		set = true;
	}
	if (const auto* m = obj->components.Get<MeshMaterialComponent>(kMeshMaterialComponent); m && m->graph[0] != '\0' && has(GetMeshMaterial(m->graph))) {
		effectParameterOverrides_[objectId][kMeshMaterialComponent][name] = value;
		set = true;
	}
	if (const auto* c = obj->components.Get<ScreenEffectComponent>(kScreenEffectComponent); c && c->effect[0] != '\0') {
		const std::string_view file = c->effect;
		bool known = false; // a graph's parameter, or gParams[i] of a shader file
		if (file.ends_with(".vfxscreen.json")) known = has(GetScreenGraph(c->effect));
		for (size_t i = 0; !file.ends_with(".vfxscreen.json") && i < kMaxGraphParameters; ++i) known = known || name == ScreenShaderParameterName(i);
		if (known) {
			effectParameterOverrides_[objectId][kScreenEffectComponent][name] = value;
			set = true;
		}
	}
	return set;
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
		const std::string body = GraphShaderPreamble(graph, entry) + code.body; // with the functions of its shader files
		if (code.ok && entry.errors.empty()) {
			// The key is the shader itself: two files with the same graph share one pipeline, an edit makes a new one
			const uint64_t key = std::hash<std::string>{}(body) | 1u;
			if (GpuParticles::GetInstance()->BuildMaterial(key, body, &why)) {
				entry.ok = true;
				entry.key = key;
				entry.body = body;
			} else {
				entry.errors = CompileErrors("The material does not compile: ", why);
			}
			entry.textureHandles = LoadGraphTextures(code.textures, "Material", assetPath);
		}
	}
	for (const GraphError& e : entry.errors) LogMessage("[Material] " + assetPath + ": " + e.message, 2);
	ReleaseReplacedGraph(before, entry.key, GraphKind::Material);
	return &entry;
}

const EffectMaterialEntry* EditorSuite::GetScreenGraph(const std::string& assetPath)
{
	if (assetPath.empty()) return nullptr;
	EffectMaterialEntry& entry = graphCaches_[static_cast<size_t>(GraphKind::Screen)][assetPath];
	NodeGraph graph;
	if (!ReloadGraphFile(entry, assetPath, "Screen Effect", graph)) return &entry;
	if (graph.kind != GraphKind::Screen) {
		entry.errors = { { 0, "This file is not a screen graph." } };
		return &entry;
	}
	entry.parameters = graph.parameters; // parameter i = gParams[i]
	ResolveGraphTextures(graph);
	const GeneratedGraphCode code = GenerateGraphCode(graph, NodeLibrary::Effects(), kDomainScreen);
	entry.errors = code.errors;
	if (code.ok && entry.errors.empty()) {
		const std::string source = PostProcess::ScreenGraphShaderSource(GraphShaderPreamble(graph, entry) + code.body);
		std::string why;
		if (dxc_.TryCompileShaderSource(source, L"ScreenGraph.PS.hlsl", L"ps_6_0", &why)) {
			const auto value = [&](const char* name, float fallback) {
				for (const GraphNode& n : graph.nodes) {
					if (n.type != "Screen Output") continue;
					const auto it = n.values.find(name);
					return it != n.values.end() ? it->second.x : fallback;
				}
				return fallback;
			};
			entry.screenPasses = std::clamp(static_cast<int>(std::lround(value("Passes", 1.0f))), 1, PostProcess::kMaxEffectRepeats);
			entry.screenAfterToneMapping = value("Stage", 0.0f) >= 0.5f;
			entry.readsNormals = code.readsNormals;
			entry.readsHistory = code.readsHistory;
			entry.textureHandles = LoadGraphTextures(code.textures, "Screen Effect", assetPath);
			// Passes, stage and textures are not in the shader text: they still make a new version (slots apply it again)
			std::string version = source + std::format("\n// passes {} stage {}", entry.screenPasses, entry.screenAfterToneMapping ? 1 : 0);
			for (const std::string& texture : code.textures) version += "\n// " + texture;
			entry.ok = true;
			entry.key = std::hash<std::string>{}(version) | 1u;
			entry.body = source;
		} else {
			entry.errors = CompileErrors("The screen graph does not compile: ", why);
		}
	}
	for (const GraphError& e : entry.errors) LogMessage("[Screen Effect] " + assetPath + ": " + e.message, 2);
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
	const std::vector<GraphError> vatProblems = ResolveVatBounds(graph);
	const GraphStagesCode code = GenerateGraphStages(graph, NodeLibrary::Effects());
	entry.errors = code.errors;
	entry.errors.insert(entry.errors.end(), vatProblems.begin(), vatProblems.end());
	if (graph.parameters.size() > kMaxGraphParameters) {
		entry.errors.push_back({ 0, std::format("A mesh graph can have at most {} parameters.", kMaxGraphParameters) });
	}
	const std::string preamble = GraphShaderPreamble(graph, entry);
	if (entry.errors.empty() && code.ok) {
		entry.parameters = graph.parameters;
		entry.textureHandles = LoadGraphTextures(code.stages.back().textures, "Mesh Graph", assetPath); // the vertex stage adds the VAT slots
		// The key is the shader itself: two files with the same graph share one pipeline, an edit makes a new one
		const std::string body = preamble + code.stages[0].body;
		const auto outputNode = std::find_if(graph.nodes.begin(), graph.nodes.end(), [](const GraphNode& n) { return n.type == "Mesh Output"; });
		int rawShells = 0;
		float shellLength = 0.08f;
		bool shellShadows = false;
		if (outputNode != graph.nodes.end()) {
			if (const auto it = outputNode->values.find("Shells"); it != outputNode->values.end()) {
				rawShells = std::clamp(static_cast<int>(std::lround(it->second.x)), 0, 16);
			}
			if (const auto it = outputNode->values.find("Shell Length"); it != outputNode->values.end()) {
				shellLength = (std::max)(it->second.x, 0.0f);
			}
			if (const auto it = outputNode->values.find("Shell Shadows"); it != outputNode->values.end()) {
				shellShadows = it->second.x >= 0.5f;
			}
		}
		const int shellInstances = (rawShells <= 0) ? 0 : (rawShells == 1 ? 2 : rawShells);
		const bool moves = outputNode != graph.nodes.end() &&
			(graph.LinkInto(outputNode->id, "Vertex Offset") != nullptr || graph.LinkInto(outputNode->id, "Vertex Normal") != nullptr);
		const std::string vertexBody = moves && code.stages.size() > 1 ? preamble + code.stages[1].body : std::string();
		const uint64_t key = std::hash<std::string>{}(body + "\n// vertex\n" + vertexBody + (shellInstances > 0 ? "\n// shells" : "")) | 1u;
		GraphicPipeline* pipeline = RizeEngine::GetGraphicPipeline();
		std::string why;
		const auto output = std::find_if(graph.nodes.begin(), graph.nodes.end(), [](const GraphNode& n) { return n.type == "Mesh Output"; });
		const MeshBlend blend = output != graph.nodes.end() ? MeshOutputBlend(*output) : MeshBlend::Opaque;
		const bool castsShadow = !IsTranslucent(blend) || (output != graph.nodes.end() && MeshOutputCastsShadow(*output));
		MeshGraphOptions options;
		options.blend = blend == MeshBlend::AlphaBlend ? BlendMode::AlphaBlend : blend == MeshBlend::Additive ? BlendMode::Add : BlendMode::Opaque;
		options.outlineRunsGraph = blend == MeshBlend::Masked;
		options.shadowRunsGraph = blend == MeshBlend::Masked || (IsTranslucent(blend) && castsShadow) || ((moves || (shellInstances > 0 && shellShadows)) && castsShadow);
		options.hasShells = shellInstances > 0;
		options.vertexBody = vertexBody;
		if (pipeline && pipeline->BuildMeshGraph(key, body, options, &shadowMap_, &dxc_, &why)) {
			entry.ok = true;
			entry.key = key;
			entry.body = body;
			entry.masked = blend == MeshBlend::Masked;
			entry.blend = blend;
			entry.castsShadow = castsShadow;
			entry.readsScene = code.stages[0].readsScene;
			entry.usesObjectRandom = code.stages[0].usesObjectRandom || (code.stages.size() > 1 && code.stages[1].usesObjectRandom);
			entry.usesSubsurface = false;
			entry.subsurfaceColor = { 1.0f, 0.35f, 0.2f };
			entry.shellLayers = shellInstances;
			entry.shellLength = shellLength;
			entry.shellShadows = shellShadows;
			if (outputNode != graph.nodes.end()) {
				const auto sssIt = outputNode->values.find("Subsurface");
				entry.usesSubsurface = (sssIt != outputNode->values.end() && sssIt->second.x >= 0.5f);
				const auto colIt = outputNode->values.find("Subsurface Color");
				if (colIt != outputNode->values.end()) {
					entry.subsurfaceColor = { colIt->second.x, colIt->second.y, colIt->second.z };
				}
			}
			const auto bounds = moves ? outputNode->values.find("Offset Bounds") : outputNode->values.end();
			entry.offsetBounds = !moves ? 0.0f : (bounds != outputNode->values.end() ? (std::max)(bounds->second.x, 0.0f) : 1.0f);
			if (shellInstances > 0) entry.offsetBounds += shellLength;
			entry.vatDuration = 0.0f;
			for (const GraphNode& n : graph.nodes) {
				const auto frames = n.values.find("Frames");
				const auto fps = n.values.find("FPS");
				if (n.type == "VAT Sample" && frames != n.values.end() && fps != n.values.end() && fps->second.x > 0.0f) {
					entry.vatDuration = frames->second.x / fps->second.x;
					// Offset Bounds: a VAT never moves farther than its own bounds
					const Vector4 lo = n.values.at("Bounds Min"), hi = n.values.at("Bounds Max");
					const float reach = (std::max)({ std::abs(lo.x), std::abs(lo.y), std::abs(lo.z), std::abs(hi.x), std::abs(hi.y), std::abs(hi.z) });
					entry.offsetBounds = (std::max)(entry.offsetBounds, reach);
				}
			}
		} else {
			entry.errors = CompileErrors("The mesh graph does not compile: ", pipeline ? why : std::string("no object pipeline"));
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
	case GraphKind::Screen: return GetScreenGraph(assetPath);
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
	} else if (kind == GraphKind::Screen) {
		// shortcut: screen graphs are only compiled so far (no pipeline of their own until the scene stack uses them)
	} else {
		GpuParticles::GetInstance()->ReleaseMaterial(oldKey);
	}
}
