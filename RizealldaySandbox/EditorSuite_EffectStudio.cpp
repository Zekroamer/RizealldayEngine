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
		CloseShaderFile(); // saves an edited file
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
	const GameObject* selected = SelectedObject();
	const uint32_t rootId = showEffectEditor_ && selected ? EffectRootOf(selected->id) : 0;
	GameObject* root = rootId != 0 ? FindGameObjectById(rootId, false) : nullptr;
	studioShowsEffect_ = root && root->components.Has(kEffectTimingComponent);
	GameObject* layer = studioShowsEffect_ ? FindGameObjectById(selected->id, false) : nullptr;
	const uint32_t layerId = layer ? layer->id : 0; // the pointers are looked up again after the layer area
	if (!layer) studioGraphHidden_ = false; // the graph alone is always in front
	// The open graph is in the middle unless the Viewer tab is in front of it (the graph stays open)
	const auto graphShown = [this] { return !materialEditorPath_.empty() && !studioGraphHidden_; };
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
	previewLastUsed_ = studioShowsEffect_ && !graphShown() ? PreviewClaimant::EffectEditor : PreviewClaimant::GraphWindow;

	if (studioShowsEffect_) {
		BeginStudioToolbar(ICON_MD_AUTO_AWESOME, "Effect", prefabMode_.active ? prefabMode_.prefab : root->name, isSceneDirty_);
		ImGui::TextDisabled("%s", Tr("Pick a node on the left, edit it on the right; the timeline below sets when each node plays."));
		EndStudioToolbar();
	}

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
	const auto tab = [](const std::string& label, bool active) {
		const bool clicked = ImGui::Selectable(label.c_str(), active, 0, ImVec2(ImGui::CalcTextSize(label.c_str(), nullptr, true).x + 10.0f, 0.0f));
		ImGui::SameLine();
		return clicked;
	};
	const bool codeOpen = !shaderEditorPath_.empty();
	if (!codeOpen) studioCodeActive_ = false;
	const auto codeTab = [&] { // the shader file, * while it has edits that are not saved
		const std::string label = std::format("{}{}##StudioTabCode", std::filesystem::path(shaderEditorPath_).filename().string(),
			shaderEditorText_ != shaderEditorSavedText_ ? " *" : "");
		if (tab(label, studioCodeActive_)) studioCodeActive_ = true;
		ImGui::SetItemTooltip("%s", Tr("The shader file. Ctrl+S saves it: every graph that calls it is rebuilt."));
	};
	if (layer) {
		slots = LayerGraphSlots(layer->components.Get<GpuParticlesComponent>(kGpuParticlesComponent),
			layer->components.Get<TrailComponent>(kTrailComponent), layer->components.Get<MeshMaterialComponent>(kMeshMaterialComponent),
			layer->components.Get<ScreenEffectComponent>(kScreenEffectComponent));
		if (layer->id != studioLayerId_) { // another node: its parameters show; a graph that is not one of its own closes
			studioLayerId_ = layer->id;
			if (std::none_of(slots.begin(), slots.end(), [&](const GraphSlot& s) { return !s.path.empty() && s.path == materialEditorPath_; })) CloseOpenGraph();
		}
		for (const GraphSlot& s : slots) {
			if (!s.path.empty() && s.path == materialEditorPath_) openSlot = &s;
		}
		// The root without a look of its own has only its timing (left): no parameter tabs, a list of nodes instead
		showTabs = layer != root;
		for (const char* c : { kGpuParticlesComponent, kTrailComponent, kMeshMaterialComponent, kDecalComponent, kEffectCurvesComponent, kScreenEffectComponent }) {
			showTabs = showTabs || layer->components.Has(c);
		}
		static constexpr const char* kTabTips[] = {
			"Life, how many particles at most, on / off and ready-made presets",
			"How many are born and where: rate, bursts, the emitter's shape",
			"Where the node sits and how particles move: speed, direction, gravity, floor",
			"How the node and its particles turn",
			"How big: the node's scale, size over life, stretch",
			"Colour and brightness over life",
			"How it is drawn: texture, sprite shape, blending, a model's, a decal's or a screen effect's look",
			"Material and particle graphs, curves" };
		static_assert(std::size(kTabTips) == std::size(kEffectParamTabNames));
		// The middle: the Viewer, and a graph opened under Advanced as a second tab
		if (tab(std::format("{}##StudioTabViewer", Tr("Viewer")), !graphShown() && !studioCodeActive_)) {
			FlushMaterialGraph(); // the graph keeps its tab and its last edit
			studioGraphHidden_ = true;
			studioCodeActive_ = false;
		}
		ImGui::SetItemTooltip("%s", Tr("The effect alone. Drag to turn around it, mouse wheel to move closer."));
		if (!materialEditorPath_.empty() && tab(std::format("{}##StudioTabGraph", std::filesystem::path(materialEditorPath_).filename().string()), graphShown() && !studioCodeActive_)) {
			studioGraphHidden_ = false;
			studioCodeActive_ = false;
		}
		if (codeOpen) codeTab();
		ImGui::NewLine();
		ImGui::Separator();
		// The right: the node's parameter tabs while no graph is open
		studioParamTabs_.clear();
		if (showTabs && !graphShown()) {
			for (size_t i = 0; i < std::size(kEffectParamTabNames); ++i) studioParamTabs_.push_back(kTabTips[i]);
		}
	}

	if (!layer && codeOpen) { // the graph alone (or nothing) and a shader file
		if (!materialEditorPath_.empty() && tab(std::format("{}##StudioTabGraph", std::filesystem::path(materialEditorPath_).filename().string()), !studioCodeActive_)) {
			studioCodeActive_ = false;
		}
		codeTab();
		ImGui::NewLine();
		ImGui::Separator();
	}
	const bool showCode = codeOpen && (studioCodeActive_ || (!layer && materialEditorPath_.empty()));
	if (showCode) {
		DrawShaderCodePane();
	} else if (layer && !graphShown()) {
		DrawEffectPreviewPane(rootId);
	} else {
		if (!materialEditorPath_.empty()) {
			// Where else this graph is used: the open scene now, prefabs from the background scan
			UpdateStudioPrefabScan();
			std::vector<std::string> users;
			for (GameObject& obj : gameObjects_) {
				const std::vector<GraphSlot> objSlots = LayerGraphSlots(obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent),
					obj.components.Get<TrailComponent>(kTrailComponent), obj.components.Get<MeshMaterialComponent>(kMeshMaterialComponent),
					obj.components.Get<ScreenEffectComponent>(kScreenEffectComponent));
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
	const bool graphAreaFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && graphShown() && !showCode;
	if (showCode && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) shortcutWindowFocusedNow_ = true; // typing code: the scene's keys stay quiet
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
		if (layer && !graphShown()) {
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
		const bool detailsFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && graphShown();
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

std::vector<ShaderFileError> EditorSuite::CheckShaderFile(const std::string& assetPath, const std::string& text)
{
	// The file alone, then an empty pixel shader: its own mistakes come back on its own lines
	const std::string source = "#include \"GraphCommon.hlsli\"\n#line 1 \"" + assetPath + "\"\n" + text +
		"\n#line 1 \"check\"\nfloat4 main() : SV_TARGET0 { return float4(0.0, 0.0, 0.0, 0.0); }\n";
	std::string why;
	if (dxc_.TryCompileShaderSource(source, L"ShaderFile.PS.hlsl", L"ps_6_0", &why)) return {};
	std::vector<ShaderFileError> errors = ParseShaderFileErrors(why, assetPath);
	if (errors.empty()) errors.push_back({ 0, why.empty() ? std::string("The file does not compile.") : why });
	return errors;
}

bool EditorSuite::OpenShaderFile(const std::string& assetPath)
{
	if (assetPath.empty()) return false;
	if (assetPath == shaderEditorPath_) {
		studioCodeActive_ = true;
		return true;
	}
	if (!CloseShaderFile()) return false; // the open file could not be saved: keep showing it
	if (!LoadShaderFileText(assetPath)) {
		LogMessage("[Shader] Not found: " + assetPath, 2);
		return false;
	}
	studioCodeActive_ = true;
	return true;
}

bool EditorSuite::LoadShaderFileText(const std::string& assetPath)
{
	const std::filesystem::path file = ResolveAssetPath(assetPath);
	std::ifstream in(file, std::ios::binary);
	if (!in) return false;
	const std::string disk((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	RecordAssetFile(shaderEditorRecord_, file, &disk);
	shaderEditorText_ = disk;
	if (shaderEditorText_.starts_with("\xEF\xBB\xBF")) shaderEditorText_.erase(0, 3);
	shaderEditorSavedText_ = shaderEditorText_;
	shaderEditorPath_ = assetPath;
	shaderEditorErrors_ = CheckShaderFile(assetPath, shaderEditorText_);
	return true;
}

bool EditorSuite::SaveShaderFile()
{
	if (shaderEditorPath_.empty()) return false;
	const std::string path = shaderEditorPath_;
	if (KeepPulledVersion(shaderEditorRecord_, ResolveAssetPath(path), shaderEditorText_, "Shader", path, [&] { LoadShaderFileText(path); })) {
		return true; // the tab shows the pulled version
	}
	if (!WriteProjectFile(ResolveAssetPath(shaderEditorPath_), shaderEditorText_)) {
		LogMessage("[Shader] Could not write " + shaderEditorPath_ + ": it is read-only or another program uses it", 2);
		return false;
	}
	RecordAssetFile(shaderEditorRecord_, ResolveAssetPath(shaderEditorPath_), &shaderEditorText_);
	shaderEditorSavedText_ = shaderEditorText_;
	shaderEditorErrors_ = CheckShaderFile(shaderEditorPath_, shaderEditorText_);
	// Graphs that call it look at their files on the next use instead of within half a second
	const std::filesystem::path saved = ResolveAssetPath(shaderEditorPath_);
	for (auto& caches : graphCaches_) {
		for (auto& [path, entry] : caches) {
			if (std::any_of(entry.shaderFiles.begin(), entry.shaderFiles.end(), [&](const auto& f) { return ResolveAssetPath(f.first) == saved; })) {
				entry.lastCheck = -1.0;
			}
		}
	}
	LogMessage("[Shader] Saved " + shaderEditorPath_ + (shaderEditorErrors_.empty() ? std::string() : " (it has errors)"), shaderEditorErrors_.empty() ? 0 : 1);
	return true;
}

bool EditorSuite::CloseShaderFile()
{
	if (shaderEditorPath_.empty()) return true;
	if (shaderEditorText_ != shaderEditorSavedText_ && !SaveShaderFile()) return false; // the edits stay open, not lost
	shaderEditorPath_.clear();
	shaderEditorText_.clear();
	shaderEditorSavedText_.clear();
	shaderEditorErrors_.clear();
	studioCodeActive_ = false;
	return true;
}

std::string EditorSuite::CreateShaderFile(const std::string& name, const std::string& function)
{
	if (currentProjectRoot_.empty()) return {};
	namespace fs = std::filesystem;
	std::string base;
	for (char c : name) base += (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ' ') ? c : '_';
	if (base.empty()) base = "Shader";
	std::string assetPath = "Assets/Shaders/" + base + ".hlsl";
	std::error_code ec;
	for (int n = 1; fs::exists(currentProjectRoot_ / fs::path(assetPath), ec); ++n) assetPath = std::format("Assets/Shaders/{} {}.hlsl", base, n);
	const std::string fn = function.empty() ? std::string("Effect") : function;
	const std::string text = std::format(
		"// Shader functions for the Shader Function node of the Material, Particle and Mesh graphs.\n"
		"// Each one: float4 Name(float4 a, float4 b, float4 c, float4 d) - the node's inputs A..D, widened to float4.\n"
		"// Saving rebuilds every graph that calls a function of this file.\n"
		"\n"
		"float4 {}(float4 a, float4 b, float4 c, float4 d)\n"
		"{{\n"
		"    // Example: a soft wave across input A (connect a UV), coloured by B\n"
		"    const float wave = 0.5 + 0.5 * sin(a.x * 12.0 + a.y * 6.0);\n"
		"    return float4(b.rgb * wave, wave);\n"
		"}}\n", fn);
	const fs::path file = currentProjectRoot_ / fs::path(assetPath);
	fs::create_directories(file.parent_path(), ec);
	if (!WriteProjectFile(file, text)) return {};
	AssetDb().Refresh();
	return assetPath;
}

void EditorSuite::DrawShaderCodePane()
{
#ifdef USE_IMGUI
	// Toolbar: save, close, what the compiler says
	const bool edited = shaderEditorText_ != shaderEditorSavedText_;
	BeginStudioToolbar(ICON_MD_CODE, "Shader File", shaderEditorPath_, edited);
	if (StudioToolButton(ICON_MD_SAVE, "ShaderSave", Tr("Save (Ctrl+S). Every graph that calls a function of this file is rebuilt."), edited)) SaveShaderFile();
	if (StudioToolButton(ICON_MD_CLOSE, "ShaderClose", Tr("Close the file (it is saved first)"))) {
		EndStudioToolbar();
		CloseShaderFile();
		return;
	}
	if (shaderEditorErrors_.empty()) ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.5f, 1.0f), "%s", Tr("Compiles"));
	EndStudioToolbar();
	for (size_t i = 0; i < shaderEditorErrors_.size() && i < 4; ++i) {
		const ShaderFileError& e = shaderEditorErrors_[i];
		const std::string text = e.line > 0 ? std::format("{} {}: {}", Tr("Line"), e.line, e.message) : e.message;
		ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", text.c_str());
	}
	const ImGuiIO& io = ImGui::GetIO();
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) SaveShaderFile();

	// The text with line numbers beside it: both scroll together because the text box is as tall as the text
	ImGui::BeginChild("##ShaderCode", ImVec2(0.0f, 0.0f), true, ImGuiWindowFlags_HorizontalScrollbar);
	const float lineHeight = ImGui::GetTextLineHeight();
	const int lines = static_cast<int>(std::count(shaderEditorText_.begin(), shaderEditorText_.end(), '\n')) + 1;
	const float padding = ImGui::GetStyle().FramePadding.y;
	const float gutter = ImGui::CalcTextSize("00000").x + 8.0f;
	const ImVec2 start = ImGui::GetCursorScreenPos();
	ImDrawList* draw = ImGui::GetWindowDrawList();
	for (int line = 1; line <= lines; ++line) {
		const float y = start.y + padding + static_cast<float>(line - 1) * lineHeight;
		const bool wrong = std::any_of(shaderEditorErrors_.begin(), shaderEditorErrors_.end(), [&](const ShaderFileError& e) { return e.line == line; });
		if (wrong) draw->AddRectFilled(ImVec2(start.x, y), ImVec2(start.x + ImGui::GetContentRegionAvail().x, y + lineHeight), IM_COL32(150, 40, 40, 90));
		const std::string number = std::to_string(line);
		draw->AddText(ImVec2(start.x + gutter - 6.0f - ImGui::CalcTextSize(number.c_str()).x, y), wrong ? IM_COL32(255, 120, 120, 255) : IM_COL32(120, 120, 130, 255), number.c_str());
	}
	ImGui::SetCursorScreenPos(ImVec2(start.x + gutter, start.y));
	const auto resize = [](ImGuiInputTextCallbackData* data) {
		if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
			auto* s = static_cast<std::string*>(data->UserData);
			s->resize(static_cast<size_t>(data->BufTextLen));
			data->Buf = s->data();
		}
		return 0;
	};
	const float height = (std::max)(ImGui::GetContentRegionAvail().y, static_cast<float>(lines + 2) * lineHeight + padding * 2.0f);
	ImGui::InputTextMultiline("##ShaderText", shaderEditorText_.data(), shaderEditorText_.capacity() + 1, ImVec2((std::max)(ImGui::GetContentRegionAvail().x, 200.0f), height),
		ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackResize, resize, &shaderEditorText_);
	ImGui::EndChild();
#endif
}
