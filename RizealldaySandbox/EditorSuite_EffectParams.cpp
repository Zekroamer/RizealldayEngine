#include "EditorSuiteInternal.h"
#include "EffectLayerList.h"
#include "CurveKeyEditor.h"

// Effect Studio: the parameter tabs of a node (right) and the Viewer (middle)

void EditorSuite::DrawLayerComponentsPane(GameObject* layer, GameObject* root, EffectParamTab tab)
{
#ifdef USE_IMGUI
	// Effect Studio, middle: one parameter tab of the node. Every field stays in its component (the Inspector shows the same values).
	if (!layer || !root) return;
	const bool hasEmitter = layer->components.Has(kGpuParticlesComponent) || layer->components.Has(kTrailComponent) ||
		layer->components.Has(kMeshMaterialComponent) || layer->components.Has(kDecalComponent) || layer->components.Has(kEffectCurvesComponent) ||
		layer->components.Has(kScreenEffectComponent);
	if (!hasEmitter && layer == root) { // the root's timing is on the left: point at the layers that have a look to edit
		ImGui::TextWrapped("%s", Tr("This is the effect itself: its timing is on the left. Pick a layer to edit how it looks and its graphs:"));
		for (const EffectLayer& entry : CollectEffectLayers(*this, root->id)) {
			if (entry.id == root->id) continue;
			const GameObject* obj = FindGameObjectById(entry.id, false);
			if (obj && ImGui::Selectable(std::format("{}##StudioPickLayer{}", obj->name, obj->id).c_str())) {
				selectedObjectIndex_ = FindGameObjectIndexById(obj->id);
				extraSelection_.clear();
			}
		}
		return;
	}
	bool drewSomething = false;

	// The node's own transform: its children and its particles' birthplace follow it
	constexpr float kRadToDeg = 180.0f / 3.1415926535f;
	if (tab == EffectParamTab::Position) {
		DrawVec3Control(TrId("Node Position"), layer->translation, 0.0f, 85.0f, 1.0f, "translation");
		ImGui::SetItemTooltip("%s", Tr("Where this node sits, relative to its parent node"));
		drewSomething = true;
	} else if (tab == EffectParamTab::Rotation) {
		if (DrawVec3Control(TrId("Node Rotation"), layer->rotation, 0.0f, 85.0f, kRadToDeg, "rotation")) {
			layer->rotationQuat = Quaternion::FromEuler(layer->rotation);
		}
		ImGui::SetItemTooltip("%s", Tr("Turns this node and everything under it (degrees). Particles turn their Direction and shape with it."));
		drewSomething = true;
	} else if (tab == EffectParamTab::Scale) {
		DrawVec3Control(TrId("Node Scale"), layer->scale, 1.0f, 85.0f, 1.0f, "scale");
		ImGui::SetItemTooltip("%s", Tr("Scales this node and everything under it"));
		drewSomething = true;
	}

	// The emitter's fields of this tab, in the tab's order
	for (const char* componentName : { kGpuParticlesComponent, kTrailComponent }) {
		ComponentData* data = layer->components.Find(componentName);
		const ComponentInfo* info = data ? ComponentRegistry::Get().Find(componentName) : nullptr;
		if (!info) continue;
		auto* base = static_cast<unsigned char*>(data->Data());
		const auto fieldNamed = [&](const char* name) -> const ComponentField* {
			const auto it = std::find_if(info->fields.begin(), info->fields.end(), [&](const ComponentField& f) { return std::string_view(f.name) == name; });
			return it != info->fields.end() ? &*it : nullptr;
		};
		ImGui::PushID(componentName);
		for (const EffectParamEntry& entry : EffectParamEntries()) {
			if (entry.tab != tab || std::string_view(entry.component) != componentName) continue;
			const ComponentField* field = fieldNamed(entry.field);
			if (!field || field->hidden || (info->fieldShown && !info->fieldShown(base, *field))) continue;
			drewSomething = true;
			const ComponentField* maxField = entry.rangeMax ? fieldNamed(entry.rangeMax) : nullptr;
			if (!maxField) {
				DrawComponentFieldRow(*layer, *info, base, *field);
				continue;
			}
			// A min/max pair: one row, Fixed (one value) or Random (a range)
			float& lo = *reinterpret_cast<float*>(base + field->offset);
			float& hi = *reinterpret_cast<float*>(base + maxField->offset);
			std::string name = field->name;
			if (name.ends_with("Min")) name.resize(name.size() - 3);
			ImGui::PushID(field->name);
			const bool random = IsRandomRange(lo, hi);
			ImGui::SetNextItemWidth(90.0f);
			if (ImGui::BeginCombo("##Mode", random ? Tr("Random") : Tr("Fixed"))) {
				bool switched = false;
				if (ImGui::Selectable(Tr("Fixed"), !random) && random) {
					SetRangeFixed(lo, hi);
					switched = true;
				}
				if (ImGui::Selectable(Tr("Random"), random) && !random) {
					SetRangeRandom(lo, hi);
					if (maxField->minValue < maxField->maxValue) hi = (std::min)(hi, maxField->maxValue);
					switched = true;
				}
				if (switched) {
					isSceneDirty_ = true;
					PushUndoSnapshot();
				}
				ImGui::EndCombo();
			}
			ImGui::SetItemTooltip("%s", Tr("Fixed: every particle gets the same value. Random: each one gets its own value between the two."));
			ImGui::SameLine();
			const bool limited = field->minValue < field->maxValue;
			const std::string label = std::string(Tr(HumanizeFieldName(name.c_str()).c_str())) + "###Value";
			const ImGuiSliderFlags flags = limited ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None;
			bool changed = false;
			if (random) {
				changed = ImGui::DragFloatRange2(label.c_str(), &lo, &hi, 0.05f, limited ? field->minValue : 0.0f, limited ? field->maxValue : 0.0f, "%.3f", "%.3f", flags);
			} else if (ImGui::DragFloat(label.c_str(), &lo, 0.05f, limited ? field->minValue : 0.0f, limited ? field->maxValue : 0.0f, "%.3f", flags)) {
				hi = lo; // Fixed: both ends move together
				changed = true;
			}
			if (field->tooltip) ImGui::SetItemTooltip("%s", Tr(field->tooltip));
			if (changed) isSceneDirty_ = true;
			if (ImGui::IsItemDeactivatedAfterEdit()) PushUndoSnapshot();
			ImGui::PopID();
		}
		ImGui::PopID();
		// Size curve (Scale) and colour gradient (Color): the start / middle / end keys of the particles' life
		if (auto* p = componentName == kGpuParticlesComponent ? static_cast<GpuParticlesComponent*>(data->Data()) : nullptr) {
			if (p->graph[0] == '\0' && (tab == EffectParamTab::Scale || tab == EffectParamTab::Color)) {
				// Size (Scale) and colour (Color): one value for the whole life, or keys over the life
				drewSomething = true;
				const bool size = tab == EffectParamTab::Scale;
				const bool fixed = size ? IsFixedKeys(p->sizeStart, p->sizeMiddle, p->sizeEnd, p->useMiddleKey)
					: IsFixedKeys(p->colorStart, p->colorMiddle, p->colorEnd, p->useMiddleKey);
				const char* curveName = size ? Tr("Curve") : Tr("Gradient");
				ImGui::SetNextItemWidth(110.0f);
				if (ImGui::BeginCombo(size ? "##SizeMode" : "##ColorMode", fixed ? Tr("Fixed") : curveName)) {
					bool switched = false;
					if (ImGui::Selectable(Tr("Fixed"), fixed) && !fixed) {
						if (size) SetKeysFixed(p->sizeStart, p->sizeMiddle, p->sizeEnd);
						else SetKeysFixed(p->colorStart, p->colorMiddle, p->colorEnd);
						switched = true;
					}
					if (ImGui::Selectable(curveName, !fixed) && fixed) {
						if (size) SetKeysCurve(p->sizeStart, p->sizeMiddle, p->sizeEnd);
						else SetKeysCurve(p->colorStart, p->colorMiddle, p->colorEnd);
						switched = true;
					}
					if (switched) {
						isSceneDirty_ = true;
						PushUndoSnapshot();
					}
					ImGui::EndCombo();
				}
				ImGui::SetItemTooltip("%s", size ? Tr("Fixed: one size for the whole life. Curve: the size changes over the life (start, middle, end).")
					: Tr("Fixed: one colour for the whole life. Gradient: the colour and its fading change over the life."));
				ImGui::SameLine();
				const bool nowFixed = size ? IsFixedKeys(p->sizeStart, p->sizeMiddle, p->sizeEnd, p->useMiddleKey)
					: IsFixedKeys(p->colorStart, p->colorMiddle, p->colorEnd, p->useMiddleKey);
				bool changed = false;
				if (nowFixed && size) {
					if (ImGui::DragFloat(TrId("Size"), &p->sizeStart, 0.01f, 0.0f, 1000.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp)) {
						SetKeysFixed(p->sizeStart, p->sizeMiddle, p->sizeEnd);
						isSceneDirty_ = true;
					}
					if (ImGui::IsItemDeactivatedAfterEdit()) PushUndoSnapshot();
				} else if (nowFixed) {
					if (ImGui::ColorEdit4(TrId("Color"), &p->colorStart.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float)) {
						SetKeysFixed(p->colorStart, p->colorMiddle, p->colorEnd);
						isSceneDirty_ = true;
					}
					if (ImGui::IsItemDeactivatedAfterEdit()) PushUndoSnapshot();
				} else {
					ImGui::NewLine();
					changed = DrawParticleLifetimeCurves(*p, size, !size);
				}
				if (changed) {
					isSceneDirty_ = true;
					PushUndoSnapshot(); // edits of the same object within 0.6 s merge into one step
				}
			}
			if (tab == EffectParamTab::Common) {
				if (ImGui::BeginCombo(TrId("Preset"), Tr("Choose..."))) {
					for (const char* preset : kGpuParticlePresets) {
						if (ImGui::Selectable(Tr(preset))) {
							ApplyGpuParticlePreset(*p, preset);
							isSceneDirty_ = true;
							PushUndoSnapshot();
						}
					}
					ImGui::EndCombo();
				}
				ImGui::SetItemTooltip("%s", Tr("Starts the particles from a ready look (fire, smoke, sparks...). Every value can be changed afterwards."));
				if (ImGui::Button(TrId("Burst 100"))) p->burst += 100; // preview only: consumed on the next frame
			}
			if (tab == EffectParamTab::Advanced) {
				ImGui::SeparatorText(Tr("Graphs"));
				if (!p->DrawsModels()) DrawMaterialRow(*layer, p->material, sizeof(p->material)); // models are lit, not shaded by a material
				DrawParticleGraphRows(*layer, *p);
			}
		}
		if (auto* t = componentName == kTrailComponent ? static_cast<TrailComponent*>(data->Data()) : nullptr; t && tab == EffectParamTab::Advanced) {
			ImGui::SeparatorText(Tr("Graphs"));
			DrawMaterialRow(*layer, t->material, sizeof(t->material));
		}
	}

	// Components without their own tabs: a model's or a decal's look under Render, the curves under Advanced
	const auto whole = [&](const char* componentName) {
		if (!layer->components.Has(componentName)) return;
		if (const ComponentInfo* info = ComponentRegistry::Get().Find(componentName)) DrawDataComponentInspector(*layer, *info);
		drewSomething = true;
	};
	if (tab == EffectParamTab::Render) {
		whole(kMeshMaterialComponent);
		whole(kDecalComponent);
		whole(kScreenEffectComponent);
	}
	if (tab == EffectParamTab::Advanced) whole(kEffectCurvesComponent);
	if (!pendingDataComponentRemoval_.empty()) { // the header's x / Remove Component, applied after drawing
		RemoveComponentByName(*layer, pendingDataComponentRemoval_);
		pendingDataComponentRemoval_.clear();
	}

	if (tab == EffectParamTab::Common && !hasEmitter) {
		ImGui::TextDisabled("%s", Tr("This layer emits nothing yet."));
		if (ImGui::Button(TrId("Add Particles"))) AddComponentByName(*layer, kGpuParticlesComponent);
		ImGui::SameLine();
		if (ImGui::Button(TrId("Add Trail"))) AddComponentByName(*layer, kTrailComponent);
		drewSomething = true;
	}
	if (tab == EffectParamTab::Advanced && layer != root && !layer->components.Has(kEffectCurvesComponent)) {
		if (ImGui::Button(TrId("Add Curves"))) AddComponentByName(*layer, kEffectCurvesComponent);
		ImGui::SetItemTooltip("%s", Tr("Curves that change this node's scale, a decal's opacity, a screen effect's intensity or a graph parameter over the effect's time"));
		drewSomething = true;
	}
	if (!drewSomething) ImGui::TextDisabled("%s", Tr("Nothing to set here for this node."));
#else
	(void)layer;
	(void)root;
	(void)tab;
#endif
}

void EditorSuite::DrawEffectPreviewPane(uint32_t rootId)
{
#ifdef USE_IMGUI
	const bool inEdit = sceneState_ == EditorSceneState::Edit;
	// Viewer options: the ground grid, the background, the camera back where it started
	ImGui::Checkbox(TrId("Grid"), &effectViewerGrid_);
	ImGui::SetItemTooltip("%s", Tr("A ground grid under the effect (1 m squares)"));
	ImGui::SameLine();
	ImGui::ColorEdit3(TrId("Background"), &effectViewerBackground_.x, ImGuiColorEditFlags_NoInputs);
	ImGui::SetItemTooltip("%s", Tr("Only the Viewer: dark shows glows, light shows smoke"));
	ImGui::SameLine();
	if (ImGui::Button(TrId("Reset View"))) effectPanelView_ = OrbitView{ 0.5f, 0.25f, 8.0f }; // as it starts
	ImGui::SetItemTooltip("%s", Tr("The camera back to where it started"));
	// Only this effect, on a camera that orbits it, as large as the area allows
	if (EffectPanelPreviewActive()) {
		const ImVec2 room = ImGui::GetContentRegionAvail();
		const float side = (std::max)((std::min)(room.x, room.y), 64.0f);
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (std::max)((room.x - side) * 0.5f, 0.0f));
		DrawOrbitPreviewImage("##EffectPreviewPanel", side, effectPanelView_,
			Tr("Only this effect. Drag to turn around it, mouse wheel to move closer."));
	} else if (inEdit && effectPreviewRoot_ == rootId) {
		ImGui::TextDisabled("%s", Tr(PreviewPausedReason(PreviewOwner())));
	} else if (inEdit && effectPreviewRoot_ != rootId) {
		ImGui::TextDisabled("%s", Tr("Press Play above to see the effect here."));
	}
	// The Viewer draws the effect alone, without the picture's post processing
	const std::vector<EffectLayer> layers = CollectEffectLayers(*this, rootId);
	if (std::any_of(layers.begin(), layers.end(), [](const EffectLayer& l) { return l.screen != nullptr; })) {
		ImGui::TextDisabled("%s", Tr("Screen effects of this effect show in the Game view (Scene view: turn on Post FX)."));
	}
#else
	(void)rootId;
#endif
}
