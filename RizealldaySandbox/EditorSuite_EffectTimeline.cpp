#include "EditorSuiteInternal.h"
#include "EffectLayerList.h"
#include "EffectTree.h"

// Effect Studio, bottom: transport, frames, the ruler and one lane per node

bool EditorSuite::DragEffectSeconds(const char* label, float& seconds, float maxSeconds)
{
#ifdef USE_IMGUI
	// Stored in seconds; shown as frames (60 per second) while the timeline shows frames
	if (!effectShowFrames_) return ImGui::DragFloat(label, &seconds, 0.01f, 0.0f, maxSeconds, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
	int frames = EffectSecondsToFrames(seconds);
	if (!ImGui::DragInt(label, &frames, 0.2f, 0, EffectSecondsToFrames(maxSeconds), "%d f", ImGuiSliderFlags_AlwaysClamp)) return false;
	seconds = EffectFramesToSeconds(frames);
	return true;
#else
	(void)label;
	(void)seconds;
	(void)maxSeconds;
	return false;
#endif
}

void EditorSuite::DrawEffectTimelinePane()
{
#ifdef USE_IMGUI
	// Effect Studio, bottom: transport, the time line and one lane per node (the tree's order and folds)
	const GameObject* selected = SelectedObject();
	const uint32_t rootId = selected ? EffectRootOf(selected->id) : 0;
	const uint32_t layerId = selected ? selected->id : 0;
	GameObject* root = rootId != 0 ? FindGameObjectById(rootId, false) : nullptr;
	auto* rootTiming = root ? root->components.Get<EffectTimingComponent>(kEffectTimingComponent) : nullptr;
	if (!rootTiming) return;
	const bool inEdit = sceneState_ == EditorSceneState::Edit;
	// Transport
	ImGui::BeginDisabled(!inEdit);
	const bool previewing = effectPreviewRoot_ == rootId;
	if (ImGui::Button(TrId(previewing && effectPreviewPlaying_ ? "Pause##FxPlay" : "Play##FxPlay"))) {
		if (!previewing) StartEffectPreview(rootId);
		else effectPreviewPlaying_ = !effectPreviewPlaying_;
	}
	ImGui::SameLine();
	if (ImGui::Button(TrId("Restart"))) StartEffectPreview(rootId);
	ImGui::SetItemTooltip("%s", Tr("From 0 s again: bursts and the impact pulse fire again"));
	ImGui::SameLine();
	if (ImGui::Button(TrId("Stop"))) StopEffectPreview();
	ImGui::EndDisabled();
	if (!inEdit) ImGui::TextDisabled("%s", Tr("The preview runs in Edit mode. In Play the effect runs on game time."));

	ImGui::SameLine();
	ImGui::SetNextItemWidth(120.0f);
	ImGui::SliderFloat(TrId("Speed"), &effectPreviewSpeed_, 0.1f, 2.0f, "%.2fx");
	ImGui::SameLine();
	bool changed = ImGui::Checkbox(TrId("Loop"), &rootTiming->loop);
	ImGui::SameLine();
	ImGui::Checkbox(TrId("Frames"), &effectShowFrames_);
	ImGui::SetItemTooltip("%s", Tr("Show times as frames (60 per second) and snap lanes to frames. Times are saved in seconds."));

	// Layers on a time line
	struct Lane { uint32_t id; std::string name; float start, end, tail; bool emitting; float duration; };
	std::vector<Lane> lanes;
	float timeline = 0.0f;
	std::vector<EffectLayerWindow> windows;
	std::string openEnded; // names of layers without a Duration
	for (const EffectLayer& layer : CollectEffectLayers(*this, rootId)) {
		const GameObject* obj = FindGameObjectById(layer.id, false);
		windows.push_back(layer.window);
		if (layer.window.duration <= 0.0f && obj) openEnded += (openEnded.empty() ? "" : ", ") + obj->name;
		const float duration = layer.window.duration > 0.0f ? layer.window.duration : 5.0f; // open-ended layers draw 5 s
		const int gate = layer.particles ? layer.particles->effectGate : (layer.trail ? layer.trail->effectGate
			: (layer.shown && effectPreviewRoot_ == rootId ? (EffectLayerHidden(layer.id) ? kEffectGateOff : kEffectGateOn) : kEffectGateNone));
		const float start = layer.window.startDelay;
		lanes.push_back({ layer.id, obj ? obj->name : std::string(), start, start + duration, layer.window.tail, gate == kEffectGateOn, layer.window.duration });
		timeline = (std::max)(timeline, start + duration + layer.window.tail);
	}
	timeline = (std::max)(timeline, 0.1f);
	if (EffectLoopNeverRestarts(windows, rootTiming->loop)) {
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.75f, 0.3f, 1.0f));
		ImGui::TextWrapped("%s", std::format("{} {}", Tr("Loop never starts over: these layers have Duration 0 (they emit until the effect is removed). Give them a Duration:"), openEnded).c_str());
		ImGui::PopStyleColor();
	}
	ImGui::TextDisabled("%s", std::format("{} / {}", FormatEffectTime(rootTiming->time, effectShowFrames_), FormatEffectTime(timeline, effectShowFrames_)).c_str());
	// Lanes on the left, the chosen node's curves on the right
	const float curvePanelWidth = std::clamp(ImGui::GetContentRegionAvail().x * 0.32f, 220.0f, 420.0f);
	ImGui::BeginChild("##TimelineMain", ImVec2((std::max)(ImGui::GetContentRegionAvail().x - curvePanelWidth - 8.0f, 120.0f), 0.0f), false);
	const float laneHeight = ImGui::GetFrameHeight();
	const float nameWidth = 190.0f;
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const float width = (std::max)(ImGui::GetContentRegionAvail().x - nameWidth, 50.0f);
	// While a lane is dragged the scale stays as it was, so the lane does not run away from the mouse
	if (effectLaneDrag_.layerId != 0 && effectLaneDrag_.secondsPerPixel > 0.0f) timeline = effectLaneDrag_.secondsPerPixel * width;

	// Ruler: click or drag to move the playhead (Edit mode)
	{
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const float x0 = at.x + nameWidth;
		ImGui::Dummy(ImVec2(nameWidth, laneHeight * 0.8f));
		ImGui::SameLine(0.0f, 0.0f);
		ImGui::SetCursorScreenPos(ImVec2(x0, at.y));
		ImGui::BeginDisabled(!inEdit);
		ImGui::InvisibleButton("##EffectRuler", ImVec2(width, laneHeight * 0.8f));
		if (ImGui::IsItemActive()) {
			float t = std::clamp((ImGui::GetIO().MousePos.x - x0) / width, 0.0f, 1.0f) * timeline;
			if (effectShowFrames_) t = (std::min)(SnapEffectTime(t, kEffectFrameSeconds), timeline);
			if (std::abs(t - effectPreviewTarget_) > 1e-3f) SeekEffectPreview(rootId, t);
		}
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("%s", Tr("Click or drag to move the playhead: the effect runs to that time and pauses."));
		draw->AddRectFilled(ImVec2(x0, at.y), ImVec2(x0 + width, at.y + laneHeight * 0.8f), IM_COL32(30, 30, 36, 255));
		const float step = timeline > 4.0f ? 1.0f : (timeline > 1.5f ? 0.5f : 0.1f);
		for (float s = 0.0f; s <= timeline + 1e-4f; s += step) {
			const float px = x0 + width * (s / timeline);
			draw->AddLine(ImVec2(px, at.y + laneHeight * 0.45f), ImVec2(px, at.y + laneHeight * 0.8f), IM_COL32(140, 140, 150, 255));
			const std::string label = effectShowFrames_ ? std::to_string(EffectSecondsToFrames(s)) : std::format("{:.1f}", s);
			draw->AddText(ImVec2(px + 2.0f, at.y), IM_COL32(160, 160, 170, 255), label.c_str());
		}
		const float head = x0 + width * std::clamp(rootTiming->time / timeline, 0.0f, 1.0f);
		draw->AddTriangleFilled(ImVec2(head - 5.0f, at.y), ImVec2(head + 5.0f, at.y), ImVec2(head, at.y + 8.0f), IM_COL32(255, 255, 255, 230));
	}
	// One lane per node of the tree (same order and folds), the name on the left selects it
	const std::vector<EffectTreeNode> treeNodes = EffectTreeNodes();
	ImGui::BeginChild("##TimelineLanes", ImVec2(0.0f, 0.0f), false);
	for (const EffectTreeRow& row : BuildEffectTreeRows(treeNodes, rootId, effectTreeFolded_)) {
		const GameObject* node = FindGameObjectById(row.id, false);
		if (!node) continue;
		const auto laneIt = std::find_if(lanes.begin(), lanes.end(), [&](const Lane& l) { return l.id == row.id; });
		const Lane* lane = laneIt != lanes.end() ? &*laneIt : nullptr;
		const bool isRoot = row.id == rootId;
		const bool silenced = lane && EffectLayerSilenced(row.id);
		const ImVec2 at = ImGui::GetCursorScreenPos();
		ImGui::PushID(static_cast<int>(row.id));
		ImGui::SetCursorScreenPos(ImVec2(at.x + 12.0f * static_cast<float>(row.depth), at.y));
		if (silenced) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
		if (ImGui::Selectable(node->name.c_str(), layerId == row.id, 0, ImVec2((std::max)(nameWidth - 12.0f * static_cast<float>(row.depth) - 6.0f, 20.0f), laneHeight))) {
			selectedObjectIndex_ = FindGameObjectIndexById(row.id);
			extraSelection_.clear();
		}
		if (silenced) ImGui::PopStyleColor();
		ImGui::PopID();
		const float x0 = at.x + nameWidth;
		draw->AddRectFilled(ImVec2(x0, at.y + 2.0f), ImVec2(x0 + width, at.y + laneHeight - 2.0f), IM_COL32(40, 40, 46, 255));
		if (!lane) continue; // an Empty node: no time window of its own
		const auto x = [&](float seconds) { return x0 + width * std::clamp(seconds / timeline, 0.0f, 1.0f); };
		if (!silenced) {
			draw->AddRectFilled(ImVec2(x(lane->end), at.y + 6.0f), ImVec2(x(lane->end + lane->tail), at.y + laneHeight - 6.0f), IM_COL32(255, 150, 40, 70));
		}
		draw->AddRectFilled(ImVec2(x(lane->start), at.y + 3.0f), ImVec2((std::max)(x(lane->end), x(lane->start) + 2.0f), at.y + laneHeight - 3.0f),
			silenced ? IM_COL32(90, 90, 96, 200) : (lane->emitting ? IM_COL32(255, 170, 60, 255) : IM_COL32(200, 120, 40, 170)));
		const float cursor = x(rootTiming->time);
		draw->AddLine(ImVec2(cursor, at.y), ImVec2(cursor, at.y + laneHeight), IM_COL32(255, 255, 255, 220), 1.5f);

		// Drag the bar to move the layer, its edges to change when it starts and stops
		if (!isRoot) {
			const ImVec2 next = ImGui::GetCursorScreenPos();
			const float left = x(lane->start), right = (std::max)(x(lane->end), left + 6.0f);
			ImGui::SetCursorScreenPos(ImVec2(left - 4.0f, at.y));
			ImGui::PushID(static_cast<int>(row.id));
			ImGui::InvisibleButton("##LaneBar", ImVec2(right - left + 8.0f, laneHeight));
			const bool hovered = ImGui::IsItemHovered();
			const float mouseX = ImGui::GetIO().MousePos.x;
			const EffectLaneGrab grab = mouseX < left + 5.0f ? EffectLaneGrab::Start : (mouseX > right - 5.0f ? EffectLaneGrab::End : EffectLaneGrab::Body);
			if (hovered || ImGui::IsItemActive()) {
				const EffectLaneGrab shown = ImGui::IsItemActive() && effectLaneDrag_.layerId == row.id ? effectLaneDrag_.grab : grab;
				ImGui::SetMouseCursor(shown == EffectLaneGrab::Body ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_ResizeEW);
			}
			if (ImGui::IsItemActivated()) {
				effectLaneDrag_ = { row.id, grab, { lane->start, lane->duration }, lane->end - lane->start, timeline / width };
			}
			if (ImGui::IsItemActive() && effectLaneDrag_.layerId == row.id) {
				GameObject* layerObj = FindGameObjectById(row.id, false);
				// A layer that follows the root's timing gets its own the first time it is dragged
				if (layerObj && !layerObj->components.Has(kEffectTimingComponent)) {
					AddComponentByName(*layerObj, kEffectTimingComponent);
					layerObj = FindGameObjectById(row.id, false);
				}
				auto* own = layerObj ? layerObj->components.Get<EffectTimingComponent>(kEffectTimingComponent) : nullptr;
				if (own) {
					const float delta = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f).x * effectLaneDrag_.secondsPerPixel;
					const EffectLaneTiming moved = DragEffectLane(effectLaneDrag_.from, effectLaneDrag_.grab, delta, effectLaneDrag_.shownDuration, effectShowFrames_ ? kEffectFrameSeconds : 0.05f);
					if (moved.start != own->startDelay || moved.duration != own->duration) {
						own->startDelay = moved.start;
						own->duration = moved.duration;
						isSceneDirty_ = true;
					}
				}
			}
			if (ImGui::IsItemDeactivated() && effectLaneDrag_.layerId == row.id) {
				effectLaneDrag_ = {};
				PushUndoSnapshot();
			}
			ImGui::SetItemTooltip("%s", Tr("Drag to move this layer in time; drag an edge to change when it starts or stops."));
			ImGui::PopID();
			ImGui::SetCursorScreenPos(next);
		}
		}
	ImGui::Dummy(ImVec2(0.0f, 0.0f)); // the last lane moved the cursor back: an item makes the child that tall
	ImGui::EndChild();
	ImGui::EndChild();

	// The chosen node's curves: the same values as its Scale / Color tabs or its Effect Curves
	ImGui::SameLine();
	ImGui::BeginChild("##TimelineCurve", ImVec2(0.0f, 0.0f), true);
	GameObject* chosen = SelectedObject();
	if (chosen && EffectRootOf(chosen->id) != rootId) chosen = nullptr;
	ImGui::TextDisabled("%s", std::format("{}: {}", Tr("Curves"), chosen ? chosen->name : std::string("-")).c_str());
	bool drew = false;
	if (auto* p = chosen ? chosen->components.Get<GpuParticlesComponent>(kGpuParticlesComponent) : nullptr; p && p->graph[0] == '\0') {
		if (DrawParticleLifetimeCurves(*p, true, true)) {
			isSceneDirty_ = true;
			PushUndoSnapshot(); // edits of the same object within 0.6 s merge into one step
		}
		drew = true;
	}
	if (chosen && chosen->components.Has(kEffectCurvesComponent)) {
		if (const ComponentInfo* info = ComponentRegistry::Get().Find(kEffectCurvesComponent)) DrawDataComponentInspector(*chosen, *info);
		if (!pendingDataComponentRemoval_.empty()) { // its header's x / Remove Component
			if (GameObject* again = FindGameObjectById(chosen->id, false)) RemoveComponentByName(*again, pendingDataComponentRemoval_);
			pendingDataComponentRemoval_.clear();
		}
		drew = true;
	}
	if (!drew) ImGui::TextWrapped("%s", Tr("Pick a node with particles (size and colour over life) or with Effect Curves to see its curves here."));
	ImGui::EndChild();
	if (changed) {
		isSceneDirty_ = true;
		PushUndoSnapshot();
	}
#endif
}
