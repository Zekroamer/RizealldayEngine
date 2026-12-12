#include "EditorSuiteInternal.h"
#include "SceneJson.h"
#include "math/StylizedMath.h"

using SceneJson::Json;

namespace {
const std::vector<ComponentField>& MaterialFields()
{
	return ComponentRegistry::Get().Find(kPbrMaterialComponent)->fields;
}

bool SameValues(const PbrMaterialComponent& a, const PbrMaterialComponent& b)
{
	return a.metallic == b.metallic && a.roughness == b.roughness && a.normalStrength == b.normalStrength &&
		a.emissive.x == b.emissive.x && a.emissive.y == b.emissive.y && a.emissive.z == b.emissive.z &&
		a.emissiveStrength == b.emissiveStrength &&
		a.subsurface == b.subsurface &&
		a.subsurfaceColor.x == b.subsurfaceColor.x && a.subsurfaceColor.y == b.subsurfaceColor.y && a.subsurfaceColor.z == b.subsurfaceColor.z &&
		std::strcmp(a.albedoMap, b.albedoMap) == 0 &&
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
		ComponentField{ "subsurface", ComponentFieldType::Float, offsetof(PbrMaterialComponent, subsurface), sizeof(float), 0.0f, 1.0f,
			"Screen-space subsurface scattering strength for skin, wax, leaves or jelly (0 = off)." },
		ComponentField{ "subsurfaceColor", ComponentFieldType::Color, offsetof(PbrMaterialComponent, subsurfaceColor), sizeof(Vector3), 0.0f, 0.0f,
			"Per-channel scatter colour (red scatters farthest in skin)." },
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

	static const char* const kStylizedParts[] = { "Body", "Face", "Hair", "Eye" };
	static const char* const kKeyLightModes[] = { "Scene Sun", "Follow Camera" };
	static const char* const kStrandAxes[] = { "Tangent", "Bitangent" };
	static const char* const kMatcapBlends[] = { "Add", "Multiply" };

	auto choiceField = [](const char* name, size_t offset, const char* const* choices, int count, const char* tooltip) {
		ComponentField f{ name, ComponentFieldType::Int, offset, sizeof(int), 0.0f, static_cast<float>(count - 1), tooltip };
		f.choices = choices;
		f.choiceCount = count;
		return f;
	};
	auto tipField = [](ComponentField f, const char* tooltip) {
		f.tooltip = tooltip;
		return f;
	};

	ComponentInfo& stylized = RegisterDataComponent<StylizedMaterialComponent>(kStylizedMaterialComponent, "Rendering", {
		choiceField("part", offsetof(StylizedMaterialComponent, part), kStylizedParts, 4, "Character part shading mode (Body / Face / Hair / Eye)."),
		choiceField("keyLightMode", offsetof(StylizedMaterialComponent, keyLightMode), kKeyLightModes, 2, "Scene Sun uses the first enabled directional light; Follow Camera rotates with the active camera."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, keyYaw, ComponentFieldType::Float, -180.0f, 180.0f), "Horizontal angle of the camera-following key light (degrees)."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, keyPitch, ComponentFieldType::Float, -89.0f, 89.0f), "Vertical angle of the camera-following key light (degrees)."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, keyColor, ComponentFieldType::Color, 0.0f, 0.0f), "Colour of the camera-following key light."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, keyIntensity, ComponentFieldType::Float, 0.0f, 10.0f), "Brightness of the camera-following key light."),

		tipField(RIZE_FIELD(StylizedMaterialComponent, shadowTint, ComponentFieldType::Color, 0.0f, 0.0f), "Ramp colour on the shadow side (never pure black)."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, midTint, ComponentFieldType::Color, 0.0f, 0.0f), "Ramp colour in the middle cel band."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, litTint, ComponentFieldType::Color, 0.0f, 0.0f), "Ramp colour on the fully lit side."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, shadowToMid, ComponentFieldType::Float, -1.0f, 1.0f), "N.L threshold between Shadow Tint and Mid Tint."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, midToLit, ComponentFieldType::Float, -1.0f, 1.0f), "N.L threshold between Mid Tint and Lit Tint."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, softness, ComponentFieldType::Float, 0.001f, 0.5f), "Smoothing width across ramp band boundaries."),
		asset("rampTexture", offsetof(StylizedMaterialComponent, rampTexture), "Optional colour ramp texture (horizontal N.L). Replaces the analytic 3-tone ramp when set."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, rampRow, ComponentFieldType::Float, 0.0f, 1.0f), "Vertical V coordinate sampled on Ramp Texture."),

		tipField(RIZE_FIELD(StylizedMaterialComponent, receiveShadow, ComponentFieldType::Bool, 0.0f, 0.0f), "Pushes N.L toward the shadow side in cast shadows instead of multiplying to black."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, terminatorColor, ComponentFieldType::Color, 0.0f, 0.0f), "Warm colour added along the shadow/mid terminator band."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, terminatorStrength, ComponentFieldType::Float, 0.0f, 4.0f), "Intensity of the warm terminator band."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, terminatorWidth, ComponentFieldType::Float, 0.0f, 1.0f), "Width of the warm terminator band around Shadow To Mid."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, rimColor, ComponentFieldType::Color, 0.0f, 0.0f), "Silhouette rim highlight colour."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, rimStrength, ComponentFieldType::Float, 0.0f, 4.0f), "Intensity of the silhouette rim highlight."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, rimWidth, ComponentFieldType::Float, 0.0f, 1.0f), "Angular width of the rim band along the silhouette."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, rimPower, ComponentFieldType::Float, 0.1f, 16.0f), "Sharpness exponent applied to the rim band."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, rimLightAlign, ComponentFieldType::Float, 0.0f, 1.0f), "0 = rim all around silhouette; 1 = rim strongest on the lit side."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, ambientStrength, ComponentFieldType::Float, 0.0f, 2.0f), "Small flat ambient and sky light multiplier so characters fit the scene."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, flattenHighlights, ComponentFieldType::Float, 0.0f, 1.0f), "Reduces painted-in specular highlights on albedo textures by comparing against a low mip."),

		// Face fields (Ticket 07)
		asset("sdfTexture", offsetof(StylizedMaterialComponent, sdfTexture), "Face shadow SDF map (bright = lit sooner). Empty = fall back to Body shading."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, faceRight, ComponentFieldType::Vector3, 0.0f, 0.0f), "Local right axis of the face mesh (default +X)."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, faceForward, ComponentFieldType::Vector3, 0.0f, 0.0f), "Local forward axis of the face mesh (default +Z)."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, flipForward, ComponentFieldType::Bool, 0.0f, 0.0f), "Flips Face Forward for models authored facing -Z."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, sdfBias, ComponentFieldType::Float, -0.5f, 0.5f), "Shifts the SDF shadow threshold lighter or darker."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, sdfSoftness, ComponentFieldType::Float, 0.001f, 0.5f), "Edge softness of the face SDF shadow transition."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, headBone, ComponentFieldType::Text, 0.0f, 0.0f), "Optional head bone name so face shadows follow skeletal head rotation."),

		// Hair fields (Ticket 08)
		asset("shiftTexture", offsetof(StylizedMaterialComponent, shiftTexture), "Greyscale strand shift map (0.5 = neutral) for breaking up the hair angel ring."),
		choiceField("strandAxis", offsetof(StylizedMaterialComponent, strandAxis), kStrandAxes, 2, "Mesh tangent-frame axis running along the hair strands."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, highlightColor, ComponentFieldType::Color, 0.0f, 0.0f), "Colour of the Kajiya-Kay hair highlight bands."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, primaryExponent, ComponentFieldType::Float, 1.0f, 512.0f), "Sharpness of the primary hair highlight band."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, primaryStrength, ComponentFieldType::Float, 0.0f, 4.0f), "Intensity of the primary hair highlight band."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, secondaryExponent, ComponentFieldType::Float, 1.0f, 512.0f), "Sharpness of the shifted secondary hair highlight band."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, secondaryStrength, ComponentFieldType::Float, 0.0f, 4.0f), "Intensity of the shifted secondary hair highlight band."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, strandShift, ComponentFieldType::Float, -1.0f, 1.0f), "Constant offset shifting the primary hair highlight along the normal."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, secondaryShift, ComponentFieldType::Float, -1.0f, 1.0f), "Additional normal shift for the secondary hair highlight."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, highlightMaskByLight, ComponentFieldType::Float, 0.0f, 1.0f), "0 = highlight visible in shadow; 1 = fades out on the shadow side."),

		// Eye fields (Ticket 09)
		asset("matcapTexture", offsetof(StylizedMaterialComponent, matcapTexture), "MatCap sphere texture for glossy eye reflections."),
		choiceField("matcapBlend", offsetof(StylizedMaterialComponent, matcapBlend), kMatcapBlends, 2, "How the MatCap texture combines with the eye colour."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, matcapStrength, ComponentFieldType::Float, 0.0f, 4.0f), "Strength of the MatCap reflection on the eye."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, irisDepth, ComponentFieldType::Float, 0.0f, 0.5f), "Parallax refraction depth inside the iris circle."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, irisCenter, ComponentFieldType::Vector3, 0.0f, 1.0f), "UV centre (X, Y) of the iris circle for parallax shift."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, irisRadius, ComponentFieldType::Float, 0.0f, 1.0f), "UV radius of the iris parallax region."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, eyeShadowDim, ComponentFieldType::Float, 0.0f, 1.0f), "How much cast shadows gently dim the eye (0 = always full lit tint)."),

		// Contact shadows (Ticket 11)
		tipField(RIZE_FIELD(StylizedMaterialComponent, contactShadow, ComponentFieldType::Bool, 0.0f, 0.0f), "Marches 8 steps toward the key light against the character depth prepass for fine close-range shadows."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, contactShadowCaster, ComponentFieldType::Bool, 0.0f, 0.0f), "Renders this stylized object into the character depth prepass so it casts contact shadows."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, contactLength, ComponentFieldType::Float, 0.01f, 2.0f), "World-space distance the contact shadow ray marches toward the key light."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, contactThickness, ComponentFieldType::Float, 0.005f, 1.0f), "Maximum depth difference (world units) for a character depth sample to count as an occluder."),
		// Ambient occlusion strength (Ticket 16)
		tipField(RIZE_FIELD(StylizedMaterialComponent, aoStrength, ComponentFieldType::Float, 0.0f, 1.0f), "How much screen-space ambient occlusion darkens this stylized surface (0 = none)."),
		// Screen-space subsurface scattering (Ticket 22)
		tipField(RIZE_FIELD(StylizedMaterialComponent, subsurface, ComponentFieldType::Float, 0.0f, 1.0f), "Screen-space subsurface scattering strength for skin, wax, leaves or jelly (0 = off)."),
		tipField(RIZE_FIELD(StylizedMaterialComponent, subsurfaceColor, ComponentFieldType::Color, 0.0f, 0.0f), "Per-channel scatter colour (red scatters farthest in skin).")
	});
	stylized.fieldShown = [](const void* data, const ComponentField& field) {
		const auto* st = static_cast<const StylizedMaterialComponent*>(data);
		const std::string_view n = field.name;
		if (n == "keyYaw" || n == "keyPitch" || n == "keyColor" || n == "keyIntensity") {
			return st->keyLightMode == static_cast<int>(StylizedKeyLightMode::FollowCamera);
		}
		if (n == "contactLength" || n == "contactThickness") {
			return st->contactShadow;
		}
		if (n == "sdfTexture" || n == "faceRight" || n == "faceForward" || n == "flipForward" || n == "sdfBias" || n == "sdfSoftness" || n == "headBone") {
			return st->part == static_cast<int>(StylizedPart::Face);
		}
		if (n == "shiftTexture" || n == "strandAxis" || n == "highlightColor" || n == "primaryExponent" || n == "primaryStrength" ||
			n == "secondaryExponent" || n == "secondaryStrength" || n == "strandShift" || n == "secondaryShift" || n == "highlightMaskByLight") {
			return st->part == static_cast<int>(StylizedPart::Hair);
		}
		if (n == "matcapTexture" || n == "matcapBlend" || n == "matcapStrength" || n == "irisDepth" || n == "irisCenter" || n == "irisRadius" || n == "eyeShadowDim") {
			return st->part == static_cast<int>(StylizedPart::Eye);
		}
		return true;
	};

	RegisterDataComponent<FogVolumeComponent>(kFogVolumeComponent, "Rendering", {
		tipField(RIZE_FIELD(FogVolumeComponent, color, ComponentFieldType::Color, 0.0f, 0.0f), "Scattering colour of fog inside this volume box."),
		tipField(RIZE_FIELD(FogVolumeComponent, density, ComponentFieldType::Float, 0.0f, 5.0f), "Extra fog extinction density injected inside this box when Volumetric Fog is enabled."),
		tipField(RIZE_FIELD(FogVolumeComponent, edgeFade, ComponentFieldType::Float, 0.0f, 0.5f), "Soft falloff width near the box walls (0 = hard box edge, 0.5 = fades from centre).")
	});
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
	constants.shell = { static_cast<float>(graph.shellLayers), graph.shellLength, 0.0f, 0.0f };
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
	material.subsurface = std::clamp(pbr->subsurface, 0.0f, 1.0f);
	if (const uint32_t albedo = LoadMaterialTexture(pbr->albedoMap, false)) albedoHandle = albedo;
	maps.normal = LoadMaterialTexture(pbr->normalMap, true);
	maps.orm = LoadMaterialTexture(pbr->ormMap, true);
	maps.emissive = LoadMaterialTexture(pbr->emissiveMap, false);
	return true;
}

bool EditorSuite::ApplyStylizedMaterial(GameObject& obj, Material& material, MaterialMaps& maps, const Camera& camera)
{
	const StylizedMaterialComponent* st = obj.components.Empty() ? nullptr : obj.components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
	if (!st) return false;

	material.lightingType = 7;

	// Compute key light direction (unit vector pointing TOWARD the light) and colour * intensity
	Vector3 keyDir{ 0.5f, 1.0f, 0.5f };
	Vector3 keyColor{ 1.0f, 1.0f, 1.0f };
	if (st->keyLightMode == static_cast<int>(StylizedKeyLightMode::FollowCamera)) {
		const Matrix4x4& view = camera.GetViewMatrix();
		Vector3 camRight{ view.m[0][0], view.m[1][0], view.m[2][0] };
		Vector3 camUp{ view.m[0][1], view.m[1][1], view.m[2][1] };
		Vector3 camFwd{ view.m[0][2], view.m[1][2], view.m[2][2] };
		auto safeNorm = [](const Vector3& v, const Vector3& fb) -> Vector3 {
			const float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
			return l > 1e-6f ? Vector3{ v.x / l, v.y / l, v.z / l } : fb;
		};
		camRight = safeNorm(camRight, { 1.0f, 0.0f, 0.0f });
		camUp = safeNorm(camUp, { 0.0f, 1.0f, 0.0f });
		camFwd = safeNorm(camFwd, { 0.0f, 0.0f, 1.0f });
		constexpr float kDegToRad = 0.01745329252f;
		const float yaw = st->keyYaw * kDegToRad;
		const float pitch = st->keyPitch * kDegToRad;
		const float cp = std::cos(pitch);
		const float sp = std::sin(pitch);
		const float cy = std::cos(yaw);
		const float sy = std::sin(yaw);
		// At yaw = 0, pitch = 0, light comes straight from the camera (-camFwd), so the lit side faces the camera
		keyDir = {
			-camFwd.x * (cp * cy) + camRight.x * (cp * sy) + camUp.x * sp,
			-camFwd.y * (cp * cy) + camRight.y * (cp * sy) + camUp.y * sp,
			-camFwd.z * (cp * cy) + camRight.z * (cp * sy) + camUp.z * sp
		};
		keyColor = { st->keyColor.x * st->keyIntensity, st->keyColor.y * st->keyIntensity, st->keyColor.z * st->keyIntensity };
	} else {
		bool foundSun = false;
		if (lights_ && lights_->GetDirectionalLight().active != 0) {
			const DirectionalLightData& dl = lights_->GetDirectionalLight();
			keyDir = { -dl.direction.x, -dl.direction.y, -dl.direction.z };
			keyColor = { dl.color.x * dl.intensity, dl.color.y * dl.intensity, dl.color.z * dl.intensity };
			foundSun = true;
		}
		if (!foundSun) {
			for (const GameObject& other : gameObjects_) {
				if (other.isActive && other.hasLight && other.lightEnabled && other.lightType == GameObject::LightType::Directional) {
					keyDir = { -other.lightDirection.x, -other.lightDirection.y, -other.lightDirection.z };
					keyColor = { other.lightColor.x * other.lightIntensity, other.lightColor.y * other.lightIntensity, other.lightColor.z * other.lightIntensity };
					break;
				}
			}
		}
	}
	const float keyLen = std::sqrt(keyDir.x * keyDir.x + keyDir.y * keyDir.y + keyDir.z * keyDir.z);
	if (keyLen > 1e-6f) {
		keyDir = { keyDir.x / keyLen, keyDir.y / keyLen, keyDir.z / keyLen };
	} else {
		keyDir = { 0.0f, 1.0f, 0.0f };
	}

	material.stylizedKeyDirAndFlags = { keyDir.x, keyDir.y, keyDir.z, st->receiveShadow ? 1.0f : 0.0f };
	material.stylizedKeyColorAndPart = { keyColor.x, keyColor.y, keyColor.z, static_cast<float>(std::clamp(st->part, 0, 3)) };
	material.stylizedShadowTint = { st->shadowTint.x, st->shadowTint.y, st->shadowTint.z, st->shadowToMid };
	material.stylizedMidTint = { st->midTint.x, st->midTint.y, st->midTint.z, st->midToLit };
	material.stylizedLitTint = { st->litTint.x, st->litTint.y, st->litTint.z, (std::max)(st->softness, 0.001f) };
	material.stylizedTerminator = {
		st->terminatorColor.x * st->terminatorStrength,
		st->terminatorColor.y * st->terminatorStrength,
		st->terminatorColor.z * st->terminatorStrength,
		(std::max)(st->terminatorWidth, 0.0f)
	};
	material.stylizedRimColorAndWidth = {
		st->rimColor.x * st->rimStrength,
		st->rimColor.y * st->rimStrength,
		st->rimColor.z * st->rimStrength,
		std::clamp(st->rimWidth, 0.0f, 1.0f)
	};
	material.stylizedRimParams = {
		(std::max)(st->rimPower, 0.01f),
		std::clamp(st->rimLightAlign, 0.0f, 1.0f),
		(std::max)(st->ambientStrength, 0.0f),
		std::clamp(st->flattenHighlights, 0.0f, 1.0f)
	};

	maps.stylizedRamp = LoadMaterialTexture(st->rampTexture, false);
	bool hasPartTex = false;
	if (st->part == static_cast<int>(StylizedPart::Face)) {
		maps.stylizedPart = LoadMaterialTexture(st->sdfTexture, true);
		hasPartTex = (maps.stylizedPart != 0);
		Matrix4x4 basisMatrix = obj.worldMatrix;
		if (st->headBone[0] != '\0' && obj.editObject3d) {
			const Model* model = obj.editObject3d->GetModel();
			Matrix4x4 boneLocal{};
			if (model && model->HasBones() && obj.editObject3d->GetAnimationPlayer().GetBoneMatrix(*model, st->headBone, boneLocal)) {
				basisMatrix = Mathematics::Multiply(boneLocal, obj.worldMatrix);
			}
		}
		Vector3 headRight{}, headForward{};
		StylizedMath::ComputeHeadBasis(basisMatrix, st->faceRight, st->faceForward, st->flipForward, headRight, headForward);
		material.stylizedHeadRight = { headRight.x, headRight.y, headRight.z, st->sdfBias };
		material.stylizedHeadForward = { headForward.x, headForward.y, headForward.z, (std::max)(st->sdfSoftness, 1e-4f) };
	} else if (st->part == static_cast<int>(StylizedPart::Hair)) {
		maps.stylizedPart = LoadMaterialTexture(st->shiftTexture, true);
		hasPartTex = (maps.stylizedPart != 0);
		material.stylizedPartColor = {
			st->highlightColor.x, st->highlightColor.y, st->highlightColor.z,
			static_cast<float>(std::clamp(st->strandAxis, 0, 1))
		};
		material.stylizedPartParamsA = {
			(std::max)(st->primaryExponent, 1.0f),
			(std::max)(st->primaryStrength, 0.0f),
			(std::max)(st->secondaryExponent, 1.0f),
			(std::max)(st->secondaryStrength, 0.0f)
		};
		material.stylizedPartParamsB = {
			st->strandShift,
			st->secondaryShift,
			std::clamp(st->highlightMaskByLight, 0.0f, 1.0f),
			0.0f
		};
	} else if (st->part == static_cast<int>(StylizedPart::Eye)) {
		maps.stylizedPart = LoadMaterialTexture(st->matcapTexture, false);
		hasPartTex = (maps.stylizedPart != 0);
		material.stylizedPartColor = { 1.0f, 1.0f, 1.0f, static_cast<float>(std::clamp(st->matcapBlend, 0, 1)) };
		material.stylizedPartParamsA = {
			(std::max)(st->matcapStrength, 0.0f),
			(std::max)(st->irisDepth, 0.0f),
			st->irisCenter.x,
			st->irisCenter.y
		};
		material.stylizedPartParamsB = {
			(std::max)(st->irisRadius, 0.0f),
			std::clamp(st->eyeShadowDim, 0.0f, 1.0f),
			0.0f,
			0.0f
		};
	}
	material.stylizedRampFlags = {
		maps.stylizedRamp != 0 ? 1.0f : 0.0f,
		std::clamp(st->rampRow, 0.0f, 1.0f),
		hasPartTex ? 1.0f : 0.0f,
		0.0f
	};
	material.stylizedContactShadow = {
		st->contactShadow ? 1.0f : 0.0f,
		(std::max)(st->contactLength, 0.0f),
		(std::max)(st->contactThickness, 0.001f),
		std::clamp(st->aoStrength, 0.0f, 1.0f)
	};
	material.subsurface = std::clamp(st->subsurface, 0.0f, 1.0f);
	return true;
}
