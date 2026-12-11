#include "EditorSuiteInternal.h"
#include "SceneJson.h"

using SceneJson::Json;

namespace {
constexpr const char* kPbrMaterialComponent = "PBR Material";

const std::vector<ComponentField>& MaterialFields()
{
	return ComponentRegistry::Get().Find(kPbrMaterialComponent)->fields;
}

bool SameValues(const PbrMaterialComponent& a, const PbrMaterialComponent& b)
{
	return a.metallic == b.metallic && a.roughness == b.roughness && a.normalStrength == b.normalStrength &&
		a.emissive.x == b.emissive.x && a.emissive.y == b.emissive.y && a.emissive.z == b.emissive.z &&
		a.emissiveStrength == b.emissiveStrength && std::strcmp(a.albedoMap, b.albedoMap) == 0 &&
		std::strcmp(a.normalMap, b.normalMap) == 0 && std::strcmp(a.ormMap, b.ormMap) == 0 && std::strcmp(a.emissiveMap, b.emissiveMap) == 0;
}

void CopyValues(const PbrMaterialComponent& from, PbrMaterialComponent& to)
{
	char keep[sizeof(to.material)];
	std::memcpy(keep, to.material, sizeof(keep));
	to = from;
	std::memcpy(to.material, keep, sizeof(keep));
}
}

void EditorSuite::RegisterMaterialComponent()
{
	if (ComponentRegistry::Get().Find(kPbrMaterialComponent)) return;
	ComponentInfo& mesh = RegisterDataComponent<MeshMaterialComponent>(kMeshMaterialComponent, "Rendering", {
		RIZE_FIELD(MeshMaterialComponent, graph, ComponentFieldType::Asset, 0.0f, 0.0f),
		RIZE_FIELD(MeshMaterialComponent, parameters, ComponentFieldType::Text, 0.0f, 0.0f),
		RIZE_FIELD(MeshMaterialComponent, speed, ComponentFieldType::Float, -10.0f, 10.0f),
		RIZE_FIELD(MeshMaterialComponent, loop, ComponentFieldType::Bool, 0.0f, 0.0f),
		RIZE_FIELD(MeshMaterialComponent, playOnAwake, ComponentFieldType::Bool, 0.0f, 0.0f),
		RIZE_FIELD(MeshMaterialComponent, randomStartOffset, ComponentFieldType::Bool, 0.0f, 0.0f) });
	mesh.fields[1].hidden = true; // drawn as one row per parameter below
	mesh.fields[2].tooltip = "VAT playback speed (1 = as baked, negative = backwards).";
	mesh.fields[3].tooltip = "VAT: start over at the end (else it stops on the last frame).";
	mesh.fields[4].tooltip = "VAT: plays when Play starts (else a script or the Timeline starts it).";
	mesh.fields[5].tooltip = "VAT: each object starts at another point, so copies do not move in step.";
	mesh.fields[0].tooltip = "A mesh graph (.vfxmesh.json) that draws this object's surface.\nThe Mesh Renderer and PBR Material values stay saved: remove the graph to get them back.";
	mesh.drawExtra = [](EditorSuite& s, GameObject& obj, ComponentData& data) {
#ifdef USE_IMGUI
		auto& meshMaterial = *static_cast<MeshMaterialComponent*>(data.Data());
		ImGui::PushID("MeshMaterialRows");
		if (meshMaterial.graph[0] != '\0') {
			if (ImGui::Button(TrId("Edit Graph"))) {
				s.OpenMaterialGraph(meshMaterial.graph);
				s.showMaterialGraph_ = true;
			}
			ImGui::SetItemTooltip("%s", Tr("Opens this mesh graph in the graph window"));
			ImGui::SameLine();
			const EffectMaterialEntry* entry = s.GetMeshMaterial(meshMaterial.graph);
			if (entry && !entry->ok) {
				ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", Tr("Mesh graph has problems: the normal look is shown"));
				if (!entry->errors.empty()) ImGui::SetItemTooltip("%s", entry->errors.front().message.c_str());
				ImGui::SameLine();
			}
			ImGui::NewLine();
			if (const std::string problem = s.MeshMaterialProblem(obj); !problem.empty()) {
				ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1.0f), "%s", Tr(problem.c_str()));
			}
			if (entry && entry->ok) {
				s.DrawGraphParameterRows(meshMaterial.parameters, sizeof(meshMaterial.parameters), entry->parameters,
					Tr("A parameter of the mesh graph. Scripts: SetEffectParameter(name, value). Timeline: Key Parameter."));
			}
		}
		ImGui::SetNextItemWidth(170.0f);
		if (ImGui::BeginCombo(TrId("##NewMeshMaterial"), Tr("New Mesh Material..."))) {
			for (const char* t : kMeshTemplates) {
				if (!ImGui::Selectable(Tr(t))) continue;
				const std::string path = s.CreateGraphFile(GraphKind::Mesh, obj.name, t);
				if (path.empty()) continue;
				strncpy_s(meshMaterial.graph, path.c_str(), _TRUNCATE);
				s.isSceneDirty_ = true;
				s.PushUndoSnapshot();
				s.OpenMaterialGraph(path);
				s.showMaterialGraph_ = true;
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("%s", Tr("Makes a mesh graph from a template, gives it to this object and opens it in the graph window"));
		ImGui::PopID();
#else
		(void)s;
		(void)obj;
		(void)data;
#endif
	};
	const auto asset = [](const char* name, size_t offset, const char* tooltip) {
		return ComponentField{ name, ComponentFieldType::Asset, offset, 260, 0.0f, 0.0f, tooltip };
	};
	ComponentInfo& info = RegisterDataComponent<PbrMaterialComponent>(kPbrMaterialComponent, "Rendering", {
		asset("material", offsetof(PbrMaterialComponent, material), "Shared material asset (.material.json). Empty = the values below belong to this object."),
		RIZE_FIELD(PbrMaterialComponent, metallic, ComponentFieldType::Float, 0.0f, 1.0f),
		RIZE_FIELD(PbrMaterialComponent, roughness, ComponentFieldType::Float, 0.0f, 1.0f),
		RIZE_FIELD(PbrMaterialComponent, normalStrength, ComponentFieldType::Float, 0.0f, 2.0f),
		RIZE_FIELD(PbrMaterialComponent, emissive, ComponentFieldType::Color, 0.0f, 0.0f),
		RIZE_FIELD(PbrMaterialComponent, emissiveStrength, ComponentFieldType::Float, 0.0f, 100.0f),
		asset("albedoMap", offsetof(PbrMaterialComponent, albedoMap), "Color texture. Empty = the object's texture."),
		asset("normalMap", offsetof(PbrMaterialComponent, normalMap), "Normal map (green up). Empty = the model's own."),
		asset("ormMap", offsetof(PbrMaterialComponent, ormMap), "R occlusion, G roughness, B metallic; multiplied with the values above. Empty = the model's own."),
		asset("emissiveMap", offsetof(PbrMaterialComponent, emissiveMap), "Glow texture. Empty = the model's own.") });
	info.drawExtra = [](EditorSuite& s, GameObject& obj, ComponentData& data) {
#ifdef USE_IMGUI
		auto& material = *static_cast<PbrMaterialComponent*>(data.Data());
		if (material.material[0] == '\0') {
			if (ImGui::Button(TrId("Save As Material Asset"))) s.SaveMaterialAsset(obj, material);
			return;
		}
		// Edits go to the asset, so every object using it follows. The file is written once the widget is released.
		s.SyncMaterialAsset(material, !ImGui::IsAnyItemActive());
#else
		(void)s; (void)obj; (void)data;
#endif
	};
}

void EditorSuite::SyncMaterialAsset(const PbrMaterialComponent& material, bool writeNow)
{
	if (sceneState_ != EditorSceneState::Edit) return;
	const auto entry = materialAssets_.find(material.material);
	if (entry == materialAssets_.end()) return;
	if (!SameValues(entry->second.values, material)) {
		entry->second.values = material;
		entry->second.dirty = true;
	}
	if (entry->second.dirty && writeNow) {
		entry->second.dirty = false;
		WriteMaterialAssetFile(material.material, material);
	}
}

bool EditorSuite::WriteMaterialAssetFile(const std::string& assetPath, const PbrMaterialComponent& values)
{
	Json root = Json::object();
	const auto* base = reinterpret_cast<const unsigned char*>(&values);
	for (const ComponentField& field : MaterialFields()) {
		const void* ptr = base + field.offset;
		if (std::strcmp(field.name, "material") == 0) continue;
		if (field.type == ComponentFieldType::Float) root[field.name] = SceneJson::Num(*static_cast<const float*>(ptr));
		else if (field.type == ComponentFieldType::Color) root[field.name] = SceneJson::Arr(*static_cast<const Vector3*>(ptr));
		else if (field.type == ComponentFieldType::Asset) {
			const std::string text(static_cast<const char*>(ptr));
			root[field.name] = text;
			if (const std::string guid = text.empty() ? std::string() : AssetDb().GuidForPath(text); !guid.empty()) root[std::string(field.name) + "Guid"] = guid;
		}
	}
	// currentProjectRoot_ / path: it may be a new file, and ResolveAssetPath only finds existing ones
	if (!WriteProjectFile(currentProjectRoot_ / std::filesystem::path(assetPath), root.dump(2))) {
		LogMessage("[Material] Could not write " + assetPath, 2);
		return false;
	}
	return true;
}

void EditorSuite::SaveMaterialAsset(GameObject& obj, PbrMaterialComponent& material)
{
	std::error_code ec;
	const std::filesystem::path folder = currentProjectRoot_ / "Assets" / "Materials";
	std::filesystem::create_directories(folder, ec);
	std::string assetPath;
	for (int i = 0; assetPath.empty(); ++i) {
		const std::string name = obj.name + (i == 0 ? "" : " " + std::to_string(i)) + ".material.json";
		if (!std::filesystem::exists(folder / std::filesystem::path(name), ec)) assetPath = "Assets/Materials/" + name;
	}
	if (!WriteMaterialAssetFile(assetPath, material)) return;
	AssetDb().Refresh();
	strncpy_s(material.material, assetPath.c_str(), _TRUNCATE);
	materialAssets_[assetPath] = { material, false };
	isSceneDirty_ = true;
	PushUndoSnapshot();
}

const PbrMaterialComponent* EditorSuite::FindMaterialAsset(const std::string& assetPath)
{
	if (const auto found = materialAssets_.find(assetPath); found != materialAssets_.end()) {
		return found->second.failed ? nullptr : &found->second.values;
	}
	MaterialAssetEntry entry;
	std::ifstream file{ currentProjectRoot_ / std::filesystem::path(assetPath) };
	std::optional<Json> parsed;
	if (file) parsed = SceneJson::Parse(std::string(std::istreambuf_iterator<char>(file), {}));
	if (!parsed) {
		LogMessage("[Material] Could not read " + assetPath, 1);
		entry.failed = true; // asked for every frame: complain once
		materialAssets_.emplace(assetPath, entry);
		return nullptr;
	}
	const Json& root = *parsed;
	auto* base = reinterpret_cast<unsigned char*>(&entry.values);
	for (const ComponentField& field : MaterialFields()) {
		void* ptr = base + field.offset;
		if (std::strcmp(field.name, "material") == 0) continue;
		if (field.type == ComponentFieldType::Float) SceneJson::Read(root, field.name, *static_cast<float*>(ptr));
		else if (field.type == ComponentFieldType::Color) SceneJson::Read(root, field.name, *static_cast<Vector3*>(ptr));
		else if (field.type == ComponentFieldType::Asset) {
			std::string text;
			SceneJson::Read(root, field.name, text);
			std::string guid;
			if (SceneJson::Read(root, (std::string(field.name) + "Guid").c_str(), guid)) {
				if (const std::string current = AssetDb().PathForGuid(guid); !current.empty()) text = current;
			}
			strncpy_s(static_cast<char*>(ptr), field.size, text.c_str(), _TRUNCATE);
		}
	}
	return &materialAssets_.emplace(assetPath, entry).first->second.values;
}

uint32_t EditorSuite::LoadMaterialTexture(const char* assetPath, bool linear)
{
	if (!assetPath || assetPath[0] == '\0') return 0;
	const std::string key = std::string(assetPath) + (linear ? "|linear" : "");
	if (const auto found = materialTextures_.find(key); found != materialTextures_.end()) return found->second;
	const std::string resolved = ResolveAssetPath(assetPath);
	std::error_code ec;
	const uint32_t handle = std::filesystem::exists(resolved, ec) ? TextureManager::GetInstance()->LoadTexture(resolved, linear) : 0;
	materialTextures_[key] = handle; // a missing file is remembered too: this runs for every draw
	return handle;
}

MeshGraphConstants EditorSuite::MeshMaterialConstants(uint32_t objectId, MeshMaterialComponent& meshMaterial, const EffectMaterialEntry& graph)
{
	MeshGraphConstants constants;
	const auto values = ResolveGraphParameterValues(graph.parameters, meshMaterial.parsedParameters.Get(meshMaterial.parameters),
		GraphParameterOverrides(objectId, kMeshMaterialComponent));
	for (size_t i = 0; i < values.size() && i < std::size(constants.params); ++i) constants.params[i] = values[i];
	float objectRandom = 0.0f;
	if (graph.usesObjectRandom) {
		uint32_t h = objectId * 747796405u + 2891336453u;
		h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
		h = (h >> 22u) ^ h;
		objectRandom = static_cast<float>(h >> 8u) / 16777215.0f;
	}
	constants.vat = { static_cast<float>(meshMaterial.vatTime), meshMaterial.loop ? 1.0f : 0.0f, 1.0f, objectRandom };
	return constants;
}

void EditorSuite::UpdateMeshMaterials(float deltaTime)
{
	for (GameObject& obj : gameObjects_) {
		auto* m = obj.components.Empty() ? nullptr : obj.components.Get<MeshMaterialComponent>(kMeshMaterialComponent);
		if (!m || m->graph[0] == '\0') continue;
		if (!m->vatStarted) {
			m->vatStarted = true;
			m->vatPlaying = m->playOnAwake;
			m->vatTime = 0.0;
			if (m->randomStartOffset) {
				// The same object starts at the same point every session: a hash of its id, not a random number
				const EffectMaterialEntry* graph = GetMeshMaterial(m->graph);
				const uint32_t h = (obj.id * 2654435761u) ^ (obj.id >> 7);
				if (graph && graph->ok) m->vatTime = (h % 10007u) / 10007.0 * graph->vatDuration;
			}
		}
		if (m->vatPlaying) m->vatTime += static_cast<double>(deltaTime) * m->speed;
	}
}

MeshMaterialComponent* EditorSuite::VatPlayback(uint32_t objectId)
{
	GameObject* obj = FindGameObjectById(objectId, false);
	auto* m = obj && !obj->components.Empty() ? obj->components.Get<MeshMaterialComponent>(kMeshMaterialComponent) : nullptr;
	if (!m || m->graph[0] == '\0') return nullptr;
	const EffectMaterialEntry* graph = GetMeshMaterial(m->graph);
	if (!graph || !graph->ok || graph->vatDuration <= 0.0f) return nullptr;
	if (!m->vatStarted) { // a script or the Timeline takes over from playOnAwake
		m->vatStarted = true;
		m->vatPlaying = m->playOnAwake;
	}
	return m;
}

std::string EditorSuite::MeshMaterialProblem(const GameObject& obj)
{
	const auto* m = obj.components.Empty() ? nullptr : obj.components.Get<MeshMaterialComponent>(kMeshMaterialComponent);
	if (!m || m->graph[0] == '\0') return {};
	const EffectMaterialEntry* graph = GetMeshMaterial(m->graph);
	if (!graph || !graph->ok || graph->vatDuration <= 0.0f) return {};
	const Model* model = ResolveMeshModel(obj);
	if (!model) return {};
	if (model->HasBones()) return "VAT does not move skinned meshes: this object has bones.";
	if (!model->HasUV2()) return "VAT needs a mesh with a second UV set (the VAT index): this model has none, so it does not move.";
	return {};
}

bool EditorSuite::ApplyPbrMaterial(GameObject& obj, Material& material, MaterialMaps& maps, uint32_t& albedoHandle)
{
	PbrMaterialComponent* pbr = obj.components.Empty() ? nullptr : obj.components.Get<PbrMaterialComponent>(kPbrMaterialComponent);
	if (!pbr) return false;
	if (pbr->material[0] != '\0') {
		if (const PbrMaterialComponent* shared = FindMaterialAsset(pbr->material)) CopyValues(*shared, *pbr);
	}
	material.lightingType = 6;
	material.metallic = pbr->metallic;
	material.roughness = pbr->roughness;
	material.normalStrength = pbr->normalStrength;
	material.emissiveColor = pbr->emissive;
	material.emissiveStrength = pbr->emissiveStrength;
	if (const uint32_t albedo = LoadMaterialTexture(pbr->albedoMap, false)) albedoHandle = albedo;
	maps.normal = LoadMaterialTexture(pbr->normalMap, true);
	maps.orm = LoadMaterialTexture(pbr->ormMap, true);
	maps.emissive = LoadMaterialTexture(pbr->emissiveMap, false);
	return true;
}
