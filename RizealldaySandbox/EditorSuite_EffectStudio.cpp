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
	previewLastUsed_ = studioShowsEffect_ ? PreviewClaimant::EffectEditor : PreviewClaimant::GraphWindow; // one preview owner

	// ---- Areas ----
	constexpr float kDivider = 6.0f;
	const ImVec2 avail = ImGui::GetContentRegionAvail();
	const float width = (std::max)(0.0f, avail.x - 2.0f * kDivider);
	const float h = avail.y;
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

	// ---- Middle: the layer's graph slots (or settings), or the graph opened on its own ----
	ImGui::BeginChild("##StudioCenter", ImVec2(areas.center, h), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	std::vector<GraphSlot> slots;
	int activeTab = 0; // 0 = Settings, i + 1 = slot i, -1 = a graph that is not one of the layer's
	if (layer) {
		slots = LayerGraphSlots(layer->components.Get<GpuParticlesComponent>(kGpuParticlesComponent),
			layer->components.Get<TrailComponent>(kTrailComponent), layer->components.Get<MeshMaterialComponent>(kMeshMaterialComponent));
		if (layer->id != studioLayerId_) { // another layer: its first graph opens, else its settings show
			studioLayerId_ = layer->id;
			studioEmptyTab_ = 0;
			const auto first = std::find_if(slots.begin(), slots.end(), [](const GraphSlot& s) { return !s.path.empty(); });
			if (first != slots.end()) OpenMaterialGraph(first->path);
			else CloseOpenGraph();
		}
		if (!materialEditorPath_.empty()) {
			activeTab = -1;
			for (size_t i = 0; i < slots.size(); ++i) {
				if (slots[i].path == materialEditorPath_) activeTab = static_cast<int>(i) + 1;
			}
		} else {
			activeTab = std::clamp(studioEmptyTab_, 0, static_cast<int>(slots.size()));
			if (activeTab > 0 && !slots[activeTab - 1].path.empty()) activeTab = 0;
		}
		// Tabs: Settings, one per graph slot, and a graph opened from elsewhere
		const auto tab = [](const std::string& label, bool active) {
			const bool clicked = ImGui::Selectable(label.c_str(), active, 0, ImVec2(ImGui::CalcTextSize(label.c_str(), nullptr, true).x + 10.0f, 0.0f));
			ImGui::SameLine();
			return clicked;
		};
		if (tab(std::format("{}##StudioTabSettings", Tr("Settings")), activeTab == 0)) {
			CloseOpenGraph();
			studioEmptyTab_ = 0;
		}
		ImGui::SetItemTooltip("%s", Tr("The layer's own components, as in the Inspector"));
		for (size_t i = 0; i < slots.size(); ++i) {
			const std::string label = std::format("{}{}##StudioTab{}", Tr(slots[i].label), slots[i].path.empty() ? " +" : "", i);
			if (!tab(label, activeTab == static_cast<int>(i) + 1)) continue;
			if (slots[i].path.empty()) {
				CloseOpenGraph();
				studioEmptyTab_ = static_cast<int>(i) + 1;
			} else if (slots[i].path != materialEditorPath_) {
				OpenMaterialGraph(slots[i].path);
			}
		}
		if (activeTab == -1) tab(std::format("{}##StudioTabOther", std::filesystem::path(materialEditorPath_).filename().string()), true);
		ImGui::NewLine();
		ImGui::Separator();
	}

	if (layer && activeTab == 0) {
		ImGui::BeginChild("##StudioSettings", ImVec2(0.0f, 0.0f), false);
		DrawLayerComponentsPane(layer, root);
		ImGui::EndChild();
	} else if (layer && activeTab > 0 && slots[activeTab - 1].path.empty()) {
		// An empty slot: a new graph from a template, given to this layer
		const GraphSlot& slot = slots[activeTab - 1];
		const GraphDomainInfo& domain = GraphDomainFor(slot.kind);
		ImGui::TextWrapped("%s", Tr("This layer has no graph here yet. Start one from a template:"));
		ImGui::SetNextItemWidth(220.0f);
		if (ImGui::BeginCombo("##StudioNewGraph", Tr("New Graph..."))) {
			for (const char* t : domain.templates) {
				if (!ImGui::Selectable(Tr(t))) continue;
				const std::string path = CreateGraphFile(slot.kind, layer->name, t);
				size_t capacity = 0;
				char* text = path.empty() ? nullptr : GraphSlotText(*layer, slot.component, slot.field, capacity);
				if (!text) continue;
				strncpy_s(text, capacity, path.c_str(), _TRUNCATE);
				if (auto* p = slot.kind == GraphKind::Particle ? layer->components.Get<GpuParticlesComponent>(kGpuParticlesComponent) : nullptr) {
					p->parameters[0] = '\0'; // the old graph's parameter values do not fit the new one
				}
				isSceneDirty_ = true;
				PushUndoSnapshot();
				OpenMaterialGraph(path);
			}
			ImGui::EndCombo();
		}
		ImGui::TextDisabled("%s", Tr(domain.description));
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
			if (layer && activeTab > 0) {
				const GraphSlot& slot = slots[activeTab - 1];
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
		ImGui::TextDisabled("%s", Tr("Preview"));
		if (studioShowsEffect_) DrawEffectPreviewPane(rootId);
		else DrawGraphPreviewPane();
		if (!materialEditorPath_.empty()) DrawGraphDetailsPane();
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
	ImGui::End();
#endif
}
