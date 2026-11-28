#include "EditorSuiteInternal.h"
#include "SceneTabs.h"
#include "UIComponents.h"
#include "SceneJson.h"
#include <fstream>
#include <sstream>

using EditorSuiteDetail::SceneNameFromPath;
using EditorSuiteDetail::IsSceneFile;

// U7: scene tabs above the viewport, All Scenes list, New Scene from a template, Play from the startup scene.
// Every switch goes through RequestSceneSwitch, so unsaved changes are always asked about first.

namespace {
	std::string ReadTextFile(const std::filesystem::path& file)
	{
		std::ifstream in(file, std::ios::binary);
		std::stringstream text;
		text << in.rdbuf();
		return text.str();
	}
}

std::string EditorSuite::SceneAssetPath(const std::string& scenePath)
{
	if (scenePath.empty() || currentProjectRoot_.empty()) return {};
	return AssetDb().ToAssetPath(std::filesystem::absolute(scenePath).string());
}

void EditorSuite::EnsureSceneTabsLoaded()
{
	if (sceneTabsRoot_ == currentProjectRoot_) return;
	sceneTabsRoot_ = currentProjectRoot_;
	sceneTabs_ = currentProjectRoot_.empty() ? SceneTabs{} : SceneTabs::FromJson(ReadTextFile(currentProjectRoot_ / "Library" / "editor_state.json"));
	// Tabs of scenes deleted since: dropped
	for (const std::string& path : std::vector<std::string>(sceneTabs_.tabs)) {
		std::error_code ec;
		if (!std::filesystem::exists(currentProjectRoot_ / std::filesystem::path(path), ec)) sceneTabs_.Removed(path);
	}
}

void EditorSuite::SaveSceneTabs()
{
	if (isRunningTests_ && !sceneTabsInTests_) return;
	if (currentProjectRoot_.empty()) return;
	std::error_code ec;
	std::filesystem::create_directories(currentProjectRoot_ / "Library", ec);
	EditorSuiteDetail::WriteFileAtomic(currentProjectRoot_ / "Library" / "editor_state.json", sceneTabs_.ToJson());
}

void EditorSuite::NoteSceneOpened(const std::string& scenePath)
{
	if (sceneState_ != EditorSceneState::Edit || prefabMode_.active) return; // Play switches and Prefab Mode are not tabs
	EnsureSceneTabsLoaded();
	const std::string asset = SceneAssetPath(scenePath);
	if (asset.empty() || !IsSceneFile(asset)) return;
	sceneTabs_.Opened(asset, sceneTabsFromHistory_);
	SaveSceneTabs();
}

void EditorSuite::OpenSceneTab(const std::string& assetPath, int historyStep)
{
	if (assetPath.empty() || currentProjectRoot_.empty()) return;
	const std::string file = AssetDb().ToAbsolute(assetPath).string();
	RequestSceneSwitch([this, file, historyStep] {
		sceneTabsFromHistory_ = historyStep != 0;
		const bool ok = LoadScene(file);
		sceneTabsFromHistory_ = false;
		if (!ok && historyStep != 0) sceneTabs_.StepFailed(historyStep < 0);
		return ok;
	});
}

void EditorSuite::GoSceneHistory(int direction)
{
	EnsureSceneTabsLoaded();
	const std::string target = direction < 0 ? sceneTabs_.Back() : sceneTabs_.Forward();
	if (target.empty()) return;
	OpenSceneTab(target, direction);
	if (!pendingSceneSwitch_ && SceneAssetPath(currentScenePath_) != target) {
		// Not opened now and not waiting for the user: it was refused (missing file), stay where we are
		sceneTabs_.StepFailed(direction < 0);
	}
}

std::string EditorSuite::ProjectStartupScene() const
{
	if (currentProjectRoot_.empty()) return {};
	std::string startup;
	if (const auto settings = SceneJson::Parse(ReadTextFile(currentProjectRoot_ / "ProjectSettings" / "project.json"))) {
		SceneJson::Read(*settings, "startupScene", startup);
	}
	return startup;
}

bool EditorSuite::SetProjectStartupScene(const std::string& assetPath)
{
	if (currentProjectRoot_.empty() || assetPath.empty()) return false;
	const std::filesystem::path file = currentProjectRoot_ / "ProjectSettings" / "project.json";
	auto settings = SceneJson::Parse(ReadTextFile(file));
	if (!settings || !settings->is_object()) settings = SceneJson::Json::object();
	(*settings)["startupScene"] = assetPath;
	if (!EditorSuiteDetail::WriteFileAtomic(file, SceneJson::DumpCompact(*settings))) {
		LogMessage(std::format("[Project] Could not write {}", file.string()), 2);
		return false;
	}
	const std::string absolute = AssetDb().ToAbsolute(assetPath).string();
	strncpy_s(buildStartupSceneBuf_, absolute.c_str(), sizeof(buildStartupSceneBuf_) - 1); // the export uses it too
	LogMessage(std::format("[Project] Startup scene is now {}.", assetPath), 0);
	return true;
}

std::vector<std::string> EditorSuite::ProjectScenes()
{
	std::vector<std::string> scenes;
	if (currentProjectRoot_.empty()) return scenes;
	AssetDatabase& db = AssetDb();
	for (const std::string& guid : db.AllGuids()) {
		const std::string path = db.PathForGuid(guid);
		if (IsSceneFile(path)) scenes.push_back(path);
	}
	std::sort(scenes.begin(), scenes.end());
	return scenes;
}

std::string EditorSuite::DuplicateSceneAsset(const std::string& assetPath)
{
	namespace fs = std::filesystem;
	if (assetPath.empty() || currentProjectRoot_.empty()) return {};
	const fs::path source = AssetDb().ToAbsolute(assetPath);
	const std::string name = SceneNameFromPath(source);
	fs::path target;
	std::error_code ec;
	for (int n = 1; n < 1000; ++n) {
		target = source.parent_path() / std::format("{} Copy{}.scene.json", name, n == 1 ? std::string() : std::format(" {}", n));
		if (!fs::exists(target, ec)) break;
	}
	if (!fs::copy_file(source, target, ec) || ec) { // the .meta stays behind: the copy gets its own GUID
		LogMessage(std::format("[Scene] Could not duplicate {}: {}", assetPath, ec.message()), 2);
		return {};
	}
	AssetDb().Refresh();
	const std::string copy = AssetDb().ToAssetPath(target.string());
	LogMessage(std::format("[Scene] Duplicated {} as {}.", assetPath, copy), 0);
	return copy;
}

bool EditorSuite::CreateSceneFromTemplate(const std::string& name, SceneTemplate kind)
{
	namespace fs = std::filesystem;
	if (currentProjectRoot_.empty()) return false;
	std::string base;
	for (char c : name) base += (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') ? '_' : c;
	if (base.find_first_not_of(" \t") == std::string::npos) base = "New Scene";
	const fs::path dir = currentProjectRoot_ / "Assets" / "Scenes";
	std::error_code ec;
	fs::create_directories(dir, ec);
	fs::path file = dir / (base + ".scene.json");
	for (int n = 2; fs::exists(file, ec); ++n) file = dir / std::format("{} {}.scene.json", base, n);

	NewScene(); // Main Camera, Directional Light, Ground Plane
	if (kind != SceneTemplate::Basic3D) {
		for (const GameObject& obj : gameObjects_) {
			const bool keep = obj.type == GameObjectType::Camera || (kind == SceneTemplate::UIMenu && obj.type == GameObjectType::DirectionalLight);
			if (!keep) QueueDeleteGameObjectById(obj.id);
		}
		ProcessPendingDeletes();
		if (kind == SceneTemplate::UIMenu) CreateUIObject(UIObjectKind::Canvas);
	}
	ResetUndoHistory();
	if (!SaveScene(file.string())) return false;
	NoteSceneOpened(currentScenePath_);
	return true;
}

void EditorSuite::PlayFromStartupScene()
{
	const std::string startup = ProjectStartupScene();
	if (sceneState_ != EditorSceneState::Edit || startup.empty()) return;
	const std::string file = AssetDb().ToAbsolute(startup).string();
	std::error_code ec;
	if (!std::filesystem::exists(file, ec)) {
		LogMessage(std::format("[Scene] The startup scene {} does not exist (Build Settings or the All Scenes list sets it).", startup), 1);
		return;
	}
	StartPlayMode();
	// A script-style scene switch: Stop comes back to the scene being edited, unsaved changes included
	if (SceneAssetPath(currentScenePath_) != startup) RequestSceneLoad(file);
}

void EditorSuite::DrawSceneTabsBar()
{
#ifdef USE_IMGUI
	EnsureSceneTabsLoaded();
	const ImGuiIO& io = ImGui::GetIO();
	ImGui::SetNextWindowPos(ImVec2(0.0f, ImGui::GetFrameHeight() + kTopBarHeight));
	ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, kSceneTabsHeight));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 3.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 2.0f));
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus;
	if (!ImGui::Begin("##SceneTabsBar", nullptr, flags)) {
		ImGui::End();
		ImGui::PopStyleVar(2);
		return;
	}
	const bool editing = sceneState_ == EditorSceneState::Edit && !prefabMode_.active;
	const std::string current = SceneAssetPath(currentScenePath_);
	const std::string startup = ProjectStartupScene();

	// Back / Forward
	ImGui::BeginDisabled(!editing || !sceneTabs_.CanGoBack());
	if (ImGui::SmallButton(ICON_MD_ARROW_BACK "##SceneBack")) GoSceneHistory(-1);
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("%s", Tr("Previous scene (Alt+Left)"));
	ImGui::SameLine(0.0f, 2.0f);
	ImGui::BeginDisabled(!editing || !sceneTabs_.CanGoForward());
	if (ImGui::SmallButton(ICON_MD_ARROW_FORWARD "##SceneForward")) GoSceneHistory(+1);
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("%s", Tr("Next scene (Alt+Right)"));
	ImGui::SameLine(0.0f, 10.0f);

	// One tab per scene; the open one is highlighted, an untitled scene shows as its own tab
	std::string closeTab;
	const auto tab = [&](const std::string& path, const std::string& label, bool isCurrent) {
		ImGui::PushID(path.c_str());
		if (isCurrent) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_TabSelected));
		const std::string shown = std::format("{}{}{}{}", sceneTabs_.IsPinned(path) ? ICON_MD_PUSH_PIN " " : "", path == startup ? ICON_MD_STAR " " : "",
			label, isCurrent && isSceneDirty_ ? " *" : "");
		const bool clicked = ImGui::SmallButton(shown.c_str());
		if (isCurrent) ImGui::PopStyleColor();
		if (!path.empty()) {
			ImGui::SetItemTooltip("%s", path.c_str());
			if (clicked && !isCurrent && editing) OpenSceneTab(path);
			if (ImGui::IsItemClicked(ImGuiMouseButton_Middle)) closeTab = path;
			if (ImGui::BeginPopupContextItem("##SceneTabMenu")) {
				if (ImGui::MenuItem(TrId(sceneTabs_.IsPinned(path) ? "Unpin" : "Pin"))) { sceneTabs_.TogglePin(path); SaveSceneTabs(); }
				if (ImGui::MenuItem(TrId("Set as Startup Scene"), nullptr, path == startup)) SetProjectStartupScene(path);
				if (ImGui::MenuItem(TrId("Duplicate Scene"))) { const std::string copy = DuplicateSceneAsset(path); if (!copy.empty() && editing) OpenSceneTab(copy); }
				if (ImGui::MenuItem(TrId("Reveal in Project"))) {
					currentDirectory_ = AssetDb().ToAbsolute(path).parent_path();
					selectedAssetPath_ = AssetDb().ToAbsolute(path);
				}
				ImGui::Separator();
				if (ImGui::MenuItem(TrId("Close Tab"))) closeTab = path;
				ImGui::EndPopup();
			}
			ImGui::SameLine(0.0f, 0.0f);
			if (ImGui::SmallButton(ICON_MD_CLOSE "##SceneTabClose")) closeTab = path;
			ImGui::SetItemTooltip("%s", Tr("Close the tab (the scene file stays)"));
		}
		ImGui::SameLine(0.0f, 6.0f);
		ImGui::PopID();
	};
	bool currentShown = false;
	for (const std::string& path : sceneTabs_.tabs) {
		const bool isCurrent = path == current;
		currentShown = currentShown || isCurrent;
		tab(path, SceneNameFromPath(path), isCurrent);
	}
	if (!currentShown) tab(current, current.empty() ? std::string(Tr("Untitled")) : SceneNameFromPath(current), true);
	if (!closeTab.empty()) {
		sceneTabs_.Close(closeTab);
		SaveSceneTabs();
	}

	// + New Scene
	if (ImGui::SmallButton(ICON_MD_ADD "##NewSceneFromTemplate")) {
		strncpy_s(newSceneNameBuf_, "New Scene", sizeof(newSceneNameBuf_) - 1);
		ImGui::OpenPopup("##NewScenePopup");
	}
	ImGui::SetItemTooltip("%s", Tr("New scene from a template"));
	if (ImGui::BeginPopup("##NewScenePopup")) {
		ImGui::TextUnformatted(Tr("New Scene"));
		ImGui::SetNextItemWidth(220.0f);
		ImGui::InputText("##NewSceneName", newSceneNameBuf_, sizeof(newSceneNameBuf_));
		ImGui::RadioButton(TrId("3D Basic: Camera + Light + Floor"), &newSceneTemplate_, static_cast<int>(SceneTemplate::Basic3D));
		ImGui::RadioButton(TrId("Empty: Camera only"), &newSceneTemplate_, static_cast<int>(SceneTemplate::Empty));
		ImGui::RadioButton(TrId("2D / UI Menu: Camera + Canvas"), &newSceneTemplate_, static_cast<int>(SceneTemplate::UIMenu));
		ImGui::TextDisabled("%s", Tr("Saved as Assets/Scenes/<name>.scene.json"));
		ImGui::BeginDisabled(currentProjectRoot_.empty() || !editing);
		if (ImGui::Button(TrId("Create"), ImVec2(120.0f, 0.0f))) {
			const std::string name = newSceneNameBuf_;
			const SceneTemplate kind = static_cast<SceneTemplate>(newSceneTemplate_);
			RequestSceneSwitch([this, name, kind] { return CreateSceneFromTemplate(name, kind); });
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::EndPopup();
	}
	ImGui::SameLine(0.0f, 6.0f);

	// All Scenes: every scene of the project from the asset database (read when the list opens, not every frame)
	if (ImGui::SmallButton((std::string(Tr("All Scenes")) + " " ICON_MD_ARROW_DROP_DOWN "##AllScenes").c_str())) {
		allScenesCache_ = ProjectScenes();
		allScenesSearch_[0] = '\0';
		ImGui::OpenPopup("##AllScenesPopup");
	}
	ImGui::SetItemTooltip("%s", Tr("Every scene in the project: open, set the startup scene, duplicate"));
	if (ImGui::BeginPopup("##AllScenesPopup")) {
		ImGui::SetNextItemWidth(320.0f);
		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		ImGui::InputTextWithHint("##AllScenesSearch", Tr("Search scenes..."), allScenesSearch_, sizeof(allScenesSearch_));
		const auto contains = [](std::string text, std::string part) {
			for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			for (char& c : part) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return text.find(part) != std::string::npos;
		};
		if (allScenesCache_.empty()) ImGui::TextDisabled("%s", Tr("No scenes in this project yet."));
		bool refreshList = false;
		if (ImGui::BeginChild("##AllScenesList", ImVec2(420.0f, 260.0f))) {
			std::string folder;
			for (const std::string& path : allScenesCache_) {
				if (allScenesSearch_[0] != '\0' && !contains(path, allScenesSearch_)) continue;
				const std::string parent = std::filesystem::path(path).parent_path().generic_string();
				if (parent != folder) { folder = parent; ImGui::SeparatorText(folder.c_str()); }
				ImGui::PushID(path.c_str());
				const std::string row = std::format("{}{} {}", path == startup ? ICON_MD_STAR " " : "", ICON_MD_LANDSCAPE, SceneNameFromPath(path));
				if (ImGui::Selectable(row.c_str(), path == current, ImGuiSelectableFlags_AllowOverlap, ImVec2(250.0f, 0.0f)) && path != current && editing) {
					OpenSceneTab(path);
					ImGui::CloseCurrentPopup();
				}
				ImGui::SameLine(260.0f);
				if (ImGui::SmallButton(ICON_MD_STAR "##SetStartup")) SetProjectStartupScene(path);
				ImGui::SetItemTooltip("%s", Tr("Set as Startup Scene"));
				ImGui::SameLine();
				if (ImGui::SmallButton(ICON_MD_CONTENT_COPY "##Duplicate")) refreshList = !DuplicateSceneAsset(path).empty();
				ImGui::SetItemTooltip("%s", Tr("Duplicate Scene"));
				ImGui::PopID();
			}
		}
		ImGui::EndChild();
		if (refreshList) allScenesCache_ = ProjectScenes(); // not while the list is being walked
		ImGui::EndPopup();
	}
	ImGui::End();
	ImGui::PopStyleVar(2);
#endif
}
