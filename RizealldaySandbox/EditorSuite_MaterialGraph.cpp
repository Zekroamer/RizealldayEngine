#include "EditorSuiteInternal.h"
#include "GraphEditorModel.h"
#include "GraphDomain.h"
#include "CurveKeyEditor.h"
#include <fstream>
#include <sstream>

// Material Graph window: palette (left), canvas (middle), details (right). Every change is saved at once,
// so particles using the material update in the Scene view while it is edited. The editing rules live in
// GraphEditorModel (tested); this file draws them and turns mouse and keys into model calls.

// ---------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------
namespace {
	/// Writes `graph` as a new file in <project>/Assets/Effects without overwriting ("Fire 1" when "Fire" exists)
	std::string WriteNewGraphFile(const std::filesystem::path& projectRoot, const std::string& name, const char* fallbackName, const char* extension, const NodeGraph& graph)
	{
		namespace fs = std::filesystem;
		if (projectRoot.empty()) return {};
		const fs::path dir = projectRoot / "Assets" / "Effects";
		std::error_code ec;
		fs::create_directories(dir, ec);
		std::string base = name.empty() ? std::string(fallbackName) : name;
		for (char& c : base) {
			if (std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos) c = '_';
		}
		std::string file = base + extension;
		for (int i = 1; fs::exists(dir / fs::path(file), ec); ++i) file = base + " " + std::to_string(i) + extension;
		if (!EditorSuiteDetail::WriteFileAtomic(dir / fs::path(file), graph.ToJson())) return {};
		return "Assets/Effects/" + file;
	}

}
#ifdef USE_IMGUI
using EditorSuiteDetail::DrawGraphParameterValue;
#endif

std::string EditorSuite::CreateGraphFile(GraphKind kind, const std::string& name, const std::string& templateName)
{
	const GraphDomainInfo& domain = GraphDomainFor(kind);
	const std::string path = WriteNewGraphFile(currentProjectRoot_, name, domain.newFileName, domain.extension, domain.makeTemplate(templateName));
	if (!path.empty()) AssetDb().Refresh();
	return path;
}

std::string EditorSuite::CreateEffectMaterial(const std::string& name, const std::string& templateName)
{
	return CreateGraphFile(GraphKind::Material, name, templateName);
}

std::string EditorSuite::CreateParticleGraph(const std::string& name, const std::string& templateName)
{
	return CreateGraphFile(GraphKind::Particle, name, templateName);
}

void EditorSuite::DrawGraphParameterRows(char* text, size_t capacity, const std::vector<GraphParameter>& parameters, const char* tooltip)
{
#ifdef USE_IMGUI
	// One row per parameter: this object's value (the graph's default until changed)
	std::map<std::string, Vector4> values = ParseEffectParameterValues(text);
	for (const GraphParameter& parameter : parameters) {
		const auto own = values.find(parameter.name);
		const bool hasOwn = own != values.end();
		Vector4 v = hasOwn ? own->second : parameter.value;
		const std::string label = parameter.name + "##param";
		const bool changed = DrawGraphParameterValue(label.c_str(), parameter.type, v);
		ImGui::SetItemTooltip("%s", tooltip);
		const bool editDone = ImGui::IsItemDeactivatedAfterEdit();
		bool reset = false;
		if (hasOwn) {
			ImGui::SameLine();
			ImGui::PushID(parameter.name.c_str());
			reset = ImGui::SmallButton(TrId("Reset")); // back to the graph's default
			ImGui::PopID();
		}
		if (reset) values.erase(parameter.name);
		else if (changed) values[parameter.name] = v;
		if (reset || changed) {
			strncpy_s(text, capacity, FormatEffectParameterValues(values).c_str(), _TRUNCATE);
			isSceneDirty_ = true;
		}
		if (reset || editDone) PushUndoSnapshot();
	}
#else
	(void)text;
	(void)capacity;
	(void)parameters;
	(void)tooltip;
#endif
}

void EditorSuite::DrawParticleGraphRows(GameObject& obj, GpuParticlesComponent& p)
{
#ifdef USE_IMGUI
	ImGui::PushID("ParticleGraphRows");
	if (p.graph[0] != '\0') {
		if (ImGui::Button(TrId("Edit Graph"))) OpenMaterialGraph(p.graph);
		ImGui::SetItemTooltip("%s", Tr("Opens this particle graph in the graph window"));
		const EffectMaterialEntry* entry = GetParticleGraph(p.graph);
		if (entry && !entry->ok) {
			ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", Tr("Particle graph has problems"));
			if (!entry->errors.empty()) ImGui::SetItemTooltip("%s", entry->errors.front().message.c_str());
		} else if (entry) {
			ImGui::TextDisabled("%s", Tr("Graph decides life, speed, shape, forces, size and colour"));
			DrawGraphParameterRows(p.parameters, sizeof(p.parameters), entry->parameters, Tr("A parameter of the particle graph. Scripts: SetEffectParameter(name, value)."));
		}
	}
	ImGui::SetNextItemWidth(170.0f);
	if (ImGui::BeginCombo(TrId("##NewParticleGraph"), Tr("New Particle Graph..."))) {
		for (const char* t : kParticleTemplates) {
			if (!ImGui::Selectable(Tr(t))) continue;
			const std::string path = CreateParticleGraph(obj.name, t);
			if (path.empty()) continue;
			strncpy_s(p.graph, path.c_str(), _TRUNCATE);
			p.parameters[0] = '\0';
			isSceneDirty_ = true;
			PushUndoSnapshot();
		}
		ImGui::EndCombo();
	}
	ImGui::SetItemTooltip("%s", Tr("Makes a particle graph from a template and gives it to this emitter"));
	ImGui::PopID();
#else
	(void)obj;
	(void)p;
#endif
}

bool EditorSuite::OpenMaterialGraph(const std::string& assetPath)
{
	FlushMaterialGraph(); // the file open until now keeps its last edit
	studioGraphHidden_ = false; // a graph that gets opened comes to the front
	if (materialEditor_.dirty && !materialEditorPath_.empty()) {
		LogMessage("[Material] " + materialEditorPath_ + " has edits that could not be saved: make the file writable first", 2);
		return false;
	}
	if (!LoadMaterialGraphFile(assetPath)) return false;
	materialSaveFailed_ = false;
	materialGraphFit_ = true;
	materialLink_ = {};
	showMaterialGraph_ = true;
	return true;
}

bool EditorSuite::LoadMaterialGraphFile(const std::string& assetPath)
{
	const std::filesystem::path file = ResolveAssetPath(assetPath);
	std::ifstream in(file, std::ios::binary);
	if (!in) return false;
	const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	NodeGraph graph;
	std::string why;
	if (!NodeGraph::FromJson(text, graph, &why)) {
		LogMessage("[Material] " + assetPath + ": " + why, 2);
		return false;
	}
	ResolveGraphTextures(graph);
	materialEditor_.Reset(graph);
	materialEditorPath_ = assetPath;
	RecordAssetFile(materialEditorRecord_, file, &text);
	return true;
}

bool EditorSuite::SaveMaterialGraph()
{
	if (materialEditorPath_.empty()) return false;
	const std::filesystem::path file = ResolveAssetPath(materialEditorPath_);
	const std::string json = materialEditor_.graph.ToJson();
	const std::string path = materialEditorPath_;
	if (KeepPulledVersion(materialEditorRecord_, file, json, "Material", path, [&] { LoadMaterialGraphFile(path); })) {
		materialSaveFailed_ = false;
		return true; // the window shows the pulled version, nothing is left to save
	}
	if (!WriteProjectFile(file, json)) {
		// Kept unsaved and tried again while the window is open; the window shows "Not saved"
		if (!materialSaveFailed_) LogMessage("[Material] Could not write " + materialEditorPath_ + " (read-only or used by another program)", 2);
		materialSaveFailed_ = true;
		return false;
	}
	materialSaveFailed_ = false;
	materialEditor_.MarkSaved();
	RecordAssetFile(materialEditorRecord_, file, &json);
	// Rebuild now instead of at the next twice-a-second check: the Scene view follows the edit at once
	const GraphKind kind = materialEditor_.graph.kind;
	auto& cache = graphCaches_[static_cast<size_t>(kind)];
	if (auto it = cache.find(materialEditorPath_); it != cache.end()) {
		it->second.loaded = false;
		it->second.lastCheck = -1.0;
	}
	GetGraph(kind, materialEditorPath_);
	return true;
}

void EditorSuite::FlushMaterialGraph()
{
	if (materialValueEditing_) {
		materialValueEditing_ = false;
		materialEditor_.Commit(); // no step when nothing changed
	}
	if (materialEditor_.dirty) SaveMaterialGraph();
}

char* EditorSuite::GraphSlotText(GameObject& obj, const char* component, const char* field, size_t& capacity)
{
	capacity = 0;
	if (!component || !field) return nullptr;
	const std::string_view c = component, f = field;
	char* slot = nullptr;
	if (auto* p = c == kGpuParticlesComponent ? obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent) : nullptr) {
		if (f == "material") { slot = p->material; capacity = sizeof(p->material); }
		else if (f == "graph") { slot = p->graph; capacity = sizeof(p->graph); }
	} else if (auto* t = c == kTrailComponent ? obj.components.Get<TrailComponent>(kTrailComponent) : nullptr) {
		if (f == "material") { slot = t->material; capacity = sizeof(t->material); }
	} else if (auto* m = c == kMeshMaterialComponent ? obj.components.Get<MeshMaterialComponent>(kMeshMaterialComponent) : nullptr) {
		if (f == "graph") { slot = m->graph; capacity = sizeof(m->graph); }
	}
	return slot;
}

std::string EditorSuite::MakeGraphUnique(uint32_t objectId, const char* component, const char* field)
{
	namespace fs = std::filesystem;
	GameObject* obj = FindGameObjectById(objectId, false);
	if (!obj) return {};
	size_t capacity = 0;
	char* slot = GraphSlotText(*obj, component, field, capacity);
	if (!slot || slot[0] == '\0') return {};
	// "<name> (<object>)<ending>" next to the original; a number when that name is taken
	const std::string from = slot;
	const GraphDomainInfo* domain = GraphDomainForFile(from);
	const std::string ending = domain ? domain->extension : fs::path(from).extension().string();
	const std::string base = from.substr(0, from.size() - ending.size());
	std::string owner;
	for (const char ch : obj->name) owner += std::string_view("\\/:*?\"<>|").find(ch) == std::string_view::npos ? ch : '_';
	std::string to = base + " (" + owner + ")" + ending;
	// The copy goes into the project (ResolveAssetPath only finds files that already exist)
	const auto inProject = [&](const std::string& assetPath) { return currentProjectRoot_.empty() ? fs::path(assetPath) : currentProjectRoot_ / fs::path(assetPath); };
	std::error_code ec;
	for (int n = 2; fs::exists(inProject(to), ec) && n < 1000; ++n) to = std::format("{} ({}) {}{}", base, owner, n, ending);
	if (!fs::copy_file(ResolveAssetPath(from), inProject(to), ec) || ec) {
		LogMessage(std::format("[Effect Studio] Could not copy {} to {}", from, to), 2);
		return {};
	}
	strncpy_s(slot, capacity, to.c_str(), _TRUNCATE);
	AssetDb().Refresh();
	isSceneDirty_ = true;
	PushUndoSnapshot();
	return to;
}

bool EditorSuite::AssignMeshGraph(uint32_t objectId, const std::string& assetPath)
{
	GameObject* obj = FindGameObjectById(objectId, false);
	const GraphDomainInfo* domain = GraphDomainForFile(assetPath);
	if (!obj || !obj->hasMesh || !domain || domain->kind != GraphKind::Mesh) return false; // a mesh graph is the surface of a 3D object
	if (!obj->components.Has(kMeshMaterialComponent)) AddComponentByName(*obj, kMeshMaterialComponent);
	obj = FindGameObjectById(objectId, false);
	auto* meshMaterial = obj ? obj->components.Get<MeshMaterialComponent>(kMeshMaterialComponent) : nullptr;
	if (!meshMaterial) return false;
	strncpy_s(meshMaterial->graph, assetPath.c_str(), _TRUNCATE);
	isSceneDirty_ = true;
	PushUndoSnapshot();
	return true;
}

bool EditorSuite::AssignMaterialToSelection(const std::string& assetPath)
{
	GameObject* obj = (selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size())) ? &gameObjects_[selectedObjectIndex_] : nullptr;
	auto* p = obj ? obj->components.Get<GpuParticlesComponent>(kGpuParticlesComponent) : nullptr;
	auto* trail = obj ? obj->components.Get<TrailComponent>(kTrailComponent) : nullptr;
	const GraphDomainInfo* domain = GraphDomainForFile(assetPath);
	if (!domain) return false;
	if (domain->kind == GraphKind::Mesh) {
		return obj && AssignMeshGraph(obj->id, assetPath);
	} else if (domain->kind == GraphKind::Particle) {
		if (!p) return false; // only GPU Particles run particle graphs
		strncpy_s(p->graph, assetPath.c_str(), _TRUNCATE);
		p->parameters[0] = '\0'; // values of another graph's parameters mean nothing here
	} else {
		if (!p && !trail) return false;
		if (p) strncpy_s(p->material, assetPath.c_str(), _TRUNCATE);
		if (trail) strncpy_s(trail->material, assetPath.c_str(), _TRUNCATE);
	}
	isSceneDirty_ = true;
	PushUndoSnapshot();
	return true;
}

void EditorSuite::DrawMaterialRow(GameObject& obj, char* material, size_t capacity)
{
#ifdef USE_IMGUI
	ImGui::PushID(material);
	if (material[0] != '\0') {
		if (ImGui::Button(TrId("Edit Material"))) OpenMaterialGraph(material);
		ImGui::SameLine();
		if (const EffectMaterialEntry* entry = GetEffectMaterial(material); entry && !entry->ok) {
			ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", Tr("Material has problems"));
			if (!entry->errors.empty()) ImGui::SetItemTooltip("%s", entry->errors.front().message.c_str());
			ImGui::SameLine();
		}
	}
	ImGui::SetNextItemWidth(150.0f);
	if (ImGui::BeginCombo(TrId("##NewEffectMaterial"), Tr("New Material..."))) {
		for (const char* t : kMaterialTemplates) {
			if (!ImGui::Selectable(Tr(t))) continue;
			const std::string path = CreateEffectMaterial(obj.name, t);
			if (path.empty()) continue;
			strncpy_s(material, capacity, path.c_str(), _TRUNCATE);
			isSceneDirty_ = true;
			PushUndoSnapshot();
			OpenMaterialGraph(path);
		}
		ImGui::EndCombo();
	}
	ImGui::SetItemTooltip("%s", Tr("Makes a material from a template, gives it to this emitter and opens the Material Graph"));
	ImGui::PopID();
#else
	(void)obj;
	(void)material;
	(void)capacity;
#endif
}

#ifdef USE_IMGUI
namespace {
	constexpr float kNodeWidth = 190.0f;
	constexpr float kHeaderHeight = 26.0f;
	constexpr float kRowHeight = 22.0f;

	ImU32 PinColor(PinType type)
	{
		switch (type) {
		case PinType::Float: return IM_COL32(170, 170, 170, 255);
		case PinType::Float2: return IM_COL32(110, 205, 110, 255);
		case PinType::Float3: return IM_COL32(235, 200, 80, 255);
		case PinType::Float4: return IM_COL32(235, 110, 185, 255);
		default: return IM_COL32(225, 225, 225, 255);
		}
	}

	ImU32 CategoryColor(const std::string& category)
	{
		if (category == "Output") return IM_COL32(150, 60, 60, 255);
		if (category == "Values") return IM_COL32(70, 90, 140, 255);
		if (category == "Particle") return IM_COL32(60, 120, 90, 255);
		if (category == "Texture") return IM_COL32(120, 80, 140, 255);
		if (category == "Shape") return IM_COL32(140, 100, 50, 255);
		if (category == "Vector") return IM_COL32(60, 110, 130, 255);
		return IM_COL32(80, 80, 92, 255); // Math
	}

	/// Rows of a node: the larger of its inputs and outputs, plus one summary row for its settings
	int NodeRows(const NodeDef& def)
	{
		return static_cast<int>((std::max)(def.inputs.size(), def.outputs.size())) + (def.params.empty() ? 0 : 1);
	}

	/// One-line summary of a value for the node body ("0.50", "Particle UV")
	std::string ValueText(const GraphNode& node, const PinDef& pin, uint32_t domain)
	{
		if (!PinDefaultExpr(pin, domain).empty()) return Tr(PinDefaultLabel(pin, domain).c_str());
		const auto it = node.values.find(pin.name);
		const Vector4 v = it != node.values.end() ? it->second : pin.defaultValue;
		switch (pin.type) {
		case PinType::Float2: return std::format("{:.2f}, {:.2f}", v.x, v.y);
		case PinType::Float3: return std::format("{:.2f}, {:.2f}, {:.2f}", v.x, v.y, v.z);
		case PinType::Float4: return std::format("{:.2f}, {:.2f}, {:.2f}, {:.2f}", v.x, v.y, v.z, v.w);
		default: return std::format("{:.2f}", v.x);
		}
	}

	/// Keys of a Curve (value.x) or Gradient (rgba) setting: a picture, the curve's points can be dragged, and one row per key.
	/// Returns true while something changed; `finished` when the change is complete (one undo step).
	bool DrawKeyEditor(GraphNode& node, const ParamDef& param, bool& finished)
	{
		std::vector<GraphKey> keys = ReadGraphKeys(node, param.name);
		const bool changed = DrawCurveKeys(keys, param.kind == ParamKind::Gradient, finished, Tr("Time: 0 = born, 1 = dies"));
		if (changed) WriteGraphKeys(node, param.name, keys);
		return changed;
	}

	/// Texture files of the project (for the Texture Sample picker)
	std::vector<std::string> ProjectTextures(const std::filesystem::path& projectRoot)
	{
		namespace fs = std::filesystem;
		std::vector<std::string> out;
		std::error_code ec;
		const fs::path assets = projectRoot / "Assets";
		for (fs::recursive_directory_iterator it(assets, ec), end; !ec && it != end; it.increment(ec)) {
			if (!it->is_regular_file(ec)) continue;
			std::string ext = it->path().extension().string();
			std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
			if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".dds") continue;
			out.push_back("Assets/" + fs::relative(it->path(), assets, ec).generic_string());
		}
		std::sort(out.begin(), out.end());
		return out;
	}
}
#endif

void EditorSuite::DrawGraphParametersPanel()
{
#ifdef USE_IMGUI
	GraphEditorModel& m = materialEditor_;
	if (!ImGui::CollapsingHeader(TrId("Parameters"), ImGuiTreeNodeFlags_DefaultOpen)) return;
	ImGui::PushID("GraphParameters");
	static const char* kTypeNames[] = { "Number", "Vector", "Color" };
	const auto typeIndex = [](PinType t) { return t == PinType::Float3 ? 1 : t == PinType::Float4 ? 2 : 0; };
	std::string removeName;
	bool edited = false, finished = false;
	for (size_t i = 0; i < m.graph.parameters.size(); ++i) {
		GraphParameter& p = m.graph.parameters[i];
		ImGui::PushID(static_cast<int>(i));
		// Name: renamed when the edit ends, so Parameter nodes follow
		char name[64] = {};
		strncpy_s(name, p.name.c_str(), _TRUNCATE);
		ImGui::SetNextItemWidth(110.0f);
		ImGui::InputText("##name", name, sizeof(name));
		if (ImGui::IsItemDeactivatedAfterEdit() && p.name != name) {
			std::string why;
			if (!m.RenameParameter(p.name, name, &why)) graphParameterProblem_ = why;
			else graphParameterProblem_.clear();
			ImGui::PopID();
			break; // the list changed
		}
		ImGui::SameLine();
		ImGui::SetNextItemWidth(80.0f);
		int type = typeIndex(p.type);
		if (ImGui::Combo("##type", &type, [](void*, int index) { return Tr(kTypeNames[index]); }, nullptr, 3)) {
			p.type = type == 1 ? PinType::Float3 : type == 2 ? PinType::Float4 : PinType::Float;
			if (type == 2 && p.value.w == 0.0f) p.value = { 1.0f, 1.0f, 1.0f, 1.0f };
			edited = finished = true;
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("x")) removeName = p.name;
		ImGui::SetItemTooltip("%s", Tr("Remove this parameter"));
		edited |= DrawGraphParameterValue(TrId("Default"), p.type, p.value);
		finished |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::PopID();
	}
	if (!removeName.empty()) m.RemoveParameter(removeName);
	if (finished) m.Commit();
	else if (edited) materialValueEditing_ = true;
	ImGui::BeginDisabled(m.graph.parameters.size() >= kMaxGraphParameters);
	if (ImGui::Button(TrId("Add Parameter"))) m.AddParameter("Parameter", PinType::Float);
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("%s", Tr("A value each object (Inspector) and scripts (SetEffectParameter) can change. Read it with a Parameter node."));
	if (!graphParameterProblem_.empty()) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", graphParameterProblem_.c_str());
	ImGui::PopID();
#endif
}

void EditorSuite::DrawGraphCanvasPane()
{
#ifdef USE_IMGUI
	// Effect Studio, middle: the open graph's toolbar, node list and canvas (nothing open: templates and the project's graphs)
	const GraphDomainInfo& graphDomain = GraphDomainFor(materialEditor_.graph.kind);
	const bool particleGraph = !materialEditorPath_.empty() && graphDomain.kind == GraphKind::Particle;
	const NodeLibrary& lib = NodeLibrary::Effects();
	GraphEditorModel& m = materialEditor_;
	const uint32_t domain = graphDomain.NodeDomains();
	GameObject* selectedObj = (selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size())) ? &gameObjects_[selectedObjectIndex_] : nullptr;
	auto* selectedParticles = selectedObj ? selectedObj->components.Get<GpuParticlesComponent>(kGpuParticlesComponent) : nullptr;
	auto* selectedTrail = selectedObj ? selectedObj->components.Get<TrailComponent>(kTrailComponent) : nullptr;
	const char* selectedMaterial = selectedParticles ? selectedParticles->material : selectedTrail ? selectedTrail->material : nullptr;

	// Nothing open: start from a template of any graph domain, or open one of the project's graphs
	if (materialEditorPath_.empty()) {
		ImGui::BeginChild("##GraphStartPage", ImVec2(0.0f, 0.0f), false); // the canvas pane does not scroll: this page does
		ImGui::SetNextItemWidth(260.0f);
		ImGui::InputTextWithHint(TrId("Name of the new graph"), Tr("(the template's name)"), materialNewName_, sizeof(materialNewName_));
		constexpr float kTemplateButtonWidth = 160.0f;
		for (const GraphDomainInfo& d : GraphDomains()) {
			ImGui::SeparatorText(Tr(d.title));
			ImGui::TextWrapped("%s", Tr(d.description));
			const float lineRight = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
			bool first = true;
			for (const char* t : d.templates) {
				// Wrap: the next button goes on this line only while it fits
				if (!first && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + kTemplateButtonWidth <= lineRight) ImGui::SameLine();
				first = false;
				if (ImGui::Button(std::format("{}##New{}", Tr(t), d.extension).c_str(), ImVec2(kTemplateButtonWidth, 0.0f))) {
					const std::string path = CreateGraphFile(d.kind, materialNewName_[0] != '\0' ? std::string(materialNewName_) : std::string(t), t);
					const bool fits = d.kind == GraphKind::Mesh ? (selectedObj && selectedObj->hasMesh)
						: d.kind == GraphKind::Particle ? selectedParticles != nullptr
						: d.kind == GraphKind::Screen ? false // a screen effect belongs to no object: it previews in the views, Add to Scene keeps it
						: selectedMaterial != nullptr;
					if (!path.empty() && OpenMaterialGraph(path) && fits) AssignMaterialToSelection(path);
				}
			}
		}
		if (selectedMaterial) ImGui::TextDisabled("%s", Tr("A new graph is given to the selected GPU Particles."));
		ImGui::SeparatorText(Tr("Graphs in this project"));
		std::vector<std::string> graphFiles; // from the asset database: no folder walk every frame
		for (const std::string& guid : AssetDb().AllGuids()) {
			if (std::string path = AssetDb().PathForGuid(guid); GraphDomainForFile(path)) graphFiles.push_back(std::move(path));
		}
		std::sort(graphFiles.begin(), graphFiles.end());
		for (const std::string& path : graphFiles) {
			if (ImGui::Selectable(path.c_str())) OpenMaterialGraph(path);
		}
		ImGui::EndChild();
		return;
	}

	// Live problems: the generator's (with the node they belong to) and the GPU compiler's
	if (materialCodeRevision_ != m.Revision()) {
		materialCodeRevision_ = m.Revision();
		// Every stage of the domain, the optional ones only when their output node is there (as at runtime)
		NodeGraph resolved = m.graph; // VAT Sample nodes read their bounds file first, as at runtime
		const std::vector<GraphError> vatProblems = ResolveVatBounds(resolved);
		const GraphStagesCode stages = GenerateGraphStages(resolved, lib);
		materialCode_ = GeneratedGraphCode{ stages.ok && vatProblems.empty() };
		materialCode_.errors = stages.errors;
		materialCode_.errors.insert(materialCode_.errors.end(), vatProblems.begin(), vatProblems.end());
	}
	std::vector<GraphError> problems = materialCode_.errors;
	if (materialCode_.ok && !m.dirty) {
		const EffectMaterialEntry* entry = GetGraph(graphDomain.kind, materialEditorPath_);
		if (entry && !entry->ok) problems = entry->errors;
	}
	materialProblems_ = problems; // the details pane lists them
	const auto errorsOf = [&](uint32_t id) {
		std::string text;
		for (const GraphError& e : problems) {
			if (e.nodeId == id) text += (text.empty() ? "" : "\n") + e.message;
		}
		return text;
	};

	// ---- Toolbar ----
	BeginStudioToolbar(ICON_MD_ACCOUNT_TREE, graphDomain.title, materialEditorPath_, m.dirty || materialSaveFailed_);
	const bool back = ImGui::Button(std::format("{} {}###GraphBack", ICON_MD_ARROW_BACK, Tr("Back")).c_str());
	ImGui::SetItemTooltip("%s", Tr("Closes this graph and shows the list of graphs and templates"));
	if (back) FlushMaterialGraph();
	if (back && !m.dirty) { // a file that could not be saved stays open, so the edits are not lost
		materialEditorPath_.clear();
		return;
	}
	ImGui::SameLine();
	if (materialSaveFailed_) {
		ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", Tr("Not saved"));
		ImGui::SetItemTooltip("%s", Tr("The file could not be written: it is read-only or another program uses it. Your edits stay here and are saved as soon as the file can be written."));
		ImGui::SameLine();
	}
	if (problems.empty()) ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.5f, 1.0f), "%s", Tr("Compiled"));
	else if (ImGui::SmallButton(std::format("{} ({})##MatProblems", Tr("Problems"), problems.size()).c_str())) {
		materialFocusNode_ = problems.front().nodeId;
	}
	if (!problems.empty()) ImGui::SetItemTooltip("%s", problems.front().message.c_str());
	ImGui::SameLine(0.0f, 20.0f);
	if (StudioToolButton(ICON_MD_UNDO, "GraphUndo", Tr("Undo (Ctrl+Z)"), m.CanUndo())) m.Undo();
	if (StudioToolButton(ICON_MD_REDO, "GraphRedo", Tr("Redo (Ctrl+Y)"), m.CanRedo())) m.Redo();
	if (StudioToolButton(ICON_MD_FIT_SCREEN, "GraphFit", Tr("Show every node (F)"))) materialGraphFit_ = true;
	ImGui::SetNextItemWidth(170.0f);
	if (ImGui::BeginCombo(TrId("##MaterialTemplate"), Tr("Start from template..."))) {
		for (const char* t : graphDomain.templates) {
			if (ImGui::Selectable(Tr(t))) {
				m.ReplaceWithTemplate(graphDomain.makeTemplate(t));
				materialGraphFit_ = true;
			}
		}
		ImGui::EndCombo();
	}
	ImGui::SetItemTooltip("%s", Tr("Replaces this graph with a template (Undo brings it back)"));
	ImGui::SameLine();
	if (graphDomain.kind == GraphKind::Screen) {
		const int inScene = SceneScreenEffectIndex(materialEditorPath_);
		if (ImGui::Button(inScene >= 0 ? TrId("Remove from Scene") : TrId("Add to Scene"))) {
			if (inScene >= 0) RemoveScreenEffectFromScene(inScene);
			else AddScreenEffectToScene(materialEditorPath_);
		}
		ImGui::SetItemTooltip("%s", Tr("Adds this screen effect to the open scene (Environment > Screen Effects): it is saved with the scene and shows in the game."));
		ImGui::SameLine();
		ImGui::Checkbox(TrId("Preview in Viewport"), &screenPreviewOn_);
		ImGui::SetItemTooltip("%s", Tr("While this graph is open, the Game view (and the Scene view with Post FX on) shows it right of the Before / After line."));
	} else {
		const char* selectedTarget = particleGraph ? (selectedParticles ? selectedParticles->graph : nullptr) : selectedMaterial;
		ImGui::BeginDisabled(!selectedTarget || materialEditorPath_ == selectedTarget);
		if (ImGui::Button(TrId("Use on Selected"))) AssignMaterialToSelection(materialEditorPath_);
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("%s", particleGraph ? Tr("Gives this particle graph to the selected object's GPU Particles") : Tr("Gives this material to the selected object's GPU Particles or Trail"));
	}

	EndStudioToolbar();

	const ImVec2 avail = ImGui::GetContentRegionAvail();
	const float paletteW = 200.0f;

	// ---- Palette ----
	ImGui::BeginChild("##MatPalette", ImVec2(paletteW, avail.y), true);
	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##MatPaletteSearch", Tr("Search nodes..."), materialPaletteSearch_, sizeof(materialPaletteSearch_));
	const std::vector<const NodeDef*> found = SearchNodes(lib, materialPaletteSearch_, domain);
	std::string lastCategory;
	const bool searching = materialPaletteSearch_[0] != '\0';
	bool categoryOpen = true;
	std::vector<const NodeDef*> ordered = found;
	if (!searching) std::stable_sort(ordered.begin(), ordered.end(), [](const NodeDef* a, const NodeDef* b) { return a->category < b->category; });
	for (const NodeDef* def : ordered) {
		if (!searching && def->category != lastCategory) {
			lastCategory = def->category;
			categoryOpen = ImGui::CollapsingHeader(Tr(def->category.c_str()), ImGuiTreeNodeFlags_DefaultOpen);
		}
		if (!searching && !categoryOpen) continue;
		ImGui::PushID(def->type.c_str());
		if (ImGui::Selectable(Tr(def->type.c_str()))) {
			const float zoom = materialGraphZoom_;
			const Vector2 center((materialCanvasSize_.x * 0.5f - materialGraphPan_.x) / zoom - kNodeWidth * 0.5f, (materialCanvasSize_.y * 0.5f - materialGraphPan_.y) / zoom);
			m.AddNode(def->type, center.x, center.y);
		}
		if (ImGui::BeginDragDropSource()) {
			ImGui::SetDragDropPayload("GRAPH_NODE_TYPE", def->type.c_str(), def->type.size() + 1);
			ImGui::TextUnformatted(Tr(def->type.c_str()));
			ImGui::EndDragDropSource();
		}
		ImGui::SetItemTooltip("%s", Tr(def->tooltip.c_str()));
		ImGui::PopID();
	}
	ImGui::EndChild();
	ImGui::SameLine();

	// ---- Canvas ----
	ImGui::BeginChild("##MatCanvas", ImVec2((std::max)(200.0f, avail.x - paletteW - 8.0f), avail.y), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const ImVec2 canvasSize = ImGui::GetContentRegionAvail();
	materialCanvasSize_ = Vector2(canvasSize.x, canvasSize.y);
	ImGui::InvisibleButton("##MatCanvasArea", canvasSize, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
	const bool hovered = ImGui::IsItemHovered();
	const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows); // the canvas only, not the whole Studio
	ImGuiIO& io = ImGui::GetIO();
	ImDrawList* dl = ImGui::GetWindowDrawList();

	// Fit: every node in view
	if (materialGraphFit_ && !m.graph.nodes.empty() && canvasSize.x > 50.0f) {
		materialGraphFit_ = false;
		float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
		for (const GraphNode& n : m.graph.nodes) {
			const NodeDef* def = lib.Find(n.type);
			const float h = kHeaderHeight + kRowHeight * (def ? NodeRows(*def) : 1) + 8.0f;
			minX = (std::min)(minX, n.x); minY = (std::min)(minY, n.y);
			maxX = (std::max)(maxX, n.x + kNodeWidth); maxY = (std::max)(maxY, n.y + h + 30.0f);
		}
		// Never so small that the text is unreadable: a big graph is then centred and the rest is a pan away
		const float zoom = std::clamp((std::min)((canvasSize.x - 60.0f) / (maxX - minX), (canvasSize.y - 60.0f) / (maxY - minY)), 0.55f, 1.25f);
		materialGraphZoom_ = zoom;
		materialGraphPan_ = Vector2(canvasSize.x * 0.5f - (minX + maxX) * 0.5f * zoom, canvasSize.y * 0.5f - (minY + maxY) * 0.5f * zoom);
	}
	// Jump to a node with a problem
	if (materialFocusNode_ != 0) {
		if (const GraphNode* n = m.graph.Find(materialFocusNode_)) {
			materialGraphPan_ = Vector2(canvasSize.x * 0.5f - (n->x + kNodeWidth * 0.5f) * materialGraphZoom_, canvasSize.y * 0.5f - n->y * materialGraphZoom_);
			m.selection = { n->id };
		}
		materialFocusNode_ = 0;
	}

	const float zoom = materialGraphZoom_;
	const auto toScreen = [&](float x, float y) { return ImVec2(origin.x + materialGraphPan_.x + x * zoom, origin.y + materialGraphPan_.y + y * zoom); };
	const auto toCanvas = [&](ImVec2 p) { return Vector2((p.x - origin.x - materialGraphPan_.x) / zoom, (p.y - origin.y - materialGraphPan_.y) / zoom); };

	// Pan (middle drag or Alt + left drag) and zoom around the mouse
	if (hovered && (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f) || (io.KeyAlt && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)))) {
		materialGraphPan_.x += io.MouseDelta.x;
		materialGraphPan_.y += io.MouseDelta.y;
	}
	if (hovered && io.MouseWheel != 0.0f) {
		const Vector2 before = toCanvas(io.MousePos);
		materialGraphZoom_ = std::clamp(materialGraphZoom_ * (io.MouseWheel > 0.0f ? 1.1f : 1.0f / 1.1f), 0.3f, 2.0f);
		materialGraphPan_.x = io.MousePos.x - origin.x - before.x * materialGraphZoom_;
		materialGraphPan_.y = io.MousePos.y - origin.y - before.y * materialGraphZoom_;
	}

	// Grid
	const ImVec2 canvasMax(origin.x + canvasSize.x, origin.y + canvasSize.y);
	dl->PushClipRect(origin, canvasMax, true);
	dl->AddRectFilled(origin, canvasMax, IM_COL32(28, 28, 33, 255));
	const float grid = 32.0f * zoom;
	for (float x = std::fmod(materialGraphPan_.x, grid); x < canvasSize.x; x += grid) dl->AddLine(ImVec2(origin.x + x, origin.y), ImVec2(origin.x + x, canvasMax.y), IM_COL32(42, 42, 48, 255));
	for (float y = std::fmod(materialGraphPan_.y, grid); y < canvasSize.y; y += grid) dl->AddLine(ImVec2(origin.x, origin.y + y), ImVec2(canvasMax.x, origin.y + y), IM_COL32(42, 42, 48, 255));

	// Pin positions (screen) and hit testing
	struct PinHit { uint32_t node; std::string pin; bool output; PinType type; ImVec2 pos; };
	std::vector<PinHit> pins;
	const float fontSize = ImGui::GetFontSize() * zoom;
	ImFont* font = ImGui::GetFont();
	for (const GraphNode& n : m.graph.nodes) {
		const NodeDef* def = lib.Find(n.type);
		if (!def) continue;
		for (size_t i = 0; i < def->inputs.size(); ++i) {
			pins.push_back({ n.id, def->inputs[i].name, false, def->inputs[i].type, toScreen(n.x, n.y + kHeaderHeight + kRowHeight * (static_cast<float>(i) + 0.5f)) });
		}
		for (size_t i = 0; i < def->outputs.size(); ++i) {
			const PinType t = def->outputs[i].type == PinType::Any ? ResolvedOutputType(m.graph, n.id, def->outputs[i].name, lib) : def->outputs[i].type;
			pins.push_back({ n.id, def->outputs[i].name, true, t, toScreen(n.x + kNodeWidth, n.y + kHeaderHeight + kRowHeight * (static_cast<float>(i) + 0.5f)) });
		}
	}
	const auto pinAt = [&](ImVec2 p) -> const PinHit* {
		const float r = (std::max)(8.0f * zoom, 6.0f);
		for (const PinHit& h : pins) {
			if ((h.pos.x - p.x) * (h.pos.x - p.x) + (h.pos.y - p.y) * (h.pos.y - p.y) <= r * r) return &h;
		}
		return nullptr;
	};
	const auto findPin = [&](uint32_t node, const std::string& name, bool output) -> const PinHit* {
		for (const PinHit& h : pins) {
			if (h.node == node && h.pin == name && h.output == output) return &h;
		}
		return nullptr;
	};
	const auto bezier = [&](ImVec2 a, ImVec2 b, ImU32 color, float thickness) {
		const float d = (std::max)(std::abs(b.x - a.x) * 0.5f, 40.0f * zoom);
		dl->AddBezierCubic(a, ImVec2(a.x + d, a.y), ImVec2(b.x - d, b.y), b, color, thickness);
	};

	// Links
	for (const GraphLink& l : m.graph.links) {
		const PinHit* a = findPin(l.fromNode, l.fromPin, true);
		const PinHit* b = findPin(l.toNode, l.toPin, false);
		if (a && b) bezier(a->pos, b->pos, PinColor(a->type), 2.5f * zoom);
	}
	// The link under the mouse: sampled along the same curve the links are drawn with
	const auto linkAt = [&](ImVec2 p) -> const GraphLink* {
		constexpr int kSamples = 48;
		const float reach = (std::max)(6.0f * zoom, 5.0f);
		for (const GraphLink& l : m.graph.links) {
			const PinHit* a = findPin(l.fromNode, l.fromPin, true);
			const PinHit* b = findPin(l.toNode, l.toPin, false);
			if (!a || !b) continue;
			const float d = (std::max)(std::abs(b->pos.x - a->pos.x) * 0.5f, 40.0f * zoom);
			const ImVec2 c1(a->pos.x + d, a->pos.y), c2(b->pos.x - d, b->pos.y);
			for (int i = 0; i <= kSamples; ++i) {
				const float s = static_cast<float>(i) / kSamples, u = 1.0f - s;
				const float x = u * u * u * a->pos.x + 3.0f * u * u * s * c1.x + 3.0f * u * s * s * c2.x + s * s * s * b->pos.x;
				const float y = u * u * u * a->pos.y + 3.0f * u * u * s * c1.y + 3.0f * u * s * s * c2.y + s * s * s * b->pos.y;
				if ((x - p.x) * (x - p.x) + (y - p.y) * (y - p.y) <= reach * reach) return &l;
			}
		}
		return nullptr;
	};

	// Nodes
	const PinHit* hoveredPin = hovered ? pinAt(io.MousePos) : nullptr;
	uint32_t hoveredNode = 0;
	for (const GraphNode& n : m.graph.nodes) {
		const bool isOutput = m.IsOutputNode(n.id);
		const NodeDef* def = lib.Find(n.type);
		const int rows = def ? NodeRows(*def) : 1;
		const ImVec2 p0 = toScreen(n.x, n.y);
		const ImVec2 p1 = toScreen(n.x + kNodeWidth, n.y + kHeaderHeight + kRowHeight * static_cast<float>(rows) + 6.0f);
		const bool isSelected = std::find(m.selection.begin(), m.selection.end(), n.id) != m.selection.end();
		const std::string nodeErrors = errorsOf(n.id);
		if (hovered && io.MousePos.x >= p0.x && io.MousePos.x <= p1.x && io.MousePos.y >= p0.y && io.MousePos.y <= p1.y) hoveredNode = n.id;
		dl->AddRectFilled(p0, p1, IM_COL32(44, 44, 52, 245), 6.0f * zoom);
		dl->AddRectFilled(p0, ImVec2(p1.x, p0.y + kHeaderHeight * zoom), def ? CategoryColor(def->category) : IM_COL32(120, 40, 40, 255), 6.0f * zoom, ImDrawFlags_RoundCornersTop);
		const ImU32 border = !nodeErrors.empty() ? IM_COL32(240, 70, 70, 255) : isSelected ? IM_COL32(255, 200, 80, 255) : IM_COL32(20, 20, 24, 255);
		dl->AddRect(p0, p1, border, 6.0f * zoom, 0, (isSelected || !nodeErrors.empty()) ? 2.5f : 1.0f);
		const std::string title = std::string(nodeErrors.empty() ? "" : "! ") + Tr(n.type.c_str());
		dl->AddText(font, fontSize, ImVec2(p0.x + 8.0f * zoom, p0.y + 5.0f * zoom), IM_COL32(245, 245, 245, 255), title.c_str());
		if (!def) continue;
		for (size_t i = 0; i < def->inputs.size(); ++i) {
			const PinDef& pin = def->inputs[i];
			const float y = n.y + kHeaderHeight + kRowHeight * static_cast<float>(i);
			const bool linked = m.graph.LinkInto(n.id, pin.name) != nullptr;
			const ImVec2 at = toScreen(n.x, y + kRowHeight * 0.5f);
			if (linked) dl->AddCircleFilled(at, 5.0f * zoom, PinColor(pin.type));
			else dl->AddCircle(at, 5.0f * zoom, PinColor(pin.type), 0, 1.5f * zoom);
			std::string label = Tr(pin.name.c_str());
			if (!linked && !isOutput) label += "  " + ValueText(n, pin, domain);
			else if (!linked) label += "  (" + std::string(Tr(pin.defaultLabel.c_str())) + ")";
			dl->AddText(font, fontSize * 0.92f, ImVec2(at.x + 10.0f * zoom, at.y - fontSize * 0.5f), linked ? IM_COL32(230, 230, 230, 255) : IM_COL32(150, 150, 160, 255), label.c_str());
		}
		for (size_t i = 0; i < def->outputs.size(); ++i) {
			const PinDef& pin = def->outputs[i];
			const PinType t = pin.type == PinType::Any ? ResolvedOutputType(m.graph, n.id, pin.name, lib) : pin.type;
			const ImVec2 at = toScreen(n.x + kNodeWidth, n.y + kHeaderHeight + kRowHeight * (static_cast<float>(i) + 0.5f));
			dl->AddCircleFilled(at, 5.0f * zoom, PinColor(t));
			const char* label = Tr(pin.name.c_str());
			const ImVec2 size = font->CalcTextSizeA(fontSize * 0.92f, FLT_MAX, 0.0f, label);
			dl->AddText(font, fontSize * 0.92f, ImVec2(at.x - 10.0f * zoom - size.x, at.y - fontSize * 0.5f), IM_COL32(230, 230, 230, 255), label);
		}
		if (!def->params.empty()) {
			// Settings summary: colour swatch, texture name, or the first value
			const float y = n.y + kHeaderHeight + kRowHeight * static_cast<float>(rows - 1);
			const ImVec2 a = toScreen(n.x + 8.0f, y + 3.0f);
			const ParamDef& first = def->params.front();
			const auto vit = n.values.find(first.name);
			const Vector4 v = vit != n.values.end() ? vit->second : first.defaultValue;
			const auto u8 = [](float f) { return static_cast<int>(std::clamp(f, 0.0f, 1.0f) * 255.0f); };
			if (first.kind == ParamKind::Color) {
				dl->AddRectFilled(a, toScreen(n.x + kNodeWidth - 8.0f, y + kRowHeight - 3.0f), IM_COL32(u8(v.x), u8(v.y), u8(v.z), 255), 3.0f * zoom);
			} else if (first.kind == ParamKind::Gradient || first.kind == ParamKind::Curve) {
				// A small picture of the keys
				const std::vector<GraphKey> keys = ReadGraphKeys(n, first.name);
				const ImVec2 b = toScreen(n.x + kNodeWidth - 8.0f, y + kRowHeight - 3.0f);
				dl->AddRectFilled(a, b, IM_COL32(28, 28, 34, 255), 3.0f * zoom);
				if (first.kind == ParamKind::Gradient) {
					for (size_t i = 0; i + 1 < keys.size(); ++i) {
						const ImU32 c0 = IM_COL32(u8(keys[i].value.x), u8(keys[i].value.y), u8(keys[i].value.z), 255);
						const ImU32 c1 = IM_COL32(u8(keys[i + 1].value.x), u8(keys[i + 1].value.y), u8(keys[i + 1].value.z), 255);
						dl->AddRectFilledMultiColor(ImVec2(a.x + (b.x - a.x) * keys[i].time, a.y), ImVec2(a.x + (b.x - a.x) * keys[i + 1].time, b.y), c0, c1, c1, c0);
					}
				} else {
					float high = 1.0e-3f; // scaled to its own highest key, so a small size curve still shows its shape
					for (const GraphKey& k : keys) high = (std::max)(high, k.value.x);
					for (size_t i = 0; i + 1 < keys.size(); ++i) {
						const auto at = [&](const GraphKey& k) { return ImVec2(a.x + (b.x - a.x) * k.time, b.y - (b.y - a.y) * std::clamp(k.value.x / high, 0.0f, 1.0f)); };
						dl->AddLine(at(keys[i]), at(keys[i + 1]), IM_COL32(255, 170, 60, 255), 1.5f * zoom);
					}
				}
			} else if (first.kind == ParamKind::Parameter) {
				const auto t = n.texts.find(first.name);
				const std::string shown = (t == n.texts.end() || t->second.empty()) ? std::string(Tr("(choose)")) : t->second;
				dl->AddText(font, fontSize * 0.9f, a, IM_COL32(140, 200, 255, 255), shown.c_str());
			} else {
				std::string text;
				if (first.kind == ParamKind::Texture) {
					const auto t = n.texts.find(first.name);
					text = (t == n.texts.end() || t->second.empty()) ? std::string(Tr("Emitter texture")) : std::filesystem::path(t->second).filename().string();
				} else if (first.kind == ParamKind::Code) {
					// The first line that is not a comment
					const auto t = n.texts.find(first.name);
					std::istringstream lines(t == n.texts.end() ? std::string() : t->second);
					for (std::string line; std::getline(lines, line);) {
						if (line.find_first_not_of(" \t") == std::string::npos || line.starts_with("//")) continue;
						text = line.size() > 28 ? line.substr(0, 28) + "..." : line;
						break;
					}
				} else if (first.kind == ParamKind::Choice) {
					const size_t index = static_cast<size_t>(std::clamp(v.x, 0.0f, static_cast<float>(first.choices.size() - 1)));
					text = std::string(Tr(first.name.c_str())) + ": " + Tr(first.choices[index].c_str());
				} else if (first.kind == ParamKind::Vector3) {
					text = std::format("{:.2f}, {:.2f}, {:.2f}", v.x, v.y, v.z);
				} else {
					text = std::format("{:.3g}", v.x);
				}
				dl->AddText(font, fontSize * 0.9f, a, IM_COL32(200, 200, 140, 255), text.c_str());
			}
		}
		if (!nodeErrors.empty()) {
			dl->AddText(font, fontSize * 0.85f, ImVec2(p0.x, p1.y + 3.0f * zoom), IM_COL32(255, 110, 110, 255), nodeErrors.c_str(), nullptr, (p1.x - p0.x) * 1.6f);
		}
	}

	// ---- Interaction ----
	const auto openAddMenu = [&](ImVec2 at) {
		materialAddAt_ = toCanvas(at);
		materialAddSearch_[0] = '\0';
		materialAddFocus_ = true;
		ImGui::OpenPopup("##MatAddNode");
	};
	if (materialLink_.active) {
		// Dragging a new link: compatible pins light up, the reason shows when it does not fit
		const PinHit* from = findPin(materialLink_.node, materialLink_.pin, materialLink_.fromOutput);
		const ImVec2 a = from ? from->pos : io.MousePos;
		std::string why;
		bool fits = false;
		if (hoveredPin && hoveredPin->output != materialLink_.fromOutput && hoveredPin->node != materialLink_.node) {
			NodeGraph trial = m.graph;
			fits = materialLink_.fromOutput ? trial.Connect(materialLink_.node, materialLink_.pin, hoveredPin->node, hoveredPin->pin, lib, &why)
				: trial.Connect(hoveredPin->node, hoveredPin->pin, materialLink_.node, materialLink_.pin, lib, &why);
		}
		for (const PinHit& h : pins) {
			if (h.output == materialLink_.fromOutput || h.node == materialLink_.node) continue;
			const bool shapeFits = materialLink_.fromOutput ? CanConvert(materialLink_.type, h.type) : CanConvert(h.type, materialLink_.type);
			if (shapeFits) dl->AddCircle(h.pos, 8.0f * zoom, IM_COL32(255, 255, 255, 120), 0, 1.5f);
		}
		const ImU32 lineColor = (hoveredPin && !fits) ? IM_COL32(240, 80, 80, 255) : PinColor(materialLink_.type);
		if (materialLink_.fromOutput) bezier(a, io.MousePos, lineColor, 2.5f * zoom);
		else bezier(io.MousePos, a, lineColor, 2.5f * zoom);
		if (hoveredPin && !fits && !why.empty()) ImGui::SetTooltip("%s", why.c_str());
		if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
			if (hoveredPin && fits) {
				if (materialLink_.fromOutput) m.Connect(materialLink_.node, materialLink_.pin, hoveredPin->node, hoveredPin->pin, nullptr);
				else m.Connect(hoveredPin->node, hoveredPin->pin, materialLink_.node, materialLink_.pin, nullptr);
				materialLink_.active = false;
			} else if (!hoveredPin && hovered) {
				// Dropped on empty space: pick a node that fits, it arrives already connected
				materialPendingLink_ = materialLink_;
				materialLink_.active = false;
				openAddMenu(io.MousePos);
			} else {
				materialLink_.active = false;
			}
		}
	} else if (hovered && !io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
		if (hoveredPin) {
			if (!hoveredPin->output && io.KeyCtrl) {
				m.Disconnect(hoveredPin->node, hoveredPin->pin); // Ctrl + click an input: remove its link
			} else {
				materialLink_ = { hoveredPin->node, hoveredPin->pin, hoveredPin->output, hoveredPin->type, true };
			}
		} else if (hoveredNode != 0) {
			const bool already = std::find(m.selection.begin(), m.selection.end(), hoveredNode) != m.selection.end();
			if (io.KeyCtrl) {
				if (already) m.selection.erase(std::find(m.selection.begin(), m.selection.end(), hoveredNode));
				else m.selection.push_back(hoveredNode);
			} else if (!already) {
				m.selection = { hoveredNode };
			}
			materialNodeDrag_ = true;
			materialNodeMoved_ = false;
		} else {
			m.selection.clear();
		}
	}
	if (materialNodeDrag_) {
		if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) {
				for (uint32_t id : m.selection) {
					if (GraphNode* n = m.graph.FindMutable(id)) {
						n->x += io.MouseDelta.x / zoom;
						n->y += io.MouseDelta.y / zoom;
						materialNodeMoved_ = true;
					}
				}
			}
		} else {
			materialNodeDrag_ = false;
			if (materialNodeMoved_) m.Commit();
		}
	}
	const GraphLink* hoveredLink = (hovered && !hoveredPin && hoveredNode == 0 && !materialLink_.active && !materialNodeDrag_) ? linkAt(io.MousePos) : nullptr;
	if (hoveredLink) {
		const PinHit* a = findPin(hoveredLink->fromNode, hoveredLink->fromPin, true);
		const PinHit* b = findPin(hoveredLink->toNode, hoveredLink->toPin, false);
		if (a && b) bezier(a->pos, b->pos, IM_COL32(255, 255, 255, 200), 4.0f * zoom);
	}
	if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
		if (hoveredNode != 0) {
			if (std::find(m.selection.begin(), m.selection.end(), hoveredNode) == m.selection.end()) m.selection = { hoveredNode };
			ImGui::OpenPopup("##MatNodeMenu");
		} else if (hoveredLink) {
			materialMenuLinkNode_ = hoveredLink->toNode;
			materialMenuLinkPin_ = hoveredLink->toPin;
			ImGui::OpenPopup("##MatLinkMenu");
		} else {
			materialPendingLink_ = {};
			openAddMenu(io.MousePos);
		}
	}
	// Drop from the palette
	if (ImGui::BeginDragDropTarget()) {
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("GRAPH_NODE_TYPE")) {
			const Vector2 at = toCanvas(io.MousePos);
			m.AddNode(static_cast<const char*>(payload->Data), at.x - kNodeWidth * 0.5f, at.y - 10.0f);
		}
		ImGui::EndDragDropTarget();
	}
	if (hoveredPin && !materialLink_.active) {
		const NodeDef* def = lib.Find(m.graph.Find(hoveredPin->node)->type);
		const PinDef* pin = nullptr;
		for (const PinDef& p : hoveredPin->output ? def->outputs : def->inputs) {
			if (p.name == hoveredPin->pin) pin = &p;
		}
		std::string tip = std::format("{} ({})", Tr(hoveredPin->pin.c_str()), PinTypeName(hoveredPin->type));
		if (pin && !pin->tooltip.empty()) tip += "\n" + std::string(Tr(pin->tooltip.c_str()));
		tip += "\n" + std::string(Tr(hoveredPin->output ? "Drag to an input to connect." : "Drag to an output to connect. Ctrl+click removes the link."));
		ImGui::SetTooltip("%s", tip.c_str());
	} else if (hoveredNode != 0 && !materialNodeDrag_ && !materialLink_.active) {
		const std::string errs = errorsOf(hoveredNode);
		if (!errs.empty()) ImGui::SetTooltip("%s", errs.c_str());
	} else if (hoveredLink) {
		ImGui::SetTooltip("%s", Tr("Right-click to remove this link."));
	}

	// Keys (window focused, not typing)
	if (focused && !io.WantTextInput) {
		if (ImGui::IsKeyPressed(ImGuiKey_Delete)) m.DeleteSelection();
		if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D)) m.Duplicate();
		if (!io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F)) materialGraphFit_ = true; // Ctrl+Z / Ctrl+Y: the whole graph area (Studio)
	}
	if (m.graph.nodes.size() <= 1) {
		dl->AddText(ImVec2(origin.x + 16.0f, canvasMax.y - 28.0f), IM_COL32(170, 170, 180, 255),
			Tr("Right-click to add a node, or drag one from the list on the left."));
	} else {
		dl->AddText(ImVec2(origin.x + 12.0f, canvasMax.y - 24.0f), IM_COL32(120, 120, 130, 255),
			Tr("Right-click: add a node or remove a link. Middle drag or Alt + drag: move. Wheel: zoom. F: show all."));
	}
	if (ImGui::GetTime() < materialCanvasNoticeUntil_) {
		dl->AddText(ImVec2(origin.x + 12.0f, origin.y + 10.0f), IM_COL32(255, 120, 110, 255), materialCanvasNotice_.c_str());
	}
	dl->PopClipRect();

	// Node menu
	if (ImGui::BeginPopup("##MatLinkMenu")) {
		if (ImGui::MenuItem(TrId("Remove Link"))) m.Disconnect(materialMenuLinkNode_, materialMenuLinkPin_);
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopup("##MatNodeMenu")) {
		if (ImGui::MenuItem(TrId("Duplicate"), "Ctrl+D")) m.Duplicate();
		if (ImGui::MenuItem(TrId("Delete"), "Del", false, !(m.selection.size() == 1 && m.IsOutputNode(m.selection.front())))) m.DeleteSelection();
		ImGui::EndPopup();
	}
	// Add-node menu: type to search, Enter takes the first; after a link drop only nodes that fit are listed
	if (ImGui::BeginPopup("##MatAddNode")) {
		NodeSearchFilter filter;
		if (materialPendingLink_.active) {
			if (materialPendingLink_.fromOutput) filter.fromOutput = materialPendingLink_.type;
			else filter.intoInput = materialPendingLink_.type;
		}
		if (materialAddFocus_) {
			ImGui::SetKeyboardFocusHere();
			materialAddFocus_ = false;
		}
		ImGui::SetNextItemWidth(220.0f);
		const bool enter = ImGui::InputTextWithHint("##MatAddSearch", Tr("Search nodes..."), materialAddSearch_, sizeof(materialAddSearch_), ImGuiInputTextFlags_EnterReturnsTrue);
		const std::vector<const NodeDef*> options = SearchNodes(lib, materialAddSearch_, domain, filter);
		const NodeDef* picked = enter && !options.empty() ? options.front() : nullptr;
		ImGui::BeginChild("##MatAddList", ImVec2(260.0f, 280.0f));
		std::string category;
		for (const NodeDef* def : options) {
			if (materialAddSearch_[0] == '\0' && def->category != category) {
				category = def->category;
				ImGui::SeparatorText(Tr(category.c_str()));
			}
			if (ImGui::Selectable(Tr(def->type.c_str()))) picked = def;
			ImGui::SetItemTooltip("%s", Tr(def->tooltip.c_str()));
		}
		if (options.empty()) ImGui::TextDisabled("%s", Tr("No node fits here."));
		ImGui::EndChild();
		if (picked) {
			if (materialPendingLink_.active) {
				std::string why;
				if (m.AddNodeConnected(picked->type, materialAddAt_.x, materialAddAt_.y - 10.0f, materialPendingLink_.node, materialPendingLink_.pin, materialPendingLink_.fromOutput, &why) == 0) {
					LogMessage("[Material] " + why, 1);
					materialCanvasNotice_ = why; // also on the canvas: the Console may be closed
					materialCanvasNoticeUntil_ = ImGui::GetTime() + 5.0;
				}
			} else {
				m.AddNode(picked->type, materialAddAt_.x, materialAddAt_.y - 10.0f);
			}
			materialPendingLink_ = {};
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	} else {
		materialPendingLink_ = {};
	}
	ImGui::EndChild();

	// Saved as soon as a change is finished (not in the middle of a drag): the Scene view follows
	if (m.dirty && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !materialValueEditing_) SaveMaterialGraph();
#endif
}

void EditorSuite::DrawScreenGraphPreview()
{
#ifdef USE_IMGUI
	// The Game view with the open graph right of the Before / After line (ApplySceneScreenEffects puts it there)
	if (!screenPreviewOn_) {
		ImGui::TextWrapped("%s", Tr("Turn on Preview in Viewport to see this graph over the game."));
		return;
	}
	gameViewShown_ = true; // the Game view renders even while its own tab is hidden
	const float aspect = gameViewAspect_ > 0.0f ? gameViewAspect_ : 16.0f / 9.0f;
	const ImVec2 avail = ImGui::GetContentRegionAvail();
	ImVec2 size(avail.x, avail.x / aspect);
	const float maxHeight = (std::max)(avail.y - ImGui::GetTextLineHeightWithSpacing(), 60.0f);
	if (size.y > maxHeight) size = ImVec2(maxHeight * aspect, maxHeight);
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	ImGui::Image(ImTextureRef((ImTextureID)gameViewRT_.GetSrvGPUHandle().ptr), size);
	ImGui::SetCursorScreenPos(corner);
	ImGui::InvisibleButton("##ScreenPreviewSplit", size);
	if (ImGui::IsItemActive()) screenPreviewSplit_ = std::clamp((ImGui::GetIO().MousePos.x - corner.x) / size.x, 0.0f, 1.0f);
	ImGui::SetItemTooltip("%s", Tr("Drag to move the line: Before (the scene) on the left, After (with this graph) on the right."));
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const float lineX = corner.x + size.x * screenPreviewSplit_;
	draw->AddLine(ImVec2(lineX, corner.y), ImVec2(lineX, corner.y + size.y), IM_COL32(255, 255, 255, 220), 2.0f);
	const float pad = 4.0f;
	draw->AddText(ImVec2(corner.x + pad, corner.y + pad), IM_COL32(255, 255, 255, 230), Tr("Before"));
	const char* after = Tr("After");
	draw->AddText(ImVec2(corner.x + size.x - ImGui::CalcTextSize(after).x - pad, corner.y + pad), IM_COL32(255, 255, 255, 230), after);
	ImGui::TextDisabled("%s", Tr("Game view. Parameters: the scene's values when the graph is in the scene, else the defaults."));
#endif
}

void EditorSuite::DrawGraphPreviewPane()
{
#ifdef USE_IMGUI
	// Effect Studio, right: the open graph alone (the window shows no effect)
	if (materialEditorPath_.empty()) return;
	const GraphDomainInfo& graphDomain = GraphDomainFor(materialEditor_.graph.kind);
	const bool particleGraph = graphDomain.kind == GraphKind::Particle;
	// Live preview of the material on a few particles
	if (graphDomain.kind == GraphKind::Mesh) {
		static const char* const kShapes[] = { "Sphere", "Cube", "Selected Object" };
		ImGui::SetNextItemWidth(160.0f);
		if (ImGui::BeginCombo(TrId("Preview Shape"), Tr(kShapes[std::clamp(meshPreviewShape_, 0, 2)]))) {
			for (int i = 0; i < 3; ++i) {
				if (ImGui::Selectable(Tr(kShapes[i]), meshPreviewShape_ == i)) meshPreviewShape_ = i;
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("%s", Tr("What the preview shows the graph on. Selected Object = the model of the object selected in the scene."));
	}
	if (graphDomain.kind == GraphKind::Screen) {
		DrawScreenGraphPreview();
	} else if (MaterialPreviewActive()) {
		const char* what = graphDomain.kind == GraphKind::Mesh ? Tr("Preview: this mesh graph, lit by a light from the camera's side")
			: particleGraph ? Tr("Preview: this particle graph with its parameters at their defaults") : Tr("Preview: this material on a few particles (white, fading out)");
		const std::string tip = std::string(what) + "\n" + Tr("Drag to turn around it, mouse wheel to move closer.");
		DrawOrbitPreviewImage("##MaterialPreviewPanel", (std::min)(ImGui::GetContentRegionAvail().x, 220.0f), materialPreviewView_, tip.c_str());
	} else {
		ImGui::TextDisabled("%s", Tr(PreviewPausedReason(PreviewOwner())));
	}
#endif
}

void EditorSuite::DrawGraphDetailsPane()
{
#ifdef USE_IMGUI
	// Effect Studio, right: the chosen node's settings, the graph's parameters, tips and problems
	if (materialEditorPath_.empty()) return;
	const NodeLibrary& lib = NodeLibrary::Effects();
	GraphEditorModel& m = materialEditor_;
	const GraphDomainInfo& graphDomain = GraphDomainFor(m.graph.kind);
	const uint32_t domain = graphDomain.NodeDomains();
	const bool particleGraph = graphDomain.kind == GraphKind::Particle;
	const std::vector<GraphError>& problems = materialProblems_;
	const auto errorsOf = [&](uint32_t id) {
		std::string text;
		for (const GraphError& e : problems) {
			if (e.nodeId == id) text += (text.empty() ? "" : "\n") + e.message;
		}
		return text;
	};
	GraphNode* node = m.selection.size() == 1 ? m.graph.FindMutable(m.selection.front()) : nullptr;
	const NodeDef* def = node ? lib.Find(node->type) : nullptr;
	if (graphDomain.kind != GraphKind::Material) DrawGraphParametersPanel(); // particle and mesh graphs have parameters
	if (!node || !def) {
		ImGui::SeparatorText(Tr("How to use"));
		const char* particleTips[] = {
			"Right-click the canvas (or drag from the list) to add a node.",
			"Spawn Output: what every new particle starts with (where, how fast, how long it lives, colour, size).",
			"Update Output: runs every frame. Chain forces into its Velocity; Curve and Gradient change size and colour over the life.",
			"Parameters are values each object (Inspector) and scripts (SetEffectParameter) can change.",
			"Changes are saved at once: particles using this graph update in the Scene view.",
			"Middle drag or Alt + drag: move the view. Wheel: zoom. F: show all. Del: delete. Ctrl+D: duplicate.",
		};
		if (particleGraph) {
			for (const char* tip : particleTips) {
				ImGui::Bullet();
				ImGui::SameLine();
				ImGui::TextWrapped("%s", Tr(tip));
			}
		}
		const char* tips[] = {
			"Right-click the canvas (or drag from the list) to add a node.",
			"Drag from a pin to another pin to connect them. Pins of the same colour fit; a single number (grey) fits everything.",
			"Drop a link on empty space to get only the nodes that fit, already connected.",
			"Material Output decides the final colour and opacity. Unconnected, it keeps the emitter's own look.",
			"Changes are saved at once: particles using this material update in the Scene view.",
			"Middle drag or Alt + drag: move the view. Wheel: zoom. F: show all. Del: delete. Ctrl+D: duplicate.",
		};
		for (const char* tip : tips) {
			if (particleGraph) break;
			ImGui::Bullet(); // BulletText does not wrap
			ImGui::SameLine();
			ImGui::TextWrapped("%s", Tr(tip));
		}
		if (!problems.empty()) {
			ImGui::SeparatorText(Tr("Problems"));
			for (const GraphError& e : problems) {
				ImGui::PushID(&e);
				if (ImGui::Selectable(e.message.c_str())) materialFocusNode_ = e.nodeId;
				ImGui::PopID();
			}
		}
	} else {
		ImGui::TextUnformatted(Tr(def->type.c_str()));
		ImGui::PushTextWrapPos(0.0f);
		ImGui::TextDisabled("%s", Tr(def->tooltip.c_str()));
		if (graphDomain.kind == GraphKind::Mesh) {
			const auto outIt = std::find_if(m.graph.nodes.begin(), m.graph.nodes.end(), [](const GraphNode& n) { return n.type == "Mesh Output"; });
			const MeshBlend blend = outIt != m.graph.nodes.end() ? MeshOutputBlend(*outIt) : MeshBlend::Opaque;
			const bool warnSceneRead = !IsTranslucent(blend) && (def->readsScene || (node->type == "Mesh Output" && GraphHasSceneReadNode(m.graph, lib)));
			if (warnSceneRead) {
				ImGui::TextColored(ImVec4(1.0f, 0.80f, 0.35f, 1.0f), "%s", Tr("Only works with Blend = Alpha Blend / Additive"));
			}
		}
		const std::string nodeErrors = errorsOf(node->id);
		if (!nodeErrors.empty()) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", nodeErrors.c_str());
		ImGui::PopTextWrapPos();
		bool edited = false, finished = false;
		const auto track = [&](bool changed) {
			edited |= changed;
			finished |= ImGui::IsItemDeactivatedAfterEdit();
		};
		if (!def->params.empty()) ImGui::SeparatorText(Tr("Settings"));
		for (const ParamDef& param : def->params) {
			ImGui::PushID(param.name.c_str());
			Vector4& v = node->values.try_emplace(param.name, param.defaultValue).first->second; // a file without the key shows the default, like the generated code
			const char* label = Tr(param.name.c_str());
			switch (param.kind) {
			case ParamKind::Float: track(ImGui::DragFloat(label, &v.x, 0.01f)); break;
			case ParamKind::Vector3: track(ImGui::DragFloat3(label, &v.x, 0.01f)); break;
			case ParamKind::Color: track(ImGui::ColorEdit4(label, &v.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float)); break;
			case ParamKind::Choice: {
				int index = static_cast<int>(v.x);
				if (ImGui::BeginCombo(label, Tr(param.choices[std::clamp(index, 0, static_cast<int>(param.choices.size()) - 1)].c_str()))) {
					for (int i = 0; i < static_cast<int>(param.choices.size()); ++i) {
						if (ImGui::Selectable(Tr(param.choices[i].c_str()), i == index)) {
							v.x = static_cast<float>(i);
							edited = finished = true;
						}
					}
					ImGui::EndCombo();
				}
				break;
			}
			case ParamKind::Curve:
			case ParamKind::Gradient: {
				ImGui::TextUnformatted(label);
				if (DrawKeyEditor(*node, param, finished)) edited = true;
				break;
			}
			case ParamKind::Parameter: {
				std::string& chosen = node->texts[param.name];
				if (ImGui::BeginCombo(label, chosen.empty() ? Tr("(choose)") : chosen.c_str())) {
					for (const GraphParameter& p : m.graph.parameters) {
						if (ImGui::Selectable(p.name.c_str(), p.name == chosen)) {
							chosen = p.name;
							edited = finished = true;
						}
					}
					if (m.graph.parameters.empty()) ImGui::TextDisabled("%s", Tr("Add a parameter in the Parameters list first."));
					ImGui::EndCombo();
				}
				break;
			}
			case ParamKind::File: {
				// A project file with the parameter's ending (VAT bounds .json): pick it or drop it from the Project panel
				const std::string path = node->texts[param.name];
				const std::string shown = path.empty() ? std::string(Tr("(choose)")) : std::filesystem::path(path).filename().string();
				if (ImGui::BeginCombo(label, shown.c_str())) {
					std::vector<std::string> files;
					for (const std::string& guid : AssetDb().AllGuids()) {
						if (std::string file = AssetDb().PathForGuid(guid); file.ends_with(param.extension) && !GraphDomainForFile(file)) files.push_back(std::move(file));
					}
					std::sort(files.begin(), files.end());
					for (const std::string& file : files) {
						if (ImGui::Selectable(file.c_str(), file == path)) {
							SetMaterialTexture(*node, param.name, file); // also keeps its GUID
							edited = finished = true;
						}
					}
					ImGui::EndCombo();
				}
				if (ImGui::BeginDragDropTarget()) {
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("RIZE_ASSET_PATH")) {
						const std::string dropped = AssetDb().ToAssetPath(static_cast<const char*>(payload->Data));
						if (!dropped.empty() && dropped.ends_with(param.extension)) {
							SetMaterialTexture(*node, param.name, dropped);
							edited = finished = true;
						}
					}
					ImGui::EndDragDropTarget();
				}
				break;
			}
			case ParamKind::Text: {
				std::string& text = node->texts[param.name];
				char buffer[128] = {};
				strncpy_s(buffer, text.c_str(), _TRUNCATE);
				if (ImGui::InputText(label, buffer, sizeof(buffer))) {
					text = buffer;
					edited = true;
				}
				if (ImGui::IsItemDeactivatedAfterEdit()) finished = true;
				break;
			}
			case ParamKind::Code: {
				// HLSL typed here: saved (and recompiled) once typing stops, like every other value
				std::string& text = node->texts[param.name];
				ImGui::TextUnformatted(label);
				const auto resize = [](ImGuiInputTextCallbackData* data) {
					if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
						auto* s = static_cast<std::string*>(data->UserData);
						s->resize(static_cast<size_t>(data->BufTextLen));
						data->Buf = s->data();
					}
					return 0;
				};
				track(ImGui::InputTextMultiline("##code", text.data(), text.capacity() + 1, ImVec2(-1.0f, ImGui::GetTextLineHeight() * 12.0f),
					ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackResize, resize, &text));
				ImGui::TextDisabled("%s", Tr("Inputs A, B, C, D. Write the result to Out (float4)."));
				break;
			}
			case ParamKind::Texture: {
				const std::string path = node->texts[param.name];
				const std::string shown = path.empty() ? std::string(Tr("Emitter texture")) : std::filesystem::path(path).filename().string();
				if (ImGui::BeginCombo(label, shown.c_str())) {
					if (ImGui::Selectable(Tr("Emitter texture"), path.empty())) {
						SetMaterialTexture(*node, param.name, "");
						edited = finished = true;
					}
					for (const std::string& texture : ProjectTextures(currentProjectRoot_)) {
						if (ImGui::Selectable(texture.c_str(), texture == path)) {
							SetMaterialTexture(*node, param.name, texture);
							edited = finished = true;
						}
					}
					ImGui::EndCombo();
				}
				// Textures can also be dropped here from the Project panel
				if (ImGui::BeginDragDropTarget()) {
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("RIZE_ASSET_PATH")) {
						const std::string dropped = AssetDb().ToAssetPath(static_cast<const char*>(payload->Data));
						if (!dropped.empty()) {
							SetMaterialTexture(*node, param.name, dropped);
							edited = finished = true;
						}
					}
					ImGui::EndDragDropTarget();
				}
				break;
			}
			}
			if (!param.tooltip.empty()) ImGui::SetItemTooltip("%s", Tr(param.tooltip.c_str()));
			ImGui::PopID();
		}
		bool anyFree = false;
		for (const PinDef& pin : def->inputs) {
			if (m.graph.LinkInto(node->id, pin.name)) continue;
			if (!anyFree) ImGui::SeparatorText(Tr("Inputs"));
			anyFree = true;
			ImGui::PushID(pin.name.c_str());
			const char* label = Tr(pin.name.c_str());
			if (!PinDefaultExpr(pin, domain).empty()) {
				ImGui::TextUnformatted(std::format("{}: {}", label, Tr(PinDefaultLabel(pin, domain).c_str())).c_str());
				ImGui::SetItemTooltip("%s", Tr("Connect a node to this input to change it."));
			} else {
				Vector4& v = node->values.try_emplace(pin.name, pin.defaultValue).first->second;
				switch (pin.type) {
				case PinType::Float2: track(ImGui::DragFloat2(label, &v.x, 0.01f)); break;
				case PinType::Float3: track(ImGui::DragFloat3(label, &v.x, 0.01f)); break;
				case PinType::Float4: track(ImGui::ColorEdit4(label, &v.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float)); break;
				default: track(ImGui::DragFloat(label, &v.x, 0.01f)); break;
				}
				if (!pin.tooltip.empty()) ImGui::SetItemTooltip("%s", Tr(pin.tooltip.c_str()));
			}
			ImGui::PopID();
		}
		if (node->type == "Shader Function") {
			// The file: open it in the code tab, or start one from a template with this node's function
			const std::string file = node->texts["File"];
			ImGui::BeginDisabled(file.empty());
			if (ImGui::Button(TrId("Edit Shader File"))) OpenShaderFile(file);
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::Button(TrId("New Shader File"))) {
				const std::string function = node->texts["Function"];
				if (const std::string path = CreateShaderFile(function.empty() ? std::string("Effect") : function, function); !path.empty()) {
					SetMaterialTexture(*node, "File", path); // also keeps its GUID
					edited = finished = true;
					OpenShaderFile(path);
				}
			}
			ImGui::SetItemTooltip("%s", Tr("Makes Assets/Shaders/<function>.hlsl with this function and opens it"));
		}
		if (finished) m.Commit();
		else if (edited) materialValueEditing_ = true;
		if (materialValueEditing_ && !ImGui::IsAnyItemActive()) {
			materialValueEditing_ = false;
			m.Commit();
		}
		ImGui::Spacing();
		if (!m.IsOutputNode(node->id) && ImGui::Button(TrId("Delete Node"))) m.DeleteSelection();
	}
#endif
}
