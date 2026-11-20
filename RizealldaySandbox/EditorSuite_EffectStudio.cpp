#include "EditorSuiteInternal.h"
#include "GraphDomain.h"
#include "StudioGraphs.h"
#include "StudioLayout.h"
#include <fstream>
#include <sstream>

// Effect Studio (Fase 4D): one window for effects and their graphs.
// layers + timeline | the selected layer's graph (or its settings) | preview + details.
// The pure parts are StudioLayout.h (areas, dividers) and StudioGraphs.h (graph slots, "Used in N").

void EditorSuite::CloseOpenGraph()
{
	FlushMaterialGraph();
	if (!materialEditor_.dirty) materialEditorPath_.clear(); // a file that could not be saved stays open
}

namespace {
	/// Worker thread: every prefab under <root>/Assets, reusing the text of files whose write time did not change.
	/// Only reads files; `cancel` stops it (a project change).
	EditorSuite::StudioPrefabTexts ScanPrefabTexts(std::filesystem::path root, EditorSuite::StudioPrefabTexts known,
		std::shared_ptr<std::atomic<bool>> cancel)
	{
		namespace fs = std::filesystem;
		constexpr std::string_view kEnding = ".prefab.json";
		EditorSuite::StudioPrefabTexts found;
		std::error_code ec;
		for (auto it = fs::recursive_directory_iterator(root / "Assets", fs::directory_options::skip_permission_denied, ec);
			!ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
			if (cancel->load()) return {};
			if (!it->is_regular_file(ec)) continue;
			const std::string file = it->path().filename().string();
			if (!file.ends_with(kEnding)) continue;
			const auto written = it->last_write_time(ec);
			const std::string key = it->path().generic_string();
			if (auto k = known.find(key); k != known.end() && k->second.written == written) {
				found.emplace(key, std::move(k->second));
				continue;
			}
			std::ifstream in(it->path(), std::ios::binary);
			std::stringstream text;
			text << in.rdbuf();
			found[key] = { written, file.substr(0, file.size() - kEnding.size()), text.str() };
		}
		return found;
	}
}

void EditorSuite::UpdateStudioPrefabScan()
{
#ifdef USE_IMGUI
	const double now = ImGui::GetTime();
	if (studioPrefabRoot_ != currentProjectRoot_) { // another project: drop what the old one found
		if (studioPrefabCancel_) studioPrefabCancel_->store(true);
		studioPrefabScan_ = {}; // waits for the cancelled worker (it stops at the next file)
		studioPrefabs_.clear();
		studioPrefabsScanned_ = false;
		studioPrefabRoot_ = currentProjectRoot_;
		studioPrefabScanAt_ = -1.0;
		++studioPrefabGeneration_;
	}
	if (studioPrefabScan_.valid() && studioPrefabScan_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
		StudioPrefabTexts found = studioPrefabScan_.get();
		bool same = found.size() == studioPrefabs_.size();
		for (const auto& [key, prefab] : found) {
			const auto old = studioPrefabs_.find(key);
			same = same && old != studioPrefabs_.end() && old->second.written == prefab.written;
		}
		studioPrefabs_ = std::move(found);
		if (!same || !studioPrefabsScanned_) ++studioPrefabGeneration_; // the uses are counted again only after a change
		studioPrefabsScanned_ = true;
		studioPrefabScanAt_ = now;
	}
	if (!studioPrefabScan_.valid() && !currentProjectRoot_.empty() && (studioPrefabScanAt_ < 0.0 || now - studioPrefabScanAt_ > 3.0)) {
		studioPrefabCancel_ = std::make_shared<std::atomic<bool>>(false);
		studioPrefabScan_ = std::async(std::launch::async, ScanPrefabTexts, currentProjectRoot_, studioPrefabs_, studioPrefabCancel_);
	}
#endif
}

void EditorSuite::DrawEffectStudioWindow()
{
#ifdef USE_IMGUI
	// Large and centred the first time: three areas need room
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowSize(ImVec2((std::min)(1600.0f, viewport->WorkSize.x * 0.9f), (std::min)(860.0f, viewport->WorkSize.y * 0.85f)), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + viewport->WorkSize.y * 0.5f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
	bool open = true;
	const bool visible = ImGui::Begin(TrId("Effect Studio"), &open);
	if (!open) {
		showEffectEditor_ = false;
		showMaterialGraph_ = false;
	}
	if (!visible || !open) {
		ImGui::End();
		return;
	}
	if (!studioLayoutLoaded_) {
		studioLayout_ = LoadStudioLayout();
		studioLayoutLoaded_ = true;
	}

	// What the window shows: the effect of the selection (when opened for effects), else only the open graph
	const GameObject* selected = (selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size())) ? &gameObjects_[selectedObjectIndex_] : nullptr;
	const uint32_t rootId = showEffectEditor_ && selected ? EffectRootOf(selected->id) : 0;
	GameObject* root = rootId != 0 ? FindGameObjectById(rootId, false) : nullptr;
	studioShowsEffect_ = root && root->components.Has(kEffectTimingComponent);
	GameObject* layer = studioShowsEffect_ ? FindGameObjectById(selected->id, false) : nullptr;
	const uint32_t layerId = layer ? layer->id : 0; // the pointers are looked up again after the layer area
	if (!studioShowsEffect_ && effectPreviewRoot_ != 0) StopEffectPreview();
	if (studioShowsEffect_ && effectPreviewRoot_ != 0 && effectPreviewRoot_ != rootId) {
		StopEffectPreview(); // another effect got selected: its layers all show again
		effectMutedLayers_.clear();
		effectSoloLayer_ = 0;
	}
	// An effect that just came up plays at once (once: Stop keeps it stopped)
	if (!studioShowsEffect_) studioAutoPreviewRoot_ = 0;
	else if (rootId != studioAutoPreviewRoot_ && sceneState_ == EditorSceneState::Edit) {
		studioAutoPreviewRoot_ = rootId;
		if (effectPreviewRoot_ != rootId) StartEffectPreview(rootId);
	}
	// One preview owner: the effect in the Viewer, or the open graph (on its own, or from Advanced)
	previewLastUsed_ = studioShowsEffect_ && materialEditorPath_.empty() ? PreviewClaimant::EffectEditor : PreviewClaimant::GraphWindow;

	// ---- Areas ----
	constexpr float kDivider = 6.0f;
	const ImVec2 avail = ImGui::GetContentRegionAvail();
	const float width = (std::max)(0.0f, avail.x - 2.0f * kDivider);
	// An effect gets the timeline under the three areas
	const StudioBottom bottom = studioShowsEffect_ ? SolveStudioBottom(avail.y - kDivider, studioLayout_) : StudioBottom{};
	const float h = studioShowsEffect_ ? (std::max)(avail.y - kDivider - bottom.height, 50.0f) : avail.y;
	StudioLayout effective = studioLayout_;
	if (!showEffectEditor_) effective.leftFolded = true; // opened for a graph: the layer area waits behind its button
	const StudioAreas areas = SolveStudioLayout(width, effective);
	const auto saveLayout = [&] { SaveStudioLayout(studioLayout_); };
	const auto divider = [&](const char* id, StudioDivider which, bool active) {
		ImGui::SameLine(0.0f, 0.0f);
		if (!active) { // a folded side has no divider to drag
			ImGui::Dummy(ImVec2(kDivider, h));
			ImGui::SameLine(0.0f, 0.0f);
			return;
		}
		ImGui::InvisibleButton(id, ImVec2(kDivider, h));
		const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
		if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
		if (ImGui::IsItemActivated()) studioDragStart_ = studioLayout_;
		if (ImGui::IsItemActive()) {
			StudioLayout start = studioDragStart_;
			start.leftFolded = effective.leftFolded;
			const StudioLayout moved = DragDivider(start, which, ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f).x, width);
			studioLayout_.left = moved.left;
			studioLayout_.right = moved.right;
		}
		if (ImGui::IsItemDeactivated()) saveLayout();
		const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
		const float x = (a.x + b.x) * 0.5f;
		ImGui::GetWindowDrawList()->AddLine(ImVec2(x, a.y), ImVec2(x, b.y), ImGui::GetColorU32(hot ? ImGuiCol_SeparatorActive : ImGuiCol_Separator), hot ? 2.0f : 1.0f);
		ImGui::SameLine(0.0f, 0.0f);
	};
	// A folded side keeps a strip with its unfold button (disabled while the window is too narrow for it)
	const auto foldedStrip = [&](const char* id, const char* arrow, float stripWidth, bool canOpen) {
		ImGui::BeginChild(id, ImVec2(stripWidth, h), true, ImGuiWindowFlags_NoScrollbar);
		ImGui::BeginDisabled(!canOpen);
		const bool clicked = ImGui::SmallButton(arrow);
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("%s", canOpen ? Tr("Show this area") : Tr("The window is too narrow for this area: make it wider"));
		ImGui::EndChild();
		return clicked;
	};

	// ---- Left: the effect's layers ----
	if (areas.leftShown) {
		ImGui::BeginChild("##StudioLeft", ImVec2(areas.left, h), true);
		if (ImGui::SmallButton("<##StudioFoldLeft")) {
			studioLayout_.leftFolded = true;
			saveLayout();
		}
		ImGui::SetItemTooltip("%s", Tr("Fold this area"));
		ImGui::SameLine();
		ImGui::TextDisabled("%s", Tr("Layers"));
		DrawEffectLayersPane();
		ImGui::EndChild();
	} else {
		if (foldedStrip("##StudioLeftFolded", ">##StudioUnfoldLeft", areas.left, effective.leftFolded)) {
			showEffectEditor_ = true; // opened for a graph: now with the effect of the selection
			studioLayout_.leftFolded = false;
			saveLayout();
		}
	}
	divider("##StudioDividerLeft", StudioDivider::Left, areas.leftShown);
	// The layer area can add, delete or replace objects (New Effect opens Prefab Mode): look both up again
	if (layer) {
		root = FindGameObjectById(rootId, false);
		layer = root ? FindGameObjectById(layerId, false) : nullptr;
		if (!layer) root = nullptr;
	}

	// ---- Middle: the node's parameter tabs, or a graph (opened under Advanced, from the Project panel or a list) ----
	ImGui::BeginChild("##StudioCenter", ImVec2(areas.center, h), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	std::vector<GraphSlot> slots;
	const GraphSlot* openSlot = nullptr; // the node's graph slot that holds the open graph
	bool showTabs = false;
	if (layer) {
		slots = LayerGraphSlots(layer->components.Get<GpuParticlesComponent>(kGpuParticlesComponent),
			layer->components.Get<TrailComponent>(kTrailComponent), layer->components.Get<MeshMaterialComponent>(kMeshMaterialComponent));
		if (layer->id != studioLayerId_) { // another node: its parameters show; a graph that is not one of its own closes
			studioLayerId_ = layer->id;
			if (std::none_of(slots.begin(), slots.end(), [&](const GraphSlot& s) { return !s.path.empty() && s.path == materialEditorPath_; })) CloseOpenGraph();
		}
		for (const GraphSlot& s : slots) {
			if (!s.path.empty() && s.path == materialEditorPath_) openSlot = &s;
		}
		// The root without a look of its own has only its timing (left): no parameter tabs, a list of nodes instead
		showTabs = layer != root;
		for (const char* c : { kGpuParticlesComponent, kTrailComponent, kMeshMaterialComponent, kDecalComponent, kEffectCurvesComponent }) {
			showTabs = showTabs || layer->components.Has(c);
		}
		const auto tab = [](const std::string& label, bool active) {
			const bool clicked = ImGui::Selectable(label.c_str(), active, 0, ImVec2(ImGui::CalcTextSize(label.c_str(), nullptr, true).x + 10.0f, 0.0f));
			ImGui::SameLine();
			return clicked;
		};
		static constexpr const char* kTabTips[] = {
			"Life, how many particles at most, on / off and ready-made presets",
			"How many are born and where: rate, bursts, the emitter's shape",
			"Where the node sits and how particles move: speed, direction, gravity, floor",
			"How the node and its particles turn",
			"How big: the node's scale, size over life, stretch",
			"Colour and brightness over life",
			"How it is drawn: texture, sprite shape, blending, a model's or a decal's look",
			"Material and particle graphs, curves" };
		static_assert(std::size(kTabTips) == std::size(kEffectParamTabNames));
		// The middle: the Viewer, and a graph opened under Advanced as a second tab
		if (tab(std::format("{}##StudioTabViewer", Tr("Viewer")), materialEditorPath_.empty())) CloseOpenGraph();
		ImGui::SetItemTooltip("%s", Tr("The effect alone. Drag to turn around it, mouse wheel to move closer."));
		if (!materialEditorPath_.empty()) tab(std::format("{}##StudioTabGraph", std::filesystem::path(materialEditorPath_).filename().string()), true);
		ImGui::NewLine();
		ImGui::Separator();
		// The right: the node's parameter tabs while no graph is open
		studioParamTabs_.clear();
		if (showTabs && materialEditorPath_.empty()) {
			for (size_t i = 0; i < std::size(kEffectParamTabNames); ++i) studioParamTabs_.push_back(kTabTips[i]);
		}
	}

	if (layer && materialEditorPath_.empty()) {
		DrawEffectPreviewPane(rootId);
	} else {
		if (!materialEditorPath_.empty()) {
			// Where else this graph is used: the open scene now, prefabs from the background scan
			UpdateStudioPrefabScan();
			std::vector<std::string> users;
			for (GameObject& obj : gameObjects_) {
				const std::vector<GraphSlot> objSlots = LayerGraphSlots(obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent),
					obj.components.Get<TrailComponent>(kTrailComponent), obj.components.Get<MeshMaterialComponent>(kMeshMaterialComponent));
				if (std::any_of(objSlots.begin(), objSlots.end(), [&](const GraphSlot& s) { return s.path == materialEditorPath_; })) users.push_back(obj.name);
			}
			// In Prefab Mode the objects above ARE the open prefab: skip its file, count the scene waiting behind it
			const std::string openPrefab = prefabMode_.active ? prefabMode_.prefab : std::string();
			if (studioUsesPath_ != materialEditorPath_ || studioUsesGeneration_ != studioPrefabGeneration_ || studioUsesPrefabMode_ != openPrefab) {
				studioUsesPath_ = materialEditorPath_;
				studioUsesGeneration_ = studioPrefabGeneration_;
				studioUsesPrefabMode_ = openPrefab;
				std::vector<std::pair<std::string, std::string>> texts;
				for (const auto& [key, prefab] : studioPrefabs_) {
					if (openPrefab.empty() || prefab.name != openPrefab) texts.emplace_back(prefab.name, prefab.text);
				}
				studioPrefabUsers_ = CountGraphUses(AssetDb().FindGuid(materialEditorPath_), materialEditorPath_,
					prefabMode_.active ? prefabMode_.sceneJson : std::string(), texts).users;
			}
			users.insert(users.end(), studioPrefabUsers_.begin(), studioPrefabUsers_.end());
			const std::string usesLabel = studioPrefabsScanned_ ? std::format("{} {}##StudioUses", Tr("Used in"), users.size())
				: std::format("{} {} ({})##StudioUses", Tr("Used in"), users.size(), Tr("Counting..."));
			if (ImGui::SmallButton(usesLabel.c_str())) ImGui::OpenPopup("##StudioUsesList");
			ImGui::SetItemTooltip("%s", Tr("Objects in the open scene and in the project's prefabs that use this graph. Click for the list."));
			if (ImGui::BeginPopup("##StudioUsesList")) {
				for (const std::string& user : users) ImGui::TextUnformatted(user.c_str());
				if (users.empty()) ImGui::TextDisabled("%s", Tr("Nothing uses it yet."));
				ImGui::EndPopup();
			}
			if (layer && openSlot) {
				const GraphSlot& slot = *openSlot;
				ImGui::SameLine();
				ImGui::BeginDisabled(studioPrefabsScanned_ && users.size() <= 1);
				if (ImGui::SmallButton(TrId("Make Unique"))) {
					FlushMaterialGraph(); // the copy gets the last edit
					if (const std::string copy = MakeGraphUnique(layer->id, slot.component, slot.field); !copy.empty()) OpenMaterialGraph(copy);
				}
				ImGui::EndDisabled();
				ImGui::SetItemTooltip("%s", Tr("Copies this graph to a new file that only this layer uses. The others keep the shared one."));
			}
		}
		DrawGraphCanvasPane();
	}
	// The graph area (canvas, palette, toolbar): Ctrl+Z / Ctrl+Y / Delete belong to the graph, the scene's stay quiet
	const bool graphAreaFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !materialEditorPath_.empty();
	ImGui::EndChild();
	const auto graphKeys = [this] {
		shortcutWindowFocusedNow_ = true;
		const ImGuiIO& io = ImGui::GetIO();
		if (io.WantTextInput || !io.KeyCtrl) return;
		if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z)) materialEditor_.Undo();
		if (ImGui::IsKeyPressed(ImGuiKey_Y) || (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z))) materialEditor_.Redo();
	};
	if (graphAreaFocused) graphKeys();
	divider("##StudioDividerRight", StudioDivider::Right, areas.rightShown);

	// ---- Right: preview + details ----
	if (areas.rightShown) {
		ImGui::BeginChild("##StudioRight", ImVec2(areas.right, h), true);
		if (ImGui::SmallButton(">##StudioFoldRight")) {
			studioLayout_.rightFolded = true;
			saveLayout();
		}
		ImGui::SetItemTooltip("%s", Tr("Fold this area"));
		ImGui::SameLine();
		if (layer && materialEditorPath_.empty()) {
			// The node's parameters, one tab per category
			ImGui::TextDisabled("%s", layer->name.c_str());
			if (!studioParamTabs_.empty()) {
				for (size_t i = 0; i < studioParamTabs_.size(); ++i) {
					const EffectParamTab which = static_cast<EffectParamTab>(i);
					const std::string label = std::format("{}##StudioParamTab{}", Tr(kEffectParamTabNames[i]), i);
					if (i > 0 && ImGui::GetContentRegionAvail().x < ImGui::CalcTextSize(label.c_str(), nullptr, true).x + 16.0f) ImGui::NewLine();
					if (ImGui::Selectable(label.c_str(), studioParamTab_ == which, 0, ImVec2(ImGui::CalcTextSize(label.c_str(), nullptr, true).x + 10.0f, 0.0f))) studioParamTab_ = which;
					ImGui::SetItemTooltip("%s", Tr(studioParamTabs_[i]));
					ImGui::SameLine();
				}
				ImGui::NewLine();
			}
			ImGui::Separator();
			ImGui::BeginChild("##StudioSettings", ImVec2(0.0f, 0.0f), false);
			DrawLayerComponentsPane(layer, root, studioParamTabs_.empty() ? EffectParamTab::Common : studioParamTab_);
			ImGui::EndChild();
		} else {
			ImGui::TextDisabled("%s", Tr("Preview"));
			DrawGraphPreviewPane();
			if (!materialEditorPath_.empty()) DrawGraphDetailsPane();
		}
		// The details edit the graph: its undo keys work here too
		const bool detailsFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !materialEditorPath_.empty();
		ImGui::EndChild();
		if (detailsFocused) graphKeys();
	} else {
		if (foldedStrip("##StudioRightFolded", "<##StudioUnfoldRight", areas.right, studioLayout_.rightFolded)) {
			studioLayout_.rightFolded = false;
			saveLayout();
		}
	}
	// ---- Bottom: transport + timeline (effects only); its divider drags up and down ----
	if (studioShowsEffect_) {
		if (bottom.shown) {
			ImGui::InvisibleButton("##StudioDividerBottom", ImVec2(avail.x, kDivider));
			const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
			if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
			if (ImGui::IsItemActivated()) studioDragStart_ = studioLayout_;
			if (ImGui::IsItemActive()) studioLayout_.bottom = DragBottomDivider(studioDragStart_, ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f).y, avail.y - kDivider).bottom;
			if (ImGui::IsItemDeactivated()) saveLayout();
			const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
			const float y = (a.y + b.y) * 0.5f;
			ImGui::GetWindowDrawList()->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), ImGui::GetColorU32(hot ? ImGuiCol_SeparatorActive : ImGuiCol_Separator), hot ? 2.0f : 1.0f);
			ImGui::BeginChild("##StudioBottom", ImVec2(0.0f, bottom.height), true);
			if (ImGui::SmallButton("v##StudioFoldBottom")) {
				studioLayout_.bottomFolded = true;
				saveLayout();
			}
			ImGui::SetItemTooltip("%s", Tr("Fold this area"));
			ImGui::SameLine();
			ImGui::TextDisabled("%s", Tr("Timeline"));
			ImGui::SameLine();
			DrawEffectTimelinePane();
			ImGui::EndChild();
		} else {
			ImGui::Dummy(ImVec2(avail.x, kDivider));
			ImGui::BeginChild("##StudioBottomFolded", ImVec2(0.0f, bottom.height), true, ImGuiWindowFlags_NoScrollbar);
			ImGui::BeginDisabled(!studioLayout_.bottomFolded);
			if (ImGui::SmallButton("^##StudioUnfoldBottom")) {
				studioLayout_.bottomFolded = false;
				saveLayout();
			}
			ImGui::EndDisabled();
			ImGui::SetItemTooltip("%s", studioLayout_.bottomFolded ? Tr("Show this area") : Tr("The window is too short for this area: make it taller"));
			ImGui::SameLine();
			ImGui::TextDisabled("%s", Tr("Timeline"));
			ImGui::EndChild();
		}
	}
	ImGui::End();
#endif
}
