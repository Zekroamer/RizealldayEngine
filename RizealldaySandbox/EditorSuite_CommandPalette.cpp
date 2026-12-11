#include "EditorSuiteInternal.h"
#include "EditorTheme.h"

// Command palette (Ctrl+K): commands, scenes, GameObjects and assets in one fuzzy search (EditorCommandPalette.h).

std::vector<EditorSuite::PaletteCommand> EditorSuite::PaletteCommands()
{
	std::vector<PaletteCommand> c;
	const auto add = [&](const char* label, const char* shortcut, std::function<void()> run) { c.push_back({ label, shortcut, std::move(run) }); };
	const bool editing = sceneState_ == EditorSceneState::Edit;

	add("New Scene", "Ctrl+N", [this] { RequestSceneSwitch([this] { NewScene(); return true; }); });
	add("Open Scene...", "", [this] { showOpenSceneModal_ = true; });
	add("Save Scene", "Ctrl+S", [this] {
		if (currentScenePath_.empty()) showSaveSceneAsModal_ = true;
		else SaveScene(currentScenePath_);
	});
	add("Save Scene As...", "", [this] { showSaveSceneAsModal_ = true; });
	if (editing) add("Play", "", [this] { StartPlayMode(); });
	else add("Stop", "", [this] { StopPlayMode(); });
	add("Undo", "Ctrl+Z", [this] { Undo(); });
	add("Redo", "Ctrl+Y", [this] { Redo(); });
	add("Focus in Scene", "F", [this] { FocusSelectedObject(); });
	add("Duplicate", "Ctrl+D", [this] { pendingDuplicateIndex_ = selectedObjectIndex_; });
	add("Delete Selected", "Del", [this] { DeleteSelectedGameObject(); });
	add("Create Empty", "Ctrl+Shift+N", [this] { CreateGameObject("GameObject", GameObjectType::Empty); });
	add("Cube (with Box Collider)", "", [this] { CreateCube("Cube", { 0.0f, 0.5f, 0.0f }); });
	add("Sphere (with Sphere Collider)", "", [this] { CreateSphere("Sphere", { 0.0f, 0.5f, 0.0f }); });
	add("Plane (Ground)", "", [this] { CreatePlane("Plane", { 0.0f, 0.0f, 0.0f }); });
	add("Refresh Asset Database", "Ctrl+R", [this] { RefreshAssetBrowser(); });
	if (!currentProjectRoot_.empty()) {
		add("Import Assets...", "", [this] {
			const std::vector<std::string> files = OpenNativeFilesDialog();
			ImportAssets(std::vector<std::filesystem::path>(files.begin(), files.end()));
		});
	}
	add("Build Scripts (GameScripts.dll)", "Ctrl+Shift+B", [this] { TriggerScriptBuild(); });
	add("Build & Export Game...", "", [this] { showBuildSettingsModal_ = true; });
	add("Effect Studio", "", [this] {
		showEffectEditor_ = true;
		showMaterialGraph_ = false;
	});
	add("Animator", "", [this] { showAnimatorWindow_ = true; });
	add("Timeline", "", [this] { showTimelineWindow_ = true; });
	add("UI Editor", "", [this] { showUIEditorWindow_ = true; });
	add("Profiler", "Ctrl+P", [this] { showProfiler_ = true; });
	add("Input Actions...", "", [this] { showInputActionsWindow_ = true; });
	add("Lighting / Environment", "", [this] {
		focusEnvironmentTab_ = true;
		if (editorLayout_.rightFolded) {
			StudioLayout l = editorLayout_;
			l.rightFolded = false;
			SetEditorLayout(l);
		}
	});
	add("Console", "", [this] {
		focusConsoleTab_ = true;
		if (editorLayout_.bottomFolded) {
			StudioLayout l = editorLayout_;
			l.bottomFolded = false;
			SetEditorLayout(l);
		}
	});
	add("Preview Standalone Game Mode", "F11", [this] { ToggleStandalonePreview(); });
	for (const EditorThemePalette& theme : kEditorThemes) {
		c.push_back({ std::string(Tr("Theme")) + ": " + theme.name, "", [this, name = std::string(theme.name)] {
			ApplyEditorTheme(name);
			if (!isRunningTests_) Localization::SetEditorSettingString("theme", editorTheme_);
		} });
	}
	for (const EditorLayoutPreset& preset : kEditorLayoutPresets) {
		c.push_back({ std::string(Tr("Layout")) + ": " + Tr(preset.name), "", [this, layout = preset.layout] { SetEditorLayout(layout); } });
	}
	return c;
}

void EditorSuite::OpenCommandPalette()
{
	using CommandPalette::Item;
	using CommandPalette::Kind;
	commandPaletteCommands_ = PaletteCommands();
	commandPaletteItems_.clear();
	for (size_t i = 0; i < commandPaletteCommands_.size(); ++i) {
		const PaletteCommand& command = commandPaletteCommands_[i];
		// Shown translated; the English name and the shortcut are searched too
		Item item{ Kind::Command, Tr(command.label.c_str()), command.shortcut, static_cast<uint32_t>(i), {} };
		if (item.label != command.label) item.detail += (item.detail.empty() ? "" : "  ") + command.label;
		commandPaletteItems_.push_back(std::move(item));
	}
	for (const std::string& scene : ProjectScenes()) {
		commandPaletteItems_.push_back({ Kind::Scene, std::filesystem::path(scene).filename().string(), std::filesystem::path(scene).parent_path().generic_string(), 0, scene });
	}
	for (const GameObject& obj : gameObjects_) {
		const GameObject* parent = obj.parentId >= 0 ? FindGameObjectById(static_cast<uint32_t>(obj.parentId), false) : nullptr;
		commandPaletteItems_.push_back({ Kind::Object, obj.name, parent ? parent->name : std::string(), obj.id, {} });
	}
	if (!currentProjectRoot_.empty()) {
		AssetDatabase& db = AssetDb();
		std::vector<std::string> assets;
		for (const std::string& guid : db.AllGuids()) {
			const std::string path = db.PathForGuid(guid);
			if (!path.empty() && !path.ends_with(".scene.json") && std::filesystem::path(path).has_extension()) assets.push_back(path);
		}
		std::sort(assets.begin(), assets.end());
		for (const std::string& path : assets) {
			commandPaletteItems_.push_back({ Kind::Asset, std::filesystem::path(path).filename().string(), std::filesystem::path(path).parent_path().generic_string(), 0, path });
		}
	}
	commandPaletteBuf_[0] = '\0';
	commandPaletteSelection_ = 0;
	commandPaletteOpen_ = true;
	commandPaletteJustOpened_ = true;
}

bool EditorSuite::RunPaletteItem(const CommandPalette::Item& item, bool openAsset)
{
	using CommandPalette::Kind;
	switch (item.kind) {
	case Kind::Command:
		if (item.id >= commandPaletteCommands_.size()) return false;
		commandPaletteCommands_[item.id].run();
		return true;
	case Kind::Scene:
		OpenSceneTab(item.path);
		return true;
	case Kind::Object: {
		const int index = FindGameObjectIndexById(item.id);
		if (index < 0) return false;
		SelectObject(index, false);
		hierarchyScrollToId_ = item.id;
		FocusSelectedObject();
		return true;
	}
	case Kind::Asset: {
		const std::filesystem::path file = AssetDb().ToAbsolute(item.path);
		std::error_code ec;
		if (!std::filesystem::exists(file, ec)) return false;
		NavigateAssetFolder(file.parent_path()); // shown in the Project panel
		SelectAssetForPreview(file);
		if (openAsset) OpenAssetEntry(file);
		return true;
	}
	}
	return false;
}

void EditorSuite::DrawCommandPalette()
{
#ifdef USE_IMGUI
	if (!commandPaletteOpen_) return;
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	const float width = (std::min)(640.0f, viewport->WorkSize.x - 40.0f);
	ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + (viewport->WorkSize.x - width) * 0.5f, viewport->WorkPos.y + 60.0f), ImGuiCond_Always);
	ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
	if (commandPaletteJustOpened_) ImGui::OpenPopup("##CommandPalette");
	if (!ImGui::BeginPopup("##CommandPalette", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
		commandPaletteOpen_ = false; // closed by a click outside
		return;
	}
	if (commandPaletteJustOpened_) {
		ImGui::SetKeyboardFocusHere();
		commandPaletteJustOpened_ = false;
	}
	ImGui::SetNextItemWidth(-1.0f);
	if (ImGui::InputTextWithHint("##PaletteQuery", (std::string(ICON_MD_SEARCH " ") + Tr("Search commands, scenes, objects and assets...")).c_str(),
		commandPaletteBuf_, sizeof(commandPaletteBuf_))) {
		commandPaletteSelection_ = 0;
	}
	const std::vector<size_t> ranked = CommandPalette::Rank(commandPaletteItems_, commandPaletteBuf_, 50);
	bool moved = false;
	if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) { ++commandPaletteSelection_; moved = true; }
	if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) { --commandPaletteSelection_; moved = true; }
	commandPaletteSelection_ = ranked.empty() ? 0 : std::clamp(commandPaletteSelection_, 0, static_cast<int>(ranked.size()) - 1);

	int run = -1;
	bool openAsset = false;
	if (!ranked.empty() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))) {
		run = commandPaletteSelection_;
		openAsset = ImGui::GetIO().KeyShift;
	}

	const float rowH = ImGui::GetTextLineHeightWithSpacing();
	const float listH = rowH * static_cast<float>(std::clamp(static_cast<int>(ranked.size()), 1, 12));
	ImGui::BeginChild("##PaletteResults", ImVec2(0.0f, listH));
	if (ranked.empty()) ImGui::TextDisabled("%s", Tr("Nothing matches."));
	for (size_t r = 0; r < ranked.size(); ++r) {
		const CommandPalette::Item& item = commandPaletteItems_[ranked[r]];
		const char* icon = ICON_MD_BOLT;
		switch (item.kind) {
		case CommandPalette::Kind::Command: icon = ICON_MD_BOLT; break;
		case CommandPalette::Kind::Scene: icon = ICON_MD_MOVIE; break;
		case CommandPalette::Kind::Object: {
			const GameObject* obj = FindGameObjectById(item.id, false);
			icon = obj ? HierarchyIcon(*obj) : ICON_MD_CROP_FREE;
			break;
		}
		case CommandPalette::Kind::Asset: icon = AssetIcon(item.label); break;
		}
		ImGui::PushID(static_cast<int>(r));
		const bool selected = static_cast<int>(r) == commandPaletteSelection_;
		if (ImGui::Selectable(std::format("{}  {}", icon, item.label).c_str(), selected)) {
			run = static_cast<int>(r);
			openAsset = ImGui::GetIO().KeyShift;
		}
		if (selected && moved) ImGui::SetScrollHereY();
		if (!item.detail.empty()) {
			const float detailW = ImGui::CalcTextSize(item.detail.c_str()).x;
			ImGui::SameLine((std::max)(ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - detailW));
			ImGui::TextDisabled("%s", item.detail.c_str());
		}
		ImGui::PopID();
	}
	ImGui::EndChild();
	ImGui::Separator();
	ImGui::TextDisabled("%s", Tr("Up/Down: choose   Enter: run   Shift+Enter: open the asset   Esc: close"));

	const bool close = run >= 0 || ImGui::IsKeyPressed(ImGuiKey_Escape);
	if (close) {
		ImGui::CloseCurrentPopup();
		commandPaletteOpen_ = false;
	}
	ImGui::EndPopup();
	if (run >= 0) {
		const CommandPalette::Item item = commandPaletteItems_[ranked[static_cast<size_t>(run)]]; // the command may rebuild the lists
		RunPaletteItem(item, openAsset);
	}
#endif
}
