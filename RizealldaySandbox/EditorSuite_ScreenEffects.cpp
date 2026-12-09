#include "EditorSuiteInternal.h"
#include "GraphEditorModel.h"
#include <cmath>

// Data component "Screen Effect" (ScreenEffectComponent.h): a full-screen effect that belongs to an object, so it follows
// prefabs, the Timeline and effects (Effect Studio: Add Node > Screen). Drawn after the scene's Screen Effects list.

void EditorSuite::RegisterScreenEffectComponent()
{
	if (ComponentRegistry::Get().Find(kScreenEffectComponent)) return;
	ComponentInfo& info = RegisterDataComponent<ScreenEffectComponent>(kScreenEffectComponent, "Rendering", {
		RIZE_FIELD(ScreenEffectComponent, effect, ComponentFieldType::Asset, 0.0f, 0.0f),
		RIZE_FIELD(ScreenEffectComponent, parameters, ComponentFieldType::Text, 0.0f, 0.0f),
		RIZE_FIELD(ScreenEffectComponent, priority, ComponentFieldType::Int, -100.0f, 100.0f),
		RIZE_FIELD(ScreenEffectComponent, intensity, ComponentFieldType::Float, 0.0f, 1.0f),
		RIZE_FIELD(ScreenEffectComponent, innerRadius, ComponentFieldType::Float, 0.0f, 10000.0f),
		RIZE_FIELD(ScreenEffectComponent, falloffRadius, ComponentFieldType::Float, 0.0f, 10000.0f) });
	info.fields[0].tooltip = "A screen graph (.vfxscreen.json, made in the Effect Studio) or a ScreenEffect shader of the engine, drawn over the picture while this object is active.";
	info.fields[1].hidden = true; // drawn as one row per parameter below
	info.fields[2].tooltip = "Order among Screen Effect components: a higher one draws later, over lower ones. At most 8 draw at once: the lowest are left out.";
	info.fields[3].tooltip = "How much of the effect shows: 0 = the scene unchanged, 1 = the full effect. Effect Curves and the Timeline can change it.";
	info.fields[4].tooltip = "Full strength while the Game camera is this close to the object.";
	info.fields[5].tooltip = "0 = the same everywhere. Else the effect fades out between Inner Radius and this distance from the Game camera.";
	info.drawExtra = [](EditorSuite& s, GameObject& obj, ComponentData& data) {
#ifdef USE_IMGUI
		auto& c = *static_cast<ScreenEffectComponent*>(data.Data());
		ImGui::PushID("ScreenEffectRows");
		const auto choose = [&](const std::string& file) {
			strncpy_s(c.effect, file.c_str(), _TRUNCATE);
			// A shader file starts where the engine's blur and shockwave start: the screen centre
			strncpy_s(c.parameters, file.ends_with(".vfxscreen.json") ? "" : "gParams[0]=0.5 0.5 0.3 0", _TRUNCATE);
			s.isSceneDirty_ = true;
			s.PushUndoSnapshot();
		};
		ImGui::SetNextItemWidth(170.0f);
		if (ImGui::BeginCombo("##ChooseScreenEffect", Tr("Choose an effect..."))) {
			const std::vector<std::string> files = s.ScreenEffectChoices();
			for (const std::string& file : files) {
				if (ImGui::Selectable(std::format("{}##{}", ScreenEffectDisplayName(file), file).c_str(), file == c.effect)) choose(file);
				ImGui::SetItemTooltip("%s", file.c_str());
			}
			if (files.empty()) ImGui::TextDisabled("%s", Tr("No screen effects yet: make one in the Effect Studio (New > Screen Graph)."));
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("%s", Tr("Picks a screen graph of the project or a ScreenEffect shader of the engine"));
		ImGui::SameLine();
		ImGui::SetNextItemWidth(170.0f);
		if (ImGui::BeginCombo("##NewScreenEffect", Tr("New Screen Effect..."))) {
			for (const char* t : kScreenTemplates) {
				if (!ImGui::Selectable(Tr(t))) continue;
				const std::string path = s.CreateGraphFile(GraphKind::Screen, obj.name, t);
				if (path.empty()) continue;
				choose(path);
				s.OpenMaterialGraph(path);
				s.showMaterialGraph_ = true;
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("%s", Tr("Makes a screen graph from a template, gives it to this object and opens it in the Effect Studio"));

		const std::string file = c.effect;
		const bool graph = file.ends_with(".vfxscreen.json");
		const EffectMaterialEntry* entry = graph ? s.GetScreenGraph(file) : nullptr;
		if (graph) {
			if (ImGui::Button(TrId("Edit Graph"))) {
				s.OpenMaterialGraph(file);
				s.showMaterialGraph_ = true;
			}
			ImGui::SetItemTooltip("%s", Tr("Opens this screen graph in the Effect Studio"));
		}
		if (!file.empty()) {
			const std::vector<uint32_t>& drawn = s.screenEffectComponentsDrawn_;
			const auto at = std::find(drawn.begin(), drawn.end(), obj.id);
			const float amount = s.ScreenEffectAmount(obj, c);
			ImGui::PushTextWrapPos(0.0f);
			if (graph && entry && !entry->ok) {
				ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", Tr("Screen graph has problems: nothing is drawn"));
				if (!entry->errors.empty()) ImGui::SetItemTooltip("%s", entry->errors.front().message.c_str());
			} else if (at != drawn.end() && !s.postProcess_.HasEffectPass(PostProcess::kFirstComponentPass + static_cast<int>(at - drawn.begin()))) {
				ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", Tr("It does not compile: see the Console"));
			} else if (amount > 0.0f && at == drawn.end()) {
				ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1.0f), "%s", Tr("Not drawn: more than 8 Screen Effect components show at once and this one has a lower Priority."));
			} else if (amount <= 0.0f && s.EffectRootOf(obj.id) != 0 && c.effectGate == kEffectGateNone && s.sceneState_ == EditorSceneState::Edit) {
				ImGui::TextDisabled("%s", Tr("Shows while its effect plays: preview the effect in the Effect Studio."));
			} else if (c.falloffRadius > 0.0f) {
				ImGui::TextDisabled(Tr("Strength now: %d %% (distance to the Game camera)"), static_cast<int>(std::lround(amount * 100.0f)));
			}
			ImGui::PopTextWrapPos();
			if (entry && entry->ok) {
				s.DrawGraphParameterRows(c.parameters, sizeof(c.parameters), entry->parameters,
					Tr("A parameter of the screen graph. Scripts: SetEffectParameter(name, value). Timeline: Key Screen Parameter."));
			} else if (!graph) {
				// A shader file reads gParams[0..1] (see its comment lines and shaders/Post.hlsli)
				static const std::vector<GraphParameter> kShaderParameters = {
					{ ScreenShaderParameterName(0), PinType::Any, { 0.0f, 0.0f, 0.0f, 0.0f } },
					{ ScreenShaderParameterName(1), PinType::Any, { 0.0f, 0.0f, 0.0f, 0.0f } } };
				s.DrawGraphParameterRows(c.parameters, sizeof(c.parameters), kShaderParameters, Tr("Values the shader reads (see the comment lines at the top of its file)."));
			}
		}
		ImGui::PopID();
#else
		(void)s;
		(void)obj;
		(void)data;
#endif
	};
}

std::vector<std::string> EditorSuite::ScreenEffectChoices()
{
	std::vector<std::string> files;
	if (!currentProjectRoot_.empty()) {
		for (const std::string& guid : AssetDb().AllGuids()) {
			std::string path = AssetDb().PathForGuid(guid);
			if (path.ends_with(".vfxscreen.json")) files.push_back(std::move(path));
		}
		std::sort(files.begin(), files.end());
	}
	for (std::string& shader : ListScreenEffectShaders("shaders")) files.push_back(std::move(shader));
	return files;
}

float EditorSuite::ScreenEffectAmount(const GameObject& obj, const ScreenEffectComponent& c)
{
	if (!obj.isActive || c.effect[0] == '\0') return 0.0f;
	const auto timeline = screenEffectIntensityOverrides_.find(obj.id);
	float amount = std::clamp(timeline != screenEffectIntensityOverrides_.end() ? timeline->second : c.intensity, 0.0f, 1.0f);
	amount *= EffectLayerOpacity(obj.id); // Effect Curves "Intensity"
	// A node of an effect shows while its layer plays: in Play, or while the effect is previewed in Edit
	if (EffectRootOf(obj.id) != 0) {
		const bool inPlay = sceneState_ != EditorSceneState::Edit || IsStandaloneMode();
		if (c.effectGate == kEffectGateOff || (c.effectGate == kEffectGateNone && !inPlay)) return 0.0f;
	}
	if (c.falloffRadius > 0.0f && gameCamera_) {
		const float dx = obj.worldMatrix.m[3][0] - gameCamera_->translation.x;
		const float dy = obj.worldMatrix.m[3][1] - gameCamera_->translation.y;
		const float dz = obj.worldMatrix.m[3][2] - gameCamera_->translation.z;
		amount *= ScreenEffectFalloff(std::sqrt(dx * dx + dy * dy + dz * dz), c.innerRadius, c.falloffRadius);
	}
	return std::isfinite(amount) ? amount : 0.0f;
}

void EditorSuite::ApplyComponentScreenEffects(const std::string& preview)
{
	std::vector<ScreenEffectCandidate> candidates;
	std::unordered_map<uint32_t, float> amounts;
	for (GameObject& obj : gameObjects_) {
		const auto* c = obj.components.Get<ScreenEffectComponent>(kScreenEffectComponent);
		// The previewed graph is left out, like in the scene's list: the preview's Before side is the scene without it
		if (!c || (!preview.empty() && preview == c->effect)) continue;
		const float amount = ScreenEffectAmount(obj, *c);
		if (amount <= 0.0f) continue;
		candidates.push_back({ obj.id, c->priority });
		amounts[obj.id] = amount;
	}
	screenEffectComponentsDrawn_ = ScreenEffectDrawOrder(std::move(candidates), PostProcess::kMaxComponentEffects);
	for (int i = 0; i < PostProcess::kMaxComponentEffects; ++i) {
		const int pass = PostProcess::kFirstComponentPass + i;
		GameObject* obj = i < static_cast<int>(screenEffectComponentsDrawn_.size()) ? FindGameObjectById(screenEffectComponentsDrawn_[i], false) : nullptr;
		auto* c = obj ? obj->components.Get<ScreenEffectComponent>(kScreenEffectComponent) : nullptr;
		if (!c) {
			ApplyScreenEffectPass(pass, {}, nullptr, 0.0f, 0.0f);
			continue;
		}
		const std::string file = c->effect;
		const EffectMaterialEntry* graph = file.ends_with(".vfxscreen.json") ? GetScreenGraph(file) : nullptr;
		const auto values = ResolveScreenEffectParameters(graph ? &graph->parameters : nullptr, c->parsedParameters.Get(c->parameters),
			GraphParameterOverrides(obj->id, kScreenEffectComponent));
		float params[PostProcess::kScreenEffectParams] = {};
		for (size_t p = 0; p < values.size() && p < PostProcess::kScreenEffectParams / 4; ++p) {
			params[p * 4 + 0] = values[p].x;
			params[p * 4 + 1] = values[p].y;
			params[p * 4 + 2] = values[p].z;
			params[p * 4 + 3] = values[p].w;
		}
		ApplyScreenEffectPass(pass, file, params, amounts[obj->id], 0.0f);
	}
}

bool EditorSuite::SetScreenEffectSlotParameter(int slot, const std::string& name, const Vector4& value)
{
	if (slot < 0 || slot >= PostProcess::kMaxScreenEffects) return false;
	if (!std::isfinite(value.x) || !std::isfinite(value.y) || !std::isfinite(value.z) || !std::isfinite(value.w)) return false;
	ScreenGraphSlot& s = screenGraphSlots_[slot];
	int index = -1;
	if (!s.asset.empty()) { // a graph: by its parameter's name (kept in the slot, so a broken graph that comes back has it)
		if (const EffectMaterialEntry* entry = GetScreenGraph(s.asset)) {
			for (size_t i = 0; i < entry->parameters.size() && i < PostProcess::kScreenEffectParams / 4; ++i) {
				if (entry->parameters[i].name == name) index = static_cast<int>(i);
			}
		}
	} else if (postProcess_.HasScreenEffect(slot)) { // a shader file: gParams[i]
		for (int i = 0; i < PostProcess::kScreenEffectParams / 4; ++i) {
			if (name == ScreenShaderParameterName(i)) index = i;
		}
	}
	if (index < 0) return false;
	const float v[4] = { value.x, value.y, value.z, value.w };
	if (!s.asset.empty()) std::copy(v, v + 4, s.params + index * 4);
	postProcess_.SetEffectPassParameter(PostProcess::kFirstSlotPass + slot, index, v);
#ifdef USE_IMGUI
	scenePostProcess_.SetEffectPassParameter(PostProcess::kFirstSlotPass + slot, index, v);
#endif
	return true;
}

bool EditorSuite::SetScreenEffectSlotIntensity(int slot, float intensity)
{
	if (slot < 0 || slot >= PostProcess::kMaxScreenEffects || !std::isfinite(intensity)) return false;
	ScreenGraphSlot& s = screenGraphSlots_[slot];
	if (s.asset.empty() && !postProcess_.HasScreenEffect(slot)) return false;
	s.intensity = std::clamp(intensity, 0.0f, 1.0f); // a graph slot that is set again (edited, fixed) keeps it
	postProcess_.SetEffectPassBlend(PostProcess::kFirstSlotPass + slot, s.intensity, 0.0f);
#ifdef USE_IMGUI
	scenePostProcess_.SetEffectPassBlend(PostProcess::kFirstSlotPass + slot, s.intensity, 0.0f);
#endif
	return true;
}
