#include "EditorSuiteInternal.h"
#include "SceneJson.h"
#include "GraphDomain.h"

using EditorSuiteDetail::SceneNameFromPath;
using EditorSuiteDetail::IsSceneFile;

void EditorSuite::SelectAssetForPreview(const std::filesystem::path& assetPath)
{
	if (!dxCommon_ || dxCommon_->IsDeviceLost()) {
		return;
	}

	if (currentPreviewAssetPath_ == assetPath.string() && (currentPreviewTextureHandle_ != 0 || previewModel_ != nullptr)) {
		selectedAssetPath_ = assetPath;
		focusDetailsTab_ = true;
		return;
	}

	ReleasePreviewResources();
	selectedAssetPath_ = assetPath;
	currentPreviewAssetPath_ = assetPath.string();

	if (assetPath.empty() || !std::filesystem::exists(assetPath) || std::filesystem::is_directory(assetPath)) {
		return;
	}

	std::string ext = assetPath.extension().string();
	std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

	if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".dds") {
		currentPreviewTextureHandle_ = TextureManager::GetInstance()->LoadPreviewTexture(assetPath.string());
		focusDetailsTab_ = true;
	} else if (ext == ".obj" || ext == ".fbx" || ext == ".gltf" || ext == ".glb") {
		previewModel_ = Model::CreatePreviewFromFile(assetPath.string());
		if (previewModel_) {
			previewVertexCount_ = previewModel_->GetTotalVertexCount();
			previewTriangleCount_ = previewModel_->GetTotalTriangleCount();
			Vector3 center = { 0.0f, 0.0f, 0.0f };
			float maxExtent = 2.0f;
			previewModel_->GetBounds(center, maxExtent);
			previewModelScale_ = 1.65f / (std::max)(maxExtent, 0.001f);
			previewModelOffset_ = center;
			previewRotationY_ = 0.0f;

			if (!previewObject3d_) {
				previewObject3d_ = std::make_unique<Object3d>();
				previewObject3d_->Initialize();
			}
			previewObject3d_->SetCamera(&previewCamera_);
			previewObject3d_->SetModel(previewModel_.get(), true);
			if (Material* mat = previewObject3d_->GetMaterial()) {
				mat->color = { 1.0f, 1.0f, 1.0f, 1.0f };
				mat->enableLighting = 1;
				mat->lightingType = 4;
				mat->shininess = 32.0f;
				mat->specularColor = { 0.6f, 0.6f, 0.6f };
				mat->receiveShadows = 0;
			}
		}
		focusDetailsTab_ = true;
	}
}

void EditorSuite::ReleasePreviewResources()
{
	if (currentPreviewTextureHandle_ != 0) {
		TextureManager::GetInstance()->ReleasePreviewTexture();
		currentPreviewTextureHandle_ = 0;
	}
	if (previewObject3d_) {
		previewObject3d_->SetModel(nullptr, true);
	}
	if (previewModel_) {
		// Model::~Model() queues its vertex and index buffers into dxCommon_->DeferRelease()
		previewModel_.reset();
	}
	previewVertexCount_ = 0;
	previewTriangleCount_ = 0;
	currentPreviewAssetPath_.clear();
}


AssetDatabase& EditorSuite::AssetDb() const
{
#ifndef USE_IMGUI
	assetDatabase_.SetReadOnly(true); // exported games never write .meta files
#endif
	assetDatabase_.SetRoot(currentProjectRoot_);
	return assetDatabase_;
}

int EditorSuite::RepointAssetReferences(const std::string& from, const std::string& to)
{
	AssetDatabase& db = AssetDb();
	auto lower = [](std::string s) {
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	};
	const std::string fromKey = lower(from);
	// Returns the new path when `path` is `from` itself or lies inside the moved folder
	auto repoint = [&](const std::string& path, std::string& outNew) {
		const std::string assetPath = db.ToAssetPath(path);
		if (assetPath.empty()) return false;
		const std::string key = lower(assetPath);
		if (key != fromKey && !(key.starts_with(fromKey) && key.size() > fromKey.size() && key[fromKey.size()] == '/')) return false;
		outNew = to + assetPath.substr(from.size());
		return true;
	};

	int changed = 0;
	// A renamed prefab file: its instances follow (they link by name)
	const std::string prefabSuffix = ".prefab.json";
	const auto prefabName = [&](const std::string& path) {
		const std::string file = std::filesystem::path(path).filename().string();
		return lower(file).ends_with(prefabSuffix) ? file.substr(0, file.size() - prefabSuffix.size()) : std::string();
	};
	if (const std::string oldName = prefabName(from), newName = prefabName(to); !oldName.empty() && !newName.empty() && oldName != newName) {
		for (GameObject& obj : gameObjects_) {
			if (obj.prefabSource != oldName) continue;
			obj.prefabSource = newName;
			++changed;
		}
		bool tileSetChanged = false; // Mapchip tiles link their prefab by name too
		for (MapchipTileKind& kind : mapTileSet_.kinds) {
			if (kind.prefab != oldName) continue;
			kind.prefab = newName;
			tileSetChanged = true;
		}
		if (tileSetChanged) SaveMapchipTileSet();
		ClearPrefabCache();
	}
	if (std::string newSet; repoint(mapTileSetPath_, newSet)) { // the open scene's tile set file
		mapTileSetPath_ = newSet;
		++changed;
	}
	std::string moved;
	for (GameObject& obj : gameObjects_) {
		for (std::string* path : { &obj.texturePath, &obj.modelPath, &obj.audioClipName }) {
			if (repoint(*path, moved)) {
				*path = moved;
				++changed;
			}
		}
		// Asset fields of data components (e.g. the Animator's controller)
		for (const auto& entry : obj.components.Entries()) {
			const ComponentInfo* info = ComponentRegistry::Get().Find(entry.name);
			if (!info || !entry.data) continue;
			for (const ComponentField& field : info->fields) {
				if (field.type != ComponentFieldType::Asset) continue;
				char* text = static_cast<char*>(entry.data->Data()) + field.offset;
				if (repoint(std::string(text, strnlen(text, field.size)), moved)) {
					strncpy_s(text, field.size, moved.c_str(), _TRUNCATE);
					++changed;
				}
			}
		}
	}
	if (repoint(skybox_.GetCubemapPath(), moved)) {
		skybox_.SetCubemapPath(moved);
		++changed;
	}
	for (SceneScreenEffect& effect : sceneScreenEffects_) {
		if (repoint(effect.file, moved)) {
			effect.file = moved;
			++changed;
		}
	}
	// File-path state of the editor itself (not part of the scene content)
	if (repoint(currentScenePath_, moved)) {
		const std::string oldScenePath = currentScenePath_;
		currentScenePath_ = db.ToAbsolute(moved).string();
		FollowMovedSceneReport(oldScenePath);
		if (!openFileRecord_.path.empty()) openFileRecord_.path = currentScenePath_; // a move is not a change of the content
		strncpy_s(openScenePathBuf_, currentScenePath_.c_str(), sizeof(openScenePathBuf_) - 1);
		if (!prefabMode_.active) currentSceneName_ = SceneNameFromPath(currentScenePath_); // renamed in the Project panel: the Hierarchy header follows
	}
	if (repoint(buildStartupSceneBuf_, moved)) {
		strncpy_s(buildStartupSceneBuf_, db.ToAbsolute(moved).string().c_str(), sizeof(buildStartupSceneBuf_) - 1);
	}
	// The project's startup scene too: otherwise the project (and a teammate's clone) opens another scene next time
	if (!currentProjectRoot_.empty()) {
		const std::filesystem::path projectFile = currentProjectRoot_ / "ProjectSettings" / "project.json";
		std::ifstream in(projectFile, std::ios::binary);
		std::stringstream text;
		text << in.rdbuf();
		in.close();
		std::string startup;
		if (std::optional<SceneJson::Json> settings = SceneJson::Parse(text.str()); settings && SceneJson::Read(*settings, "startupScene", startup) &&
			repoint(startup, moved)) {
			(*settings)["startupScene"] = moved;
			if (WriteProjectFile(projectFile, SceneJson::DumpCompact(*settings))) {
				LogMessage(std::format("[Project] Startup scene is now {}.", moved), 0);
			} else {
				LogMessage(std::format("[Project] Could not update the startup scene in {}.", projectFile.string()), 2);
			}
		}
	}
	if (repoint(materialEditorPath_, moved)) materialEditorPath_ = moved; // the graph window saves to the new name
	if (repoint(shaderEditorPath_, moved)) shaderEditorPath_ = moved;     // so does the code tab
	resolvedAssetCache_.clear();
	ClearPrefabCache();
	return changed;
}

bool EditorSuite::MoveAssetAndUpdateReferences(const std::string& from, const std::string& to)
{
	if (sceneState_ != EditorSceneState::Edit) {
		LogMessage("[Assets] Stop Play mode before moving or renaming assets.", 1);
		return false;
	}
	AssetDatabase& db = AssetDb();
	const std::string src = db.ToAssetPath(from);
	const std::string dst = db.ToAssetPath(to);
	const bool wasSelected = !selectedAssetPath_.empty() && db.ToAssetPath(std::filesystem::absolute(selectedAssetPath_).string()) == src;
	if (wasSelected) ReleasePreviewResources();

	std::string error;
	if (!db.MoveAsset(src.empty() ? from : src, dst.empty() ? to : dst, &error)) {
		LogMessage(std::format("[Assets] Cannot move '{}': {}", from, error), 2);
		return false;
	}
	const int changed = RepointAssetReferences(src, dst);
	if (changed > 0) isSceneDirty_ = true;
	EnsureSceneTabsLoaded();
	sceneTabs_.Renamed(src, dst); // tabs follow a renamed scene or folder
	SaveSceneTabs();
	if (wasSelected) selectedAssetPath_ = db.ToAbsolute(dst);
	// Keep browsing the same folder when it (or one of its parents) was the one moved
	const std::string browsing = db.ToAssetPath(std::filesystem::absolute(currentDirectory_).string());
	if (!browsing.empty() && (browsing == src || browsing.starts_with(src + "/"))) {
		currentDirectory_ = db.ToAbsolute(dst + browsing.substr(src.size()));
	}
	LogMessage(std::format("[Assets] Moved '{}' -> '{}' ({} reference(s) in this scene updated).", src, dst, changed), 0);
	return true;
}

bool EditorSuite::DeleteAssetToRecycleBin(const std::string& path)
{
	if (sceneState_ != EditorSceneState::Edit) {
		LogMessage("[Assets] Stop Play mode before deleting assets.", 1);
		return false;
	}
	AssetDatabase& db = AssetDb();
	const std::string assetPath = db.ToAssetPath(path);
	if (!selectedAssetPath_.empty() && db.ToAssetPath(std::filesystem::absolute(selectedAssetPath_).string()) == assetPath) {
		ReleasePreviewResources();
		selectedAssetPath_.clear();
	}
	std::string error;
	if (!db.DeleteAsset(path, &error)) {
		LogMessage(std::format("[Assets] Cannot delete '{}': {}", path, error), 2);
		return false;
	}
	resolvedAssetCache_.clear();
	ClearPrefabCache();
	EnsureSceneTabsLoaded();
	sceneTabs_.Removed(assetPath);
	SaveSceneTabs();
	// The graph window must not write the deleted file (or a file of a deleted folder) back on its next edit
	const auto deleted = [&](const std::string& open) {
		return !assetPath.empty() && open.size() >= assetPath.size() && _strnicmp(open.c_str(), assetPath.c_str(), assetPath.size()) == 0 &&
			(open.size() == assetPath.size() || open[assetPath.size()] == '/');
	};
	if (deleted(materialEditorPath_)) {
		materialEditorPath_.clear();
		materialEditor_.MarkSaved(); // nothing left to save
	}
	if (deleted(shaderEditorPath_)) {
		shaderEditorSavedText_ = shaderEditorText_; // closing must not write it back
		CloseShaderFile();
	}
	LogMessage(std::format("[Assets] Moved '{}' to the recycle bin.", assetPath), 0);
	return true;
}

#ifdef USE_IMGUI
namespace {
	// Colour of a file's icon in the Project panel, by kind
	ImVec4 AssetBadgeColor(const std::string& filename)
	{
		std::string ext = std::filesystem::path(filename).extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".dds") return ImVec4(0.9f, 0.4f, 0.6f, 1.0f);
		if (ext == ".obj" || ext == ".fbx" || ext == ".gltf" || ext == ".glb") return ImVec4(0.3f, 0.8f, 0.9f, 1.0f);
		if (GraphDomainForFile(filename)) return ImVec4(1.0f, 0.7f, 0.3f, 1.0f);
		if (filename.ends_with(".prefab.json")) return ImVec4(0.4f, 0.65f, 1.0f, 1.0f);
		if (ext == ".json") return ImVec4(0.9f, 0.5f, 0.2f, 1.0f);
		if (ext == ".csv") return ImVec4(0.2f, 0.8f, 0.3f, 1.0f);
		if (ext == ".hlsl" || ext == ".hlsli") return ImVec4(0.7f, 0.5f, 0.95f, 1.0f);
		if (ext == ".wav" || ext == ".mp3" || ext == ".ogg" || ext == ".m4a" || ext == ".wma") return ImVec4(0.4f, 0.9f, 0.7f, 1.0f);
		if (ext == ".cpp") return ImVec4(0.35f, 0.75f, 1.0f, 1.0f);
		if (ext == ".h" || ext == ".hpp") return ImVec4(0.65f, 0.55f, 1.0f, 1.0f);
		return ImVec4(0.7f, 0.7f, 0.7f, 1.0f);
	}
}
#endif

void EditorSuite::NavigateAssetFolder(const std::filesystem::path& dir)
{
	std::error_code ec;
	if (!std::filesystem::is_directory(dir, ec)) return;
	assetHistory_.Visit(currentDirectory_, dir);
	currentDirectory_ = dir;
	assetTreeReveal_ = dir;
}

void EditorSuite::OpenAssetEntry(const std::filesystem::path& file)
{
	const std::string filename = file.filename().string();
	std::string ext = file.extension().string();
	std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	std::error_code ec;
	const std::string assetPath = AssetDb().ToAssetPath(std::filesystem::absolute(file, ec).string());
	if (IsSceneFile(file) && !IsPathInsideProject(file)) {
		LogMessage(std::format("[Scene] '{}' is outside the current project and cannot be opened.", filename), 1);
	} else if (IsSceneFile(file)) {
		RequestSceneSwitch([this, path = file.string()] { return LoadScene(path); });
	} else if (ext == ".hlsl") {
		OpenShaderFile(assetPath); // the Studio's code tab
	} else if (ext == ".cpp" || ext == ".h" || ext == ".hpp") {
		OpenFileInVisualStudio(file);
	} else if (GraphDomainForFile(filename)) {
		showEffectEditor_ = false; // the graph on its own (the layer area waits behind its button)
		OpenMaterialGraph(assetPath);
	} else if (filename.ends_with(".prefab.json")) {
		// An effect opens in the Effect Studio, any other prefab gets one instance at the origin
		const std::string prefabName = filename.substr(0, filename.size() - std::string_view(".prefab.json").size());
		std::ifstream prefabFile(file, std::ios::binary);
		const std::string prefabText((std::istreambuf_iterator<char>(prefabFile)), std::istreambuf_iterator<char>());
		if (prefabText.find(std::string("\"") + kEffectTimingComponent + "\"") != std::string::npos) {
			OpenEffectAsset(prefabName);
		} else if (const uint32_t newId = InstantiatePrefabNow(prefabName, { 0.0f, 0.0f, 0.0f }); newId != 0) {
			selectedObjectIndex_ = FindGameObjectIndexById(newId);
			isSceneDirty_ = true;
			if (sceneState_ == EditorSceneState::Edit) PushUndoSnapshot();
		}
	}
}

void EditorSuite::OpenLogSource(const LogEntry& log)
{
	std::filesystem::path file = log.sourceFile;
	std::error_code ec;
	if (file.is_relative() && !std::filesystem::exists(file, ec)) {
		// Compilers print paths relative to the project they built
		for (const std::filesystem::path& base : { ResolveGameScriptsDir(), currentProjectRoot_, std::filesystem::path("..") }) {
			if (!base.empty() && std::filesystem::exists(base / file, ec)) {
				file = base / file;
				break;
			}
		}
	}
	if (!std::filesystem::exists(file, ec)) {
		LogMessage(std::format("[Console] Cannot find {}.", log.sourceFile), 1);
		return;
	}
	std::string ext = file.extension().string();
	std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	if (ext == ".hlsl" || ext == ".hlsli") {
		if (const std::string assetPath = AssetDb().ToAssetPath(std::filesystem::absolute(file, ec).string()); !assetPath.empty()) {
			OpenShaderFile(assetPath); // project shaders are edited in the Studio's code tab
			return;
		}
	}
	OpenFileInVisualStudio(file, log.sourceLine);
}

void EditorSuite::DrawProjectAndConsolePanel()
{
#ifdef USE_IMGUI
	ImGuiIO& io = ImGui::GetIO();
	const EditorAreas& areas = editorAreas_;
	ImGui::SetNextWindowPos(ImVec2(0.0f, areas.top + areas.middle));
	ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, areas.bottom));
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;

	if (ImGui::Begin(TrId("Project / Console"), nullptr, flags)) {
		if (ImGui::BeginTabBar("BottomPanelTabs")) {
			// TAB 1: PROJECT (Asset Browser with Subfolder Navigation)
			if (ImGui::BeginTabItem(TrId("Project"))) {
				bottomPanelTab_ = 0;
				// Moves requested by drag & drop run after the listing (the entries are being iterated)
				std::string pendingMoveFrom;
				std::string pendingMoveTo;
				AssetDatabase& assetDb = AssetDb();
				// "Assets/..." path of a Project panel entry, "" when it is not a managed asset (engine folders, scripts)
				auto managedAssetPath = [&](const std::filesystem::path& p) {
					std::error_code aec;
					return assetDb.ToAssetPath(std::filesystem::absolute(p, aec).string());
				};
				// Right-click menu, drag source and folder drop target of one entry
				auto assetItemInteractions = [&](const std::filesystem::path& p, const std::string& assetPath, bool isDirectory) {
					if (assetPath.empty() || assetPath == "Assets") return;
					if (ImGui::BeginPopupContextItem()) {
						if (ImGui::MenuItem(TrId("Rename..."))) {
							assetRenameTarget_ = p;
							strncpy_s(assetRenameBuf_, p.filename().string().c_str(), sizeof(assetRenameBuf_) - 1);
							openAssetRenamePopup_ = true;
						}
						if (ImGui::MenuItem(TrId("Delete"))) {
							assetDeleteTarget_ = p;
							openAssetDeletePopup_ = true;
						}
						if (!isDirectory && assetPath.ends_with(".vfxscreen.json")) {
							const int inScene = SceneScreenEffectIndex(assetPath);
							if (ImGui::MenuItem(inScene >= 0 ? TrId("Remove from Scene") : TrId("Add to Scene"))) {
								if (inScene >= 0) RemoveScreenEffectFromScene(inScene);
								else AddScreenEffectToScene(assetPath);
							}
						}
						if (const std::string file = p.filename().string(); !isDirectory && file.ends_with(".prefab.json") && ImGui::MenuItem(TrId("Open in Prefab Mode"))) {
							OpenPrefabMode(file.substr(0, file.size() - std::string_view(".prefab.json").size()));
						}
						ImGui::Separator();
						ImGui::TextDisabled(Tr("GUID: %s"), isDirectory ? "(folder)" : assetDb.FindGuid(assetPath).c_str());
						ImGui::EndPopup();
					}
					if (ImGui::BeginDragDropSource()) {
						ImGui::SetDragDropPayload("RIZE_ASSET_PATH", assetPath.c_str(), assetPath.size() + 1);
						ImGui::Text(Tr("Move %s"), p.filename().string().c_str());
						ImGui::EndDragDropSource();
					}
					if (isDirectory && ImGui::BeginDragDropTarget()) {
						if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("RIZE_ASSET_PATH")) {
							const std::string from = static_cast<const char*>(payload->Data);
							pendingMoveFrom = from;
							pendingMoveTo = assetPath + "/" + std::filesystem::path(from).filename().string();
						}
						ImGui::EndDragDropTarget();
					}
				};

				// Dropping an asset on a folder (tree node, breadcrumb, tile) moves it there
				auto acceptMoveInto = [&](const std::filesystem::path& folder) {
					if (!ImGui::BeginDragDropTarget()) return;
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("RIZE_ASSET_PATH")) {
						const std::string target = managedAssetPath(folder);
						const std::string from = static_cast<const char*>(payload->Data);
						if (!target.empty()) {
							pendingMoveFrom = from;
							pendingMoveTo = target + "/" + std::filesystem::path(from).filename().string();
						}
					}
					ImGui::EndDragDropTarget();
				};

				// ---- Top bar: Back / Forward / Up, breadcrumbs ............ search, view, zoom, import, refresh
				ImGui::BeginDisabled(assetHistory_.back.empty());
				if (ImGui::Button(ICON_MD_ARROW_BACK "##AssetBack")) assetHistory_.GoBack(currentDirectory_);
				ImGui::EndDisabled();
				ImGui::SetItemTooltip("%s", Tr("Back"));
				ImGui::SameLine(0.0f, 2.0f);
				ImGui::BeginDisabled(assetHistory_.forward.empty());
				if (ImGui::Button(ICON_MD_ARROW_FORWARD "##AssetForward")) assetHistory_.GoForward(currentDirectory_);
				ImGui::EndDisabled();
				ImGui::SetItemTooltip("%s", Tr("Forward"));
				ImGui::SameLine(0.0f, 2.0f);
				if (ImGui::Button(ICON_MD_ARROW_UPWARD "##AssetUp")) {
					const std::filesystem::path parent = currentDirectory_.lexically_normal().parent_path();
					NavigateAssetFolder(parent.empty() || parent == currentDirectory_ ? std::filesystem::path(".") : parent);
				}
				ImGui::SetItemTooltip("%s", Tr("Up one folder (drop an asset here to move it up one folder)"));
				if (ImGui::BeginDragDropTarget()) {
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("RIZE_ASSET_PATH")) {
						const std::filesystem::path from = static_cast<const char*>(payload->Data);
						const std::filesystem::path parentFolder = from.parent_path().parent_path();
						if (!managedAssetPath(assetDb.ToAbsolute(parentFolder.generic_string())).empty()) {
							pendingMoveFrom = from.generic_string();
							pendingMoveTo = (parentFolder / from.filename()).generic_string();
						}
					}
					ImGui::EndDragDropTarget();
				}

				const ImGuiStyle& style = ImGui::GetStyle();
				const float searchW = 170.0f;
				const float iconW = ImGui::GetFrameHeight();
				const float zoomW = assetGridView_ ? 84.0f + style.ItemSpacing.x : 0.0f;
				const float importW = ImGui::CalcTextSize(Tr("Import...")).x + style.FramePadding.x * 2.0f;
				const float rightW = searchW + iconW * 2.0f + zoomW + importW + style.ItemSpacing.x * 4.0f;
				const float rightX = (std::max)(ImGui::GetCursorPosX() + 120.0f, ImGui::GetWindowContentRegionMax().x - rightW);

				// Breadcrumbs: the leading ones give way when the path is long
				ImGui::SameLine();
				{
					const std::vector<ProjectBrowser::Crumb> crumbs = ProjectBrowser::Breadcrumbs(currentDirectory_, currentProjectRoot_);
					const float sep = ImGui::CalcTextSize(ICON_MD_CHEVRON_RIGHT).x + 4.0f;
					float room = rightX - ImGui::GetCursorPosX() - style.ItemSpacing.x;
					size_t first = crumbs.size();
					while (first > 0) {
						const float w = ImGui::CalcTextSize(crumbs[first - 1].label.c_str()).x + style.FramePadding.x * 2.0f + sep;
						if (w > room && first < crumbs.size()) break;
						room -= w;
						--first;
					}
					ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
					for (size_t c = first; c < crumbs.size(); ++c) {
						ImGui::PushID(static_cast<int>(c));
						if (c > first || first > 0) {
							ImGui::TextDisabled("%s", c == first ? "\xE2\x80\xA6" ICON_MD_CHEVRON_RIGHT : ICON_MD_CHEVRON_RIGHT);
							ImGui::SameLine(0.0f, 2.0f);
						}
						const bool last = c + 1 == crumbs.size();
						if (last) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
						if (ImGui::Button(crumbs[c].label.c_str())) NavigateAssetFolder(crumbs[c].path);
						if (last) ImGui::PopStyleColor();
						ImGui::SetItemTooltip("%s", crumbs[c].path.string().c_str());
						acceptMoveInto(crumbs[c].path);
						ImGui::PopID();
						ImGui::SameLine(0.0f, 2.0f);
					}
					ImGui::PopStyleColor();
				}

				ImGui::SameLine(rightX);
				ImGui::SetNextItemWidth(searchW);
				ImGui::InputTextWithHint("##AssetSearch", (std::string(ICON_MD_SEARCH " ") + Tr("Search...")).c_str(), assetSearchBuf_, sizeof(assetSearchBuf_));
				ImGui::SetItemTooltip("%s", Tr("Filter this folder by name"));
				ImGui::SameLine();
				if (ImGui::Button(assetGridView_ ? ICON_MD_VIEW_LIST "##AssetView" : ICON_MD_GRID_VIEW "##AssetView", ImVec2(iconW, 0.0f))) {
					assetGridView_ = !assetGridView_;
					if (!isRunningTests_) Localization::SetEditorSettingBool("assetGridView", assetGridView_);
				}
				ImGui::SetItemTooltip("%s", assetGridView_ ? Tr("Show as a list") : Tr("Show as tiles"));
				if (assetGridView_) {
					ImGui::SameLine();
					ImGui::SetNextItemWidth(84.0f);
					ImGui::SliderFloat("##TileZoom", &assetTileSize_, 48.0f, 112.0f, "%.0f px");
					if (ImGui::IsItemDeactivatedAfterEdit() && !isRunningTests_) Localization::SetEditorSettingString("assetTileSize", std::format("{:.0f}", assetTileSize_));
					ImGui::SetItemTooltip("%s", Tr("Tile size"));
				}
				ImGui::SameLine();
				ImGui::BeginDisabled(currentProjectRoot_.empty());
				if (ImGui::Button(TrId("Import..."))) {
					const std::vector<std::string> files = OpenNativeFilesDialog();
					ImportAssets(std::vector<std::filesystem::path>(files.begin(), files.end()));
				}
				ImGui::EndDisabled();
				ImGui::SetItemTooltip("%s", Tr("Copy files into this folder (or drag files from Explorer onto the editor window)"));
				ImGui::SameLine();
				if (ImGui::Button(ICON_MD_REFRESH "##AssetRefresh", ImVec2(iconW, 0.0f))) {
					RefreshAssetBrowser();
					LogMessage(std::format("[Assets] Rescanned Assets/: {} asset(s) with a GUID.", assetDb.Count()), 0);
				}
				ImGui::SetItemTooltip("%s", Tr("Rescan the project's Assets folder (Ctrl+R)"));

				// ---- Folder tree | folder contents
				const auto skipEntry = [](const std::filesystem::path& p) {
					return AssetDatabase::IsMetaFile(p) || p.filename().native().starts_with(L'.'); // .meta, .gitkeep
				};
				if (ImGui::BeginTable("##ProjectSplit", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV, ImVec2(0.0f, ImGui::GetContentRegionAvail().y))) {
					ImGui::TableSetupColumn("##Folders", ImGuiTableColumnFlags_WidthFixed, 200.0f);
					ImGui::TableSetupColumn("##Files", ImGuiTableColumnFlags_WidthStretch);
					ImGui::TableNextRow();

					ImGui::TableNextColumn();
					ImGui::BeginChild("##FolderTree");
					auto drawFolder = [&](auto&& self, const std::filesystem::path& dir, const std::string& label) -> void {
						ProjectBrowser::ListingCache& listing = folderTreeCache_[dir.generic_string()];
						listing.Update(dir, assetListingGeneration_, skipEntry);
						const bool hasChildren = std::any_of(listing.entries.begin(), listing.entries.end(), [](const ProjectBrowser::Entry& e) { return e.directory; });
						const bool current = ProjectBrowser::SamePath(dir, currentDirectory_);
						ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;
						if (!hasChildren) flags |= ImGuiTreeNodeFlags_Leaf;
						if (current) flags |= ImGuiTreeNodeFlags_Selected;
						if (!assetTreeReveal_.empty() && !current) {
							const std::filesystem::path rel = assetTreeReveal_.lexically_normal().lexically_relative(dir.lexically_normal());
							if (!rel.empty() && rel != "." && *rel.begin() != "..") ImGui::SetNextItemOpen(true);
						}
						ImGui::PushID(dir.generic_string().c_str());
						const bool open = ImGui::TreeNodeEx("##Folder", flags, "%s %s", current ? ICON_MD_FOLDER_OPEN : ICON_MD_FOLDER, label.c_str());
						if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) NavigateAssetFolder(dir);
						acceptMoveInto(dir);
						if (open) {
							std::vector<ProjectBrowser::Entry> subfolders; // copied: a child's Update may rehash the cache map
							for (const ProjectBrowser::Entry& e : listing.entries) {
								if (e.directory) subfolders.push_back(e);
							}
							for (const ProjectBrowser::Entry& e : subfolders) self(self, e.path, e.name);
							ImGui::TreePop();
						}
						ImGui::PopID();
					};
					std::error_code fec;
					if (!currentProjectRoot_.empty() && std::filesystem::is_directory(currentProjectRoot_ / "Assets", fec)) drawFolder(drawFolder, currentProjectRoot_ / "Assets", "Assets");
					if (std::filesystem::is_directory("Resources", fec)) drawFolder(drawFolder, "Resources", "Resources");
					if (const std::filesystem::path scripts = ResolveGameScriptsDir() / "Scripts"; std::filesystem::is_directory(scripts, fec)) drawFolder(drawFolder, scripts, "Scripts");
					if (std::filesystem::is_directory("shaders", fec)) drawFolder(drawFolder, "shaders", "shaders");
					else if (std::filesystem::is_directory("../RizealldayEngine/shaders", fec)) drawFolder(drawFolder, "../RizealldayEngine/shaders", "shaders");
					if (!currentProjectRoot_.empty() && std::filesystem::is_directory(currentProjectRoot_, fec)) drawFolder(drawFolder, currentProjectRoot_, Tr("Project Root"));
					drawFolder(drawFolder, ".", Tr("Workspace"));
					assetTreeReveal_.clear();
					ImGui::EndChild();

					ImGui::TableNextColumn();
					ImGui::BeginChild("ProjectAssetsScrollArea");
					if (assetListing_.Update(currentDirectory_, assetListingGeneration_, skipEntry)) {
						// Files dropped in from Explorer get their .meta when the folder is read
						for (const ProjectBrowser::Entry& e : assetListing_.entries) {
							if (e.directory) continue;
							if (const std::string assetPath = managedAssetPath(e.path); !assetPath.empty()) assetDb.GuidForPath(assetPath);
						}
					}
					std::vector<const ProjectBrowser::Entry*> shown;
					for (const ProjectBrowser::Entry& e : assetListing_.entries) {
						if (ProjectBrowser::ContainsNoCase(e.name, assetSearchBuf_)) shown.push_back(&e);
					}
					if (shown.empty()) {
						ImGui::TextDisabled("%s", assetSearchBuf_[0] != '\0' ? Tr("Nothing in this folder matches the search.") : Tr("This folder is empty. Import files or drag them here from Explorer."));
					}

					auto clickEntry = [&](const ProjectBrowser::Entry& e) {
						const bool twice = ImGui::IsMouseDoubleClicked(0);
						if (e.directory) {
							if (selectedAssetPath_ != e.path) {
								ReleasePreviewResources();
								selectedAssetPath_ = e.path;
							}
							if (twice) NavigateAssetFolder(e.path);
						} else {
							SelectAssetForPreview(e.path);
							if (twice) OpenAssetEntry(e.path);
						}
					};
					auto entryTooltip = [&](const ProjectBrowser::Entry& e) {
						if (e.directory) {
							ImGui::SetItemTooltip(Tr("Double-click to open folder '%s'. Drop assets here to move them."), e.name.c_str());
						} else if (e.name.ends_with(".prefab.json")) {
							ImGui::SetItemTooltip(Tr("Double-click to place in the scene (an effect opens in the Effect Studio). Scripts: InstantiatePrefab(\"%s\")"),
								e.name.substr(0, e.name.size() - 12).c_str());
						} else {
							ImGui::SetItemTooltip("%s", e.name.c_str());
						}
					};

					if (assetGridView_) {
						const float tile = assetTileSize_;
						const float cellW = tile + 24.0f;
						const float lineH = ImGui::GetTextLineHeight();
						const float cellH = tile + lineH * 2.0f + 8.0f;
						const int columns = (std::max)(1, static_cast<int>((ImGui::GetContentRegionAvail().x + style.ItemSpacing.x) / (cellW + style.ItemSpacing.x)));
						ImFont* font = ImGui::GetFont();
						ImDrawList* dl = ImGui::GetWindowDrawList();
						for (size_t k = 0; k < shown.size(); ++k) {
							const ProjectBrowser::Entry& e = *shown[k];
							ImGui::PushID(e.name.c_str());
							if (k % static_cast<size_t>(columns) != 0) ImGui::SameLine();
							if (ImGui::Selectable("##Tile", selectedAssetPath_ == e.path, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(cellW, cellH))) clickEntry(e);
							entryTooltip(e);
							assetItemInteractions(e.path, managedAssetPath(e.path), e.directory);
							if (ImGui::IsItemVisible()) {
								const ImVec2 at = ImGui::GetItemRectMin();
								const char* icon = e.directory ? ICON_MD_FOLDER : AssetIcon(e.name);
								const ImVec4 colour = e.directory ? ImVec4(0.9f, 0.8f, 0.3f, 1.0f) : AssetBadgeColor(e.name);
								const ImVec2 iconDim = font->CalcTextSizeA(tile * 0.8f, FLT_MAX, 0.0f, icon);
								dl->AddText(font, tile * 0.8f, ImVec2(at.x + (cellW - iconDim.x) * 0.5f, at.y + 4.0f + (tile - iconDim.y) * 0.5f), ImGui::GetColorU32(colour), icon);
								if (const GraphDomainInfo* graphDomain = e.directory ? nullptr : GraphDomainForFile(e.name)) {
									dl->AddText(ImVec2(at.x + 3.0f, at.y + 2.0f), ImGui::GetColorU32(colour), graphDomain->projectTag);
								}
								// Name: one centred line, or two wrapped lines cut at the tile's edge
								const float nameY = at.y + tile + 6.0f;
								const float textW = ImGui::CalcTextSize(e.name.c_str()).x;
								const ImVec4 clip(at.x + 2.0f, nameY, at.x + cellW - 2.0f, nameY + lineH * 2.0f);
								const float x = textW <= cellW - 4.0f ? at.x + (cellW - textW) * 0.5f : at.x + 2.0f;
								dl->AddText(font, ImGui::GetFontSize(), ImVec2(x, nameY), ImGui::GetColorU32(ImGuiCol_Text), e.name.c_str(), nullptr, cellW - 4.0f, &clip);
							}
							ImGui::PopID();
						}
					} else {
						for (const ProjectBrowser::Entry* entry : shown) {
							const ProjectBrowser::Entry& e = *entry;
							ImGui::PushID(e.name.c_str());
							std::string badge = e.directory ? ICON_MD_FOLDER : AssetIcon(e.name);
							if (const GraphDomainInfo* graphDomain = e.directory ? nullptr : GraphDomainForFile(e.name)) {
								badge += std::string(" ") + graphDomain->projectTag; // [MAT] / [PFX] / [MSH] stay readable
							}
							ImGui::TextColored(e.directory ? ImVec4(0.9f, 0.8f, 0.3f, 1.0f) : AssetBadgeColor(e.name), "%s", badge.c_str());
							ImGui::SameLine();
							if (ImGui::Selectable(e.name.c_str(), selectedAssetPath_ == e.path, ImGuiSelectableFlags_AllowDoubleClick)) clickEntry(e);
							entryTooltip(e);
							assetItemInteractions(e.path, managedAssetPath(e.path), e.directory);
							ImGui::PopID();
						}
					}
					ImGui::EndChild();
					ImGui::EndTable();
				}

				if (!pendingMoveFrom.empty()) {
					MoveAssetAndUpdateReferences(pendingMoveFrom, pendingMoveTo);
				}

				if (openAssetRenamePopup_) {
					ImGui::OpenPopup(TrId("Rename Asset"));
					openAssetRenamePopup_ = false;
				}
				if (ImGui::BeginPopupModal(TrId("Rename Asset"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
					ImGui::Text(Tr("Rename '%s'"), assetRenameTarget_.filename().string().c_str());
					if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
					const bool submitted = ImGui::InputText("##AssetRename", assetRenameBuf_, sizeof(assetRenameBuf_), ImGuiInputTextFlags_EnterReturnsTrue);
					ImGui::TextDisabled(Tr("References in scenes and prefabs follow the asset (GUID)."));
					if (submitted || ImGui::Button(TrId("Rename"), ImVec2(120.0f, 0.0f))) {
						const std::string newName = assetRenameBuf_;
						if (!newName.empty() && newName.find_first_of("/\\:*?\"<>|") == std::string::npos) {
							MoveAssetAndUpdateReferences(managedAssetPath(assetRenameTarget_),
								managedAssetPath(assetRenameTarget_.parent_path() / newName));
							ImGui::CloseCurrentPopup();
						} else {
							LogMessage("[Assets] Invalid file name.", 1);
						}
					}
					ImGui::SameLine();
					if (ImGui::Button(TrId("Cancel"), ImVec2(120.0f, 0.0f))) ImGui::CloseCurrentPopup();
					ImGui::EndPopup();
				}

				if (openAssetDeletePopup_) {
					ImGui::OpenPopup(TrId("Delete Asset"));
					openAssetDeletePopup_ = false;
				}
				if (ImGui::BeginPopupModal(TrId("Delete Asset"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
					ImGui::Text(Tr("Move '%s' to the recycle bin?"), assetDeleteTarget_.filename().string().c_str());
					ImGui::TextDisabled(Tr("Objects that use it keep the path but show nothing until it is restored."));
					if (ImGui::Button(TrId("Delete"), ImVec2(120.0f, 0.0f))) {
						DeleteAssetToRecycleBin(managedAssetPath(assetDeleteTarget_));
						ImGui::CloseCurrentPopup();
					}
					ImGui::SameLine();
					if (ImGui::Button(TrId("Cancel"), ImVec2(120.0f, 0.0f))) ImGui::CloseCurrentPopup();
					ImGui::EndPopup();
				}

				ImGui::EndTabItem();
			}

			// TAB 2: CONSOLE
			if (ImGui::BeginTabItem(TrId("Console"), nullptr, focusConsoleTab_ ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None)) {
				focusConsoleTab_ = false;
				bottomPanelTab_ = 1;
				if (ImGui::Button(TrId("Clear"))) {
					consoleLogs_.clear();
					infoCount_ = 0; warningCount_ = 0; errorCount_ = 0;
				}
				ImGui::SameLine();
				ImGui::Checkbox(TrId("Collapse"), &collapseLogs_);
				ImGui::SetItemTooltip("%s", Tr("Show repeated messages once, with how many times they came"));
				ImGui::SameLine();
				ImGui::SetNextItemWidth(220.0f);
				ImGui::InputTextWithHint("##ConsoleSearch", (std::string(ICON_MD_SEARCH " ") + Tr("Search...")).c_str(), consoleSearchBuf_, sizeof(consoleSearchBuf_));

				// Type filters: a button per type with its count, lit while that type is shown
				struct TypeToggle { unsigned bit; const char* icon; ImVec4 colour; int count; const char* tip; };
				const TypeToggle toggles[] = {
					{ ProjectBrowser::kConsoleInfo, ICON_MD_INFO, ImVec4(0.4f, 0.8f, 0.4f, 1.0f), infoCount_, Tr("Show info messages") },
					{ ProjectBrowser::kConsoleWarning, ICON_MD_WARNING, ImVec4(0.95f, 0.8f, 0.3f, 1.0f), warningCount_, Tr("Show warnings") },
					{ ProjectBrowser::kConsoleError, ICON_MD_ERROR, ImVec4(1.0f, 0.4f, 0.4f, 1.0f), errorCount_, Tr("Show errors") },
				};
				float togglesW = 0.0f;
				for (const TypeToggle& t : toggles) togglesW += ImGui::CalcTextSize(std::format("{} {}", t.icon, t.count).c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f + ImGui::GetStyle().ItemSpacing.x;
				ImGui::SameLine((std::max)(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - togglesW));
				for (const TypeToggle& t : toggles) {
					const bool on = (consoleTypeMask_ & t.bit) != 0;
					ImGui::PushStyleColor(ImGuiCol_Button, on ? ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive) : ImVec4(0, 0, 0, 0));
					ImGui::PushStyleColor(ImGuiCol_Text, on ? t.colour : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
					if (ImGui::Button(std::format("{} {}##Type{}", t.icon, t.count, t.bit).c_str())) consoleTypeMask_ ^= t.bit;
					ImGui::PopStyleColor(2);
					ImGui::SetItemTooltip("%s", t.tip);
					ImGui::SameLine();
				}
				ImGui::NewLine();

				ImGui::Separator();
				ImGui::BeginChild("ConsoleScrollArea", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);
				const std::vector<ProjectBrowser::ConsoleRow> rows = ProjectBrowser::BuildConsoleRows(consoleLogs_,
					[](const LogEntry& e) { return std::string_view(e.text.empty() ? e.message : e.text); },
					[](const LogEntry& e) { return e.type; }, consoleTypeMask_, consoleSearchBuf_, collapseLogs_);
				if (rows.empty() && !consoleLogs_.empty()) ImGui::TextDisabled("%s", Tr("No message matches the search and the type buttons."));
				ImGuiListClipper clipper;
				clipper.Begin(static_cast<int>(rows.size()));
				while (clipper.Step()) {
					for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r) {
						const LogEntry& log = consoleLogs_[rows[r].index];
						ImGui::PushID(r);
						const ImVec4 col = log.type == 2 ? ImVec4(1.0f, 0.35f, 0.35f, 1.0f) : log.type == 1 ? ImVec4(0.95f, 0.85f, 0.3f, 1.0f) : ImVec4(0.85f, 0.85f, 0.85f, 1.0f);
						ImGui::TextColored(col, "%s", log.type == 2 ? ICON_MD_ERROR : log.type == 1 ? ICON_MD_WARNING : ICON_MD_INFO);
						ImGui::SameLine();
						if (rows[r].count > 1) {
							ImGui::TextDisabled(Tr("(x%d)"), rows[r].count);
							ImGui::SameLine();
						}
						ImGui::PushStyleColor(ImGuiCol_Text, col);
						if (log.sourceLine > 0) {
							// A compiler message: click opens the file at its line
							if (ImGui::Selectable(log.message.c_str(), false, ImGuiSelectableFlags_AllowOverlap)) OpenLogSource(log);
							if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
							ImGui::SetItemTooltip(Tr("Open %s at line %d"), log.sourceFile.c_str(), log.sourceLine);
						} else {
							ImGui::TextUnformatted(log.message.c_str());
						}
						ImGui::PopStyleColor();
						ImGui::PopID();
					}
				}
				if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.0f);
				ImGui::EndChild();

				ImGui::EndTabItem();
			}

			ImGui::EndTabBar();
		}
	}
	ImGui::End();
#endif
}

