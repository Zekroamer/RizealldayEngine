#include "EditorSuiteInternal.h"
#ifdef USE_IMGUI
#include <imgui_internal.h> // HoveredWindow: is a floating window in front of a panel gap
#endif
#include "GraphDomain.h"

void EditorSuite::DrawEditorUI(float deltaTime)
{
	RIZE_PROFILE_CPU("Editor UI");
	shortcutWindowFocused_ = shortcutWindowFocusedNow_; // what this frame's windows report is used by the next Update
	shortcutWindowFocusedNow_ = false;
	if (!dxCommon_ || dxCommon_->IsDeviceLost()) {
		return;
	}
#ifdef USE_IMGUI
	gameViewRect_[2] = 0.0f; // set again below if the Game view is visible this frame
	sceneViewShown_ = false; // set again by the viewport tab that is drawn
	gameViewShown_ = IsStandaloneMode();
	if (IsStandaloneMode()) {
		ImGuiIO& io = ImGui::GetIO();
		ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
		ImGui::SetNextWindowSize(io.DisplaySize);
		ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
			ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBringToFrontOnFocus;

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		if (ImGui::Begin("##StandaloneFullscreenGameView", nullptr, flags)) {
			ImVec2 avail = ImGui::GetContentRegionAvail();
			ImGui::Image(ImTextureRef((ImTextureID)gameViewRT_.GetSrvGPUHandle().ptr), avail);
			RecordGameViewRect(ImGui::GetItemRectMin().x, ImGui::GetItemRectMin().y, ImGui::GetItemRectSize().x, ImGui::GetItemRectSize().y);

			if (isStandalonePreview_) {
				ImDrawList* dl = ImGui::GetWindowDrawList();
				dl->AddRectFilled(ImVec2(10.0f, 10.0f), ImVec2(360.0f, 38.0f), IM_COL32(0, 0, 0, 180), 4.0f);
				dl->AddText(ImVec2(18.0f, 16.0f), IM_COL32(0, 220, 255, 255), "Standalone Game Preview | Press F11 or Esc to exit");
			}

			if (isTetrisActive_) {
				DrawTetrisHUD(ImVec2(0.0f, 0.0f), avail);
			}
		}
		ImGui::End();
		ImGui::PopStyleVar();
		return;
	}

	DrawMainMenuBar();
	DrawTopPlayBar();
	DrawSceneTabsBar();
	{
		const ImGuiIO& io = ImGui::GetIO();
		editorAreas_ = SolveEditorLayout(editorLayout_, io.DisplaySize.x, io.DisplaySize.y, ImGui::GetFrameHeight() + kTopBarHeight + kSceneTabsHeight);
	}
	const EditorAreas& areas = editorAreas_;
	const float screenW = ImGui::GetIO().DisplaySize.x;
	if (areas.leftShown) DrawHierarchyPanel();
	else if (DrawFoldedPanelStrip("##FoldedHierarchy", 0.0f, areas.top, areas.left, areas.middle, ICON_MD_CHEVRON_RIGHT, Tr("Show the Hierarchy"))) {
		StudioLayout l = editorLayout_; l.leftFolded = false; SetEditorLayout(l);
	}
	DrawViewportsPanel();
	if (areas.bottomShown) DrawProjectAndConsolePanel();
	else if (DrawFoldedPanelStrip("##FoldedBottom", 0.0f, areas.top + areas.middle, screenW, areas.bottom, ICON_MD_EXPAND_LESS, Tr("Show Project / Console"))) {
		StudioLayout l = editorLayout_; l.bottomFolded = false; SetEditorLayout(l);
	}
	if (areas.rightShown) DrawInspectorAndDetailsPanel();
	else if (DrawFoldedPanelStrip("##FoldedInspector", screenW - areas.right, areas.top, areas.right, areas.middle, ICON_MD_CHEVRON_LEFT, Tr("Show the Inspector"))) {
		StudioLayout l = editorLayout_; l.rightFolded = false; SetEditorLayout(l);
	}
	DrawEditorLayoutDividers();
	DrawStatusBar();

	if (showScriptGenModal_) DrawCppScriptGeneratorModal();
	if (showNewProjectModal_) DrawNewProjectModal();
	if (showOpenProjectModal_) DrawOpenProjectModal();
	if (showBuildSettingsModal_) DrawBuildSettingsModal();
	if (showSaveSceneAsModal_) DrawSaveSceneAsModal();
	if (showOpenSceneModal_) DrawOpenSceneModal();
	if (showProjectHub_) DrawProjectHub();
	if (showUnsavedCloseModal_) DrawUnsavedChangesModal();
	DrawSceneSwitchModal();
	if (showEngineUpdateModal_) DrawEngineUpdateModal();
	if (showAboutModal_) DrawAboutModal();
	DrawGitBranchModals();


	if (showProfiler_) DrawProfilerWindow();
	if (showAnimatorWindow_) DrawAnimatorWindow();
	if (showTimelineWindow_) DrawTimelineWindow();
	if (showTileSetWindow_) DrawMapchipTileSetWindow();
	if (EffectStudioOpen()) {
		DrawEffectStudioWindow();
	} else { // closed with its X
		if (effectPreviewRoot_ != 0) StopEffectPreview();
		if (materialValueEditing_ || (materialEditor_.dirty && !materialSaveFailed_)) FlushMaterialGraph();
	}
	DrawAutoSaveRestoreModal();
	if (showInputActionsWindow_) DrawInputActionsWindow();
	if (showMergeConflictsWindow_) DrawMergeConflictsWindow();
	else DiscardMergePreviews(); // closed without Apply: the scene shows mine again, the report stays
	if (showUIEditorWindow_) DrawUIEditorWindow();
	DrawCommandPalette(); // last: in front of every window
#endif
}

const char* EditorSuite::HierarchyIcon(const GameObject& obj)
{
	switch (obj.type) {
	case GameObjectType::Camera: return ICON_MD_VIDEOCAM;
	case GameObjectType::DirectionalLight: return ICON_MD_WB_SUNNY;
	case GameObjectType::PointLight: return ICON_MD_LIGHTBULB;
	case GameObjectType::SpotLight: return ICON_MD_HIGHLIGHT;
	case GameObjectType::ParticleSystem: return ICON_MD_AUTO_AWESOME;
	case GameObjectType::MapchipGrid: return ICON_MD_GRID_ON;
	case GameObjectType::Sprite: return ICON_MD_IMAGE;
	case GameObjectType::AudioSource: return ICON_MD_VOLUME_UP;
	case GameObjectType::Canvas: return ICON_MD_DASHBOARD;
	default: break;
	}
	// What an Empty or a mesh object mainly is, by what it carries
	if (obj.components.Has(kEffectTimingComponent) || obj.components.Has(kGpuParticlesComponent)) return ICON_MD_AUTO_AWESOME;
	if (obj.components.Has(kTerrainComponent)) return ICON_MD_TERRAIN;
	if (obj.hasCamera) return ICON_MD_VIDEOCAM;
	if (obj.hasLight) return ICON_MD_LIGHTBULB;
	if (obj.hasMesh) return ICON_MD_VIEW_IN_AR;
	if (obj.hasAudioSource) return ICON_MD_VOLUME_UP;
	return ICON_MD_CROP_FREE; // an empty frame: a group or a pivot
}

void EditorSuite::BeginStudioToolbar(const char* icon, const char* title, const std::string& asset, bool unsaved)
{
#ifdef USE_IMGUI
	const ImGuiStyle& style = ImGui::GetStyle();
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float x0 = ImGui::GetWindowPos().x;
	ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x0, at.y - style.ItemSpacing.y * 0.5f),
		ImVec2(x0 + ImGui::GetWindowWidth(), at.y + ImGui::GetFrameHeight() + style.ItemSpacing.y * 0.5f), ImGui::GetColorU32(ImGuiCol_MenuBarBg));
	ImGui::AlignTextToFramePadding();
	ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), "%s", icon);
	ImGui::SameLine(0.0f, 4.0f);
	ImGui::TextUnformatted(Tr(title));
	if (!asset.empty()) {
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		const std::string name = std::filesystem::path(asset).filename().string();
		ImGui::TextUnformatted(name.empty() ? asset.c_str() : name.c_str());
		ImGui::SetItemTooltip("%s", asset.c_str());
	}
	if (unsaved) {
		ImGui::SameLine(0.0f, 4.0f);
		ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "\xE2\x97\x8F");
		ImGui::SetItemTooltip("%s", Tr("Unsaved changes"));
	}
	ImGui::SameLine(0.0f, 16.0f);
#else
	(void)icon;
	(void)title;
	(void)asset;
	(void)unsaved;
#endif
}

void EditorSuite::EndStudioToolbar()
{
#ifdef USE_IMGUI
	ImGui::SameLine(); // back onto the toolbar's line whether or not the last tool asked for it, then end it
	ImGui::NewLine();
	ImGui::Spacing();
#endif
}

bool EditorSuite::StudioToolButton(const char* icon, const char* id, const char* tooltip, bool enabled)
{
#ifdef USE_IMGUI
	ImGui::BeginDisabled(!enabled);
	const float size = ImGui::GetFrameHeight();
	const bool pressed = ImGui::Button(std::format("{}##{}", icon, id).c_str(), ImVec2(size, size));
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("%s", tooltip);
	ImGui::SameLine();
	return pressed && enabled;
#else
	(void)icon;
	(void)id;
	(void)tooltip;
	(void)enabled;
	return false;
#endif
}

const char* EditorSuite::AssetIcon(const std::string& filename)
{
	std::string lower = filename;
	for (char& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
	const auto ends = [&](const char* suffix) { return lower.ends_with(suffix); };
	if (ends(".png") || ends(".jpg") || ends(".jpeg") || ends(".dds")) return ICON_MD_IMAGE;
	if (ends(".obj") || ends(".fbx") || ends(".gltf") || ends(".glb")) return ICON_MD_VIEW_IN_AR;
	if (GraphDomainForFile(filename)) return ICON_MD_PALETTE;
	if (ends(".prefab.json")) return ICON_MD_WIDGETS;
	if (ends(".scene.json")) return ICON_MD_LANDSCAPE;
	if (ends(".animator.json")) return ICON_MD_DIRECTIONS_RUN;
	if (ends(".timeline.json")) return ICON_MD_TIMELINE;
	if (ends(".csv") || ends(".tileset.json")) return ICON_MD_GRID_ON;
	if (ends(".hlsl") || ends(".hlsli")) return ICON_MD_CODE;
	if (ends(".wav") || ends(".mp3") || ends(".ogg") || ends(".m4a") || ends(".wma")) return ICON_MD_AUDIOTRACK;
	if (ends(".cpp") || ends(".h") || ends(".hpp")) return ICON_MD_DESCRIPTION;
	return ICON_MD_INSERT_DRIVE_FILE;
}

void EditorSuite::ApplyEditorTheme(const std::string& name)
{
	const EditorThemePalette& theme = FindEditorTheme(name.c_str());
	editorTheme_ = theme.name;
#ifdef USE_IMGUI
	// The UI font is loaded in DirectXCommon::Initialize: the font atlas is locked during a frame,
	// and EditorSuite is created mid-frame by SceneManager.
	ImGuiStyle& style = ImGui::GetStyle();
	style.WindowRounding = 0.0f;
	style.ChildRounding = 4.0f;
	style.FrameRounding = 4.0f;
	style.PopupRounding = 4.0f;
	style.ScrollbarRounding = 6.0f;
	style.GrabRounding = 4.0f;
	style.TabRounding = 4.0f;
	style.WindowBorderSize = 1.0f;
	style.ChildBorderSize = 1.0f;
	style.PopupBorderSize = 1.0f;
	style.FrameBorderSize = 1.0f; // fields and buttons get an outline: a field is visible on any background
	style.WindowPadding = ImVec2(8.0f, 8.0f);
	style.FramePadding = ImVec2(8.0f, 4.0f);
	style.ItemSpacing = ImVec2(8.0f, 5.0f);
	style.ItemInnerSpacing = ImVec2(5.0f, 4.0f);
	style.IndentSpacing = 16.0f;
	style.ScrollbarSize = 12.0f;
	style.GrabMinSize = 10.0f;
	style.WindowTitleAlign = ImVec2(0.0f, 0.5f);
	style.SeparatorTextBorderSize = 1.0f;

	const auto c = [](const ThemeColor& t, float alpha = -1.0f) { return ImVec4(t.r, t.g, t.b, alpha < 0.0f ? t.a : alpha); };
	const ImVec4 bgDark     = c(theme.bgDark);
	const ImVec4 bgPanel    = c(theme.bgPanel);
	const ImVec4 bgRaised   = c(theme.bgRaised);
	const ImVec4 bgHover    = c(theme.bgHover);
	const ImVec4 bgActive   = c(theme.bgActive);
	const ImVec4 accent     = c(theme.accent);
	const ImVec4 accentSoft = c(theme.accent, 0.35f);
	const ImVec4 border     = c(theme.border);

	ImVec4* colors = style.Colors;
	colors[ImGuiCol_Text]                 = c(theme.text);
	colors[ImGuiCol_TextDisabled]         = c(theme.textDisabled);
	colors[ImGuiCol_WindowBg]             = bgPanel;
	colors[ImGuiCol_ChildBg]              = bgDark;
	colors[ImGuiCol_PopupBg]              = c(theme.popup);
	colors[ImGuiCol_Border]               = c(theme.bgActive); // panel and field outlines
	colors[ImGuiCol_BorderShadow]         = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
	colors[ImGuiCol_FrameBg]              = border; // fields sit lower than the pane around them (the darkest tone)
	colors[ImGuiCol_FrameBgHovered]       = bgHover;
	colors[ImGuiCol_FrameBgActive]        = bgActive;
	colors[ImGuiCol_TitleBg]              = bgDark;
	colors[ImGuiCol_TitleBgActive]        = bgDark;
	colors[ImGuiCol_TitleBgCollapsed]     = bgDark;
	colors[ImGuiCol_MenuBarBg]            = bgDark;
	colors[ImGuiCol_ScrollbarBg]          = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
	colors[ImGuiCol_ScrollbarGrab]        = bgHover;
	colors[ImGuiCol_ScrollbarGrabHovered] = bgActive;
	colors[ImGuiCol_ScrollbarGrabActive]  = accent;
	colors[ImGuiCol_CheckMark]            = accent;
	colors[ImGuiCol_SliderGrab]           = ImVec4(0.420f, 0.420f, 0.450f, 1.0f);
	colors[ImGuiCol_SliderGrabActive]     = accent;
	colors[ImGuiCol_Button]               = bgRaised;
	colors[ImGuiCol_ButtonHovered]        = bgHover;
	colors[ImGuiCol_ButtonActive]         = accentSoft;
	colors[ImGuiCol_Header]               = bgRaised;
	colors[ImGuiCol_HeaderHovered]        = bgHover;
	colors[ImGuiCol_HeaderActive]         = accentSoft;
	colors[ImGuiCol_Separator]            = border;
	colors[ImGuiCol_SeparatorHovered]     = accentSoft;
	colors[ImGuiCol_SeparatorActive]      = accent;
	colors[ImGuiCol_ResizeGrip]           = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
	colors[ImGuiCol_ResizeGripHovered]    = accentSoft;
	colors[ImGuiCol_ResizeGripActive]     = accent;
	colors[ImGuiCol_Tab]                  = bgDark;
	colors[ImGuiCol_TabHovered]           = bgHover;
	colors[ImGuiCol_TabSelected]          = bgRaised;
	colors[ImGuiCol_TabSelectedOverline]  = accent;
	colors[ImGuiCol_TabDimmed]            = bgDark;
	colors[ImGuiCol_TabDimmedSelected]    = bgPanel;
	colors[ImGuiCol_TableHeaderBg]        = bgRaised;
	colors[ImGuiCol_TableBorderStrong]    = border;
	colors[ImGuiCol_TableBorderLight]     = border;
	colors[ImGuiCol_TextSelectedBg]       = accentSoft;
	colors[ImGuiCol_NavCursor]            = accent;
	colors[ImGuiCol_ModalWindowDimBg]     = ImVec4(0.0f, 0.0f, 0.0f, 0.55f);
#endif
}

void EditorSuite::DrawMainMenuBar()
{
#ifdef USE_IMGUI
	if (ImGui::BeginMainMenuBar()) {
		if (ImGui::BeginMenu(TrId("File"))) {
			if (ImGui::MenuItem(TrId("New Scene"), "Ctrl+N")) { RequestSceneSwitch([this] { NewScene(); return true; }); }
			if (ImGui::MenuItem(TrId("Open Scene..."))) { showOpenSceneModal_ = true; }
			if (ImGui::MenuItem(TrId("Save Scene"), "Ctrl+S")) {
				if (currentScenePath_.empty()) showSaveSceneAsModal_ = true;
				else SaveScene(currentScenePath_);
			}
			if (ImGui::MenuItem(TrId("Save Scene As..."))) { showSaveSceneAsModal_ = true; }
			if (ImGui::MenuItem(TrId("Revert Unsaved Changes"))) { DiscardUnsavedChanges(); }
			ImGui::Separator();
			if (ImGui::MenuItem(TrId("New Project..."))) { showNewProjectModal_ = true; }
			if (ImGui::MenuItem(TrId("Open Project..."))) { LoadRecentProjects(); showOpenProjectModal_ = true; }
			if (ImGui::BeginMenu(TrId("Open Recent"), !recentProjects_.empty())) {
				for (size_t i = 0; i < recentProjects_.size(); ++i) {
					const std::filesystem::path& proj = recentProjects_[i];
					std::error_code ec;
					const bool exists = std::filesystem::exists(proj, ec);
					const bool isCurrent = !currentProjectRoot_.empty() && std::filesystem::equivalent(proj, currentProjectRoot_, ec);
					const std::string label = std::format("{}##recent{}", proj.filename().string(), i);
					if (ImGui::MenuItem(label.c_str(), nullptr, isCurrent, exists && !isCurrent)) RequestSceneSwitch([this, path = proj.string()] { return OpenProject(path); });
					ImGui::SetItemTooltip("%s", proj.string().c_str());
				}
				ImGui::EndMenu();
			}
			ImGui::Separator();
			if (ImGui::MenuItem(TrId("Load Game Template > Playable 3D Tetris"))) { LoadTetrisTemplate(); }
			ImGui::Separator();
			if (ImGui::MenuItem(TrId("Build & Export Game..."))) { showBuildSettingsModal_ = true; }
			ImGui::Separator();
			if (ImGui::MenuItem(TrId("Exit"), "Alt+F4")) { WinApp::GetInstance()->RequestClose(); }
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu(TrId("Edit"))) {
			if (ImGui::MenuItem(TrId("Undo"), "Ctrl+Z")) { Undo(); }
			if (ImGui::MenuItem(TrId("Redo"), "Ctrl+Y")) { Redo(); }
			ImGui::Separator();
			if (ImGui::MenuItem(TrId("Delete Selected"), "Del")) { DeleteSelectedGameObject(); }
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu(TrId("Assets"))) {
			if (ImGui::MenuItem(TrId("Import Assets..."), nullptr, false, !currentProjectRoot_.empty())) {
				const std::vector<std::string> files = OpenNativeFilesDialog();
				ImportAssets(std::vector<std::filesystem::path>(files.begin(), files.end()));
			}
			ImGui::SetItemTooltip("%s", Tr("Copy files into the project (you can also drag files from Explorer onto the editor)"));
			if (ImGui::MenuItem(TrId("Import Folder..."), nullptr, false, !currentProjectRoot_.empty())) {
				if (const std::string folder = OpenNativeFolderDialog(); !folder.empty()) ImportAssets({ std::filesystem::path(folder) });
			}
			ImGui::Separator();
			if (ImGui::MenuItem(TrId("Create C++ Script..."))) {
				scriptGenTargetObjectIndex_ = -1;
				scriptGenErrorMsg_.clear();
				showScriptGenModal_ = true;
			}
			if (ImGui::MenuItem(TrId("Build Scripts (GameScripts.dll)"), "Ctrl+Shift+B")) { TriggerScriptBuild(); }
			ImGui::MenuItem(TrId("Auto Build Scripts on Save"), nullptr, &autoBuildScripts_);
			ImGui::Separator();
			if (ImGui::MenuItem(TrId("Refresh Asset Database"), "Ctrl+R")) { RefreshAssetBrowser(); }
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu(TrId("GameObject"))) {
			DrawHierarchyCreationMenu();
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu(TrId("Window"))) {
			if (ImGui::MenuItem(TrId("Preview Standalone Game Mode"), "F11")) { ToggleStandalonePreview(); }
			if (ImGui::MenuItem(TrId("Lighting / Environment"))) {
				focusEnvironmentTab_ = true; // the Environment tab next to the Inspector
				if (editorLayout_.rightFolded) { StudioLayout l = editorLayout_; l.rightFolded = false; SetEditorLayout(l); }
			}
			if (ImGui::BeginMenu(TrId("Layout"))) {
				for (const EditorLayoutPreset& preset : kEditorLayoutPresets) {
					if (ImGui::MenuItem(TrId(preset.name))) SetEditorLayout(preset.layout);
				}
				ImGui::Separator();
				bool showLeft = !editorLayout_.leftFolded, showRight = !editorLayout_.rightFolded, showBottom = !editorLayout_.bottomFolded;
				if (ImGui::MenuItem(TrId("Hierarchy"), nullptr, &showLeft)) { StudioLayout l = editorLayout_; l.leftFolded = !showLeft; SetEditorLayout(l); }
				if (ImGui::MenuItem(TrId("Inspector"), nullptr, &showRight)) { StudioLayout l = editorLayout_; l.rightFolded = !showRight; SetEditorLayout(l); }
				if (ImGui::MenuItem(TrId("Project / Console"), nullptr, &showBottom)) { StudioLayout l = editorLayout_; l.bottomFolded = !showBottom; SetEditorLayout(l); }
				ImGui::Separator();
				ImGui::TextDisabled("%s", Tr("Drag the gaps between panels to resize them; double-click one to fold."));
				ImGui::EndMenu();
			}
			if (ImGui::MenuItem(TrId("Timeline"), nullptr, showTimelineWindow_)) {
				showTimelineWindow_ = !showTimelineWindow_;
			}
			if (ImGui::MenuItem(TrId("UI Editor"), nullptr, showUIEditorWindow_)) {
				showUIEditorWindow_ = !showUIEditorWindow_;
			}
			if (ImGui::MenuItem(TrId("Tile Set Editor"), nullptr, showTileSetWindow_)) {
				showTileSetWindow_ = !showTileSetWindow_;
			}
			if (ImGui::MenuItem(TrId("Effect Studio"), nullptr, EffectStudioOpen())) {
				const bool open = !EffectStudioOpen();
				showEffectEditor_ = open; // from the menu: with the layer area
				showMaterialGraph_ = false;
			}
			if (ImGui::MenuItem(TrId("Animator"), nullptr, showAnimatorWindow_)) {
				showAnimatorWindow_ = !showAnimatorWindow_;
			}
			if (ImGui::MenuItem(TrId("Merge Conflicts"), nullptr, showMergeConflictsWindow_)) {
				showMergeConflictsWindow_ = !showMergeConflictsWindow_;
			}
			if (ImGui::MenuItem(TrId("Profiler"), "Ctrl+P", showProfiler_)) {
				showProfiler_ = !showProfiler_;
			}
			if (ImGui::BeginMenu(TrId("Application Scene"))) {
				bool canSwitch = (sceneState_ == EditorSceneState::Edit);
				if (ImGui::MenuItem(TrId("Title Scene (Demo)"), nullptr, false, canSwitch)) {
					if (onRequestTitleScene_) {
						onRequestTitleScene_();
					}
				}
				ImGui::EndMenu();
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu(TrId("Options"))) {
			if (ImGui::MenuItem(TrId("Input Actions..."), nullptr, showInputActionsWindow_)) showInputActionsWindow_ = !showInputActionsWindow_;
			if (ImGui::MenuItem(TrId("Auto Save"), nullptr, &autoSaveEnabled_)) Localization::SetEditorSettingBool("autoSave", autoSaveEnabled_);
			ImGui::SetItemTooltip("%s", Tr("Every 2 minutes, a copy of a scene with unsaved changes goes to Library/AutoSave."));
			if (ImGui::BeginMenu(TrId("Theme"))) {
				for (const EditorThemePalette& theme : kEditorThemes) {
					const bool current = editorTheme_ == theme.name;
					if (ImGui::MenuItem(theme.name, nullptr, current) && !current) {
						ApplyEditorTheme(theme.name);
						if (!isRunningTests_) Localization::SetEditorSettingString("theme", editorTheme_);
					}
				}
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu(TrId("Language"))) {
				// Language names come from the files ("_language"), so each one is shown in its own script
				for (const Localization::LanguageInfo& lang : Localization::AvailableLanguages()) {
					const bool current = (lang.code == Localization::CurrentLanguage());
					if (ImGui::MenuItem((lang.displayName + "##lang_" + lang.code).c_str(), nullptr, current) && !current) {
						if (Localization::SetLanguage(lang.code)) {
							if (!isRunningTests_) Localization::SavePreference();
							LogMessage(std::format("[Editor] Language: {} ({} translated strings)", lang.displayName, Localization::TranslationCount()), 0);
						} else {
							LogMessage(std::format("[Editor] Cannot load language file '{}.json'.", lang.code), 2);
						}
					}
				}
				ImGui::Separator();
				ImGui::TextDisabled("%s", Tr("Translations: Resources/Localization/<code>.json"));
				ImGui::TextDisabled("%s", Tr("Missing entries are shown in English."));
				ImGui::EndMenu();
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu(TrId("Help"))) {
			DrawHelpMenu();
			ImGui::EndMenu();
		}
		if (!mergeConflicts_.conflicts.empty()) {
			// Pushing a half-decided merge ships values nobody chose: keep it in sight until every conflict is decided
			ImGui::Separator();
			ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.2f, 1.0f), "%d %s", static_cast<int>(mergeConflicts_.conflicts.size()),
				Tr("merge conflict(s) undecided (Window > Merge Conflicts)")); // a translation is never a format string
			if (ImGui::IsItemClicked()) showMergeConflictsWindow_ = true;
		}
		if (ProjectIsReadOnly()) {
			// Saving would drop what this older editor does not know: say so where it is always seen
			ImGui::Separator();
			ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.4f, 1.0f), "%s", Tr("READ-ONLY: this project needs a newer engine (Help > Install Engine Update...)"));
			ImGui::SetItemTooltip("%s", projectEngineWarning_.c_str());
		}
		DrawGitBranchMenu();
		ImGui::EndMainMenuBar();
	}
#endif
}

void EditorSuite::DrawTopPlayBar()
{
#ifdef USE_IMGUI
	ImGuiIO& io = ImGui::GetIO();
	const float screenW = io.DisplaySize.x;
	const float barH = kTopBarHeight;
	const float menuH = ImGui::GetFrameHeight();
	const ImVec2 buttonPadding = ImGui::GetStyle().FramePadding;
	const float spacing = ImGui::GetStyle().ItemSpacing.x;

	ImGui::SetNextWindowPos(ImVec2(0.0f, menuH));
	ImGui::SetNextWindowSize(ImVec2(screenW, barH));
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
		ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings;

	auto buttonWidth = [&](const char* label) {
		return ImGui::CalcTextSize(label, nullptr, true).x + buttonPadding.x * 2.0f;
	};

	const bool isPlayBar = (sceneState_ == EditorSceneState::Play);
	const bool isPauseBar = (sceneState_ == EditorSceneState::Pause);
	if (isPlayBar) ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.10f, 0.24f, 0.14f, 1.0f));
	else if (isPauseBar) ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.26f, 0.19f, 0.09f, 1.0f));

	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 6.0f));
	if (ImGui::Begin("##TopPlayBar", nullptr, flags)) {
		const float rowH = ImGui::GetFrameHeight();
		ImGui::SetCursorPosY((barH - rowH) * 0.5f);

		// Left: script build status as a small colored dot + label
		const bool building = isBuildingScripts_.load();
		const bool buildFailed = !building && lastScriptBuildStatus_.load() == 2;
		const ImVec4 statusColor = building ? ImVec4(1.0f, 0.78f, 0.25f, 1.0f)
			: buildFailed ? ImVec4(0.95f, 0.35f, 0.35f, 1.0f)
			: ImVec4(0.35f, 0.85f, 0.45f, 1.0f);
		const char* statusText = Tr(building ? "Building scripts..." : buildFailed ? "Script build failed" : "Scripts ready");
		{
			ImDrawList* dl = ImGui::GetWindowDrawList();
			const ImVec2 p = ImGui::GetCursorScreenPos();
			dl->AddCircleFilled(ImVec2(p.x + 5.0f, p.y + rowH * 0.5f), 4.0f, ImGui::GetColorU32(statusColor));
			ImGui::Dummy(ImVec2(14.0f, rowH));
			ImGui::SameLine(0.0f, 2.0f);
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled("%s", statusText);
			if (buildFailed) ImGui::SetItemTooltip("%s", Tr("See the Console tab for MSBuild errors"));
		}

		// Center: Play / Pause / Step / Stop
		const bool isPlay = (sceneState_ == EditorSceneState::Play);
		const bool isPause = (sceneState_ == EditorSceneState::Pause);
		const bool inPlaySession = (isPlay || isPause);
		// Wide enough for the longest label in the current language (stable while toggling Play / Pause)
		const auto withIcon = [](const char* icon, const char* label) { return std::string(icon) + ' ' + label; };
		const std::string playLabel = withIcon(ICON_MD_PLAY_ARROW, TrId("Play"));
		const std::string playingLabel = withIcon(ICON_MD_PLAY_ARROW, TrId("Playing"));
		const std::string pauseLabel = withIcon(ICON_MD_PAUSE, TrId("Pause"));
		const std::string resumeLabel = withIcon(ICON_MD_PLAY_ARROW, TrId("Resume"));
		const std::string stepLabel = withIcon(ICON_MD_SKIP_NEXT, TrId("Step"));
		const std::string stopLabel = withIcon(ICON_MD_STOP, TrId("Stop"));
		const float playW = (std::max)({ 76.0f, buttonWidth(playLabel.c_str()), buttonWidth(playingLabel.c_str()) });
		const float smallW = (std::max)({ 64.0f, buttonWidth(pauseLabel.c_str()), buttonWidth(resumeLabel.c_str()),
			buttonWidth(stepLabel.c_str()), buttonWidth(stopLabel.c_str()) });
		const float startupW = ImGui::GetFrameHeight() * 1.6f;
		const float groupW = playW + startupW + smallW * 3.0f + spacing * 4.0f;
		ImGui::SameLine((std::max)((screenW - groupW) * 0.5f, ImGui::GetCursorPosX() + 16.0f));

		if (inPlaySession) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.50f, 0.25f, 1.0f));
		if (inPlaySession) ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.58f, 0.30f, 1.0f));
		if (ImGui::Button((inPlaySession ? playingLabel : playLabel).c_str(), ImVec2(playW, 0.0f))) {
			if (!inPlaySession) {
				StartPlayMode();
			} else {
				StopPlayMode();
			}
		}
		if (inPlaySession) ImGui::PopStyleColor(2);
		ImGui::SetItemTooltip("%s", Tr(inPlaySession ? "Stop play mode" : "Enter play mode"));

		ImGui::SameLine();
		ImGui::BeginDisabled(inPlaySession || ProjectStartupScene().empty());
		if (ImGui::Button(ICON_MD_PLAY_ARROW ICON_MD_STAR "##PlayStartup", ImVec2(startupW, 0.0f))) PlayFromStartupScene();
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("%s", Tr("Play from the startup scene. Stop comes back to the scene you are editing."));

		ImGui::SameLine();
		ImGui::BeginDisabled(!inPlaySession);
		if (isPause) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.60f, 0.42f, 0.12f, 1.0f));
		if (ImGui::Button((isPause ? resumeLabel : pauseLabel).c_str(), ImVec2(smallW, 0.0f))) {
			sceneState_ = isPlay ? EditorSceneState::Pause : EditorSceneState::Play;
		}
		if (isPause) ImGui::PopStyleColor();
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("%s", Tr("Pause / resume the running game"));

		ImGui::SameLine();
		if (ImGui::Button(stepLabel.c_str(), ImVec2(smallW, 0.0f))) {
			if (sceneState_ == EditorSceneState::Edit) {
				StartPlayMode();
			}
			sceneState_ = EditorSceneState::Pause;
			stepSingleFrame_ = true;
		}
		ImGui::SetItemTooltip("%s", Tr("Advance a single frame (enters play mode paused)"));

		ImGui::SameLine();
		ImGui::BeginDisabled(!inPlaySession);
		if (ImGui::Button(stopLabel.c_str(), ImVec2(smallW, 0.0f))) {
			StopPlayMode();
		}
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("%s", Tr("Stop play mode and restore the scene"));

		// Right: Build Scripts + Tools menu
		const char* buildLabel = TrId(building ? "Building..." : "Build Scripts");
		const char* toolsLabel = TrId("Tools");
		const float rightW = buttonWidth(buildLabel) + buttonWidth(toolsLabel) + spacing;
		ImGui::SameLine((std::max)(screenW - rightW - 10.0f, ImGui::GetCursorPosX() + 16.0f));

		ImGui::BeginDisabled(building);
		if (ImGui::Button(buildLabel)) {
			TriggerScriptBuild();
		}
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("%s", Tr("Compile GameScripts.dll in the background (Ctrl+Shift+B)"));

		ImGui::SameLine();
		if (ImGui::Button(toolsLabel)) {
			ImGui::OpenPopup("##TopBarTools");
		}
		if (ImGui::BeginPopup("##TopBarTools")) {
			ImGui::MenuItem(TrId("Auto Build Scripts"), nullptr, &autoBuildScripts_);
			ImGui::SetItemTooltip("%s", Tr("Rebuild and hot-reload GameScripts.dll ~1s after saving a .cpp/.h in GameScripts/Scripts"));
			ImGui::MenuItem(TrId("Simulate Physics in Edit Mode"), nullptr, &simulatePhysicsInEditMode_);
			ImGui::Separator();
			if (ImGui::MenuItem(TrId("New C++ Script..."))) {
				scriptGenTargetObjectIndex_ = selectedObjectIndex_;
				scriptGenErrorMsg_.clear();
				showScriptGenModal_ = true;
			}
			if (ImGui::MenuItem(TrId("Build / Export..."))) {
				showBuildSettingsModal_ = true;
			}
			ImGui::EndPopup();
		}
	}
	ImGui::End();
	ImGui::PopStyleVar();
	if (isPlayBar || isPauseBar) ImGui::PopStyleColor();
#endif
}

void EditorSuite::DrawHierarchyPanel()
{
#ifdef USE_IMGUI
	ImGuiIO& io = ImGui::GetIO();
	const EditorAreas& areas = editorAreas_;
	ImGui::SetNextWindowPos(ImVec2(0.0f, areas.top));
	ImGui::SetNextWindowSize(ImVec2(areas.left, areas.middle));
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove; // sized by the layout dividers

	if (ImGui::Begin(TrId("Hierarchy"), nullptr, flags)) {
		// Sub-bar: creation button and search filter
		if (ImGui::Button(TrId("+ Create"))) {
			ImGui::OpenPopup("HierarchyCreationPopup");
		}
		ImGui::SetItemTooltip("%s", Tr("Create a new GameObject (or right-click empty space)"));

		ImGui::SameLine();
		const float filterW = ImGui::GetFrameHeight();
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - filterW - ImGui::GetStyle().ItemSpacing.x);
		ImGui::InputTextWithHint("##SearchHierarchy", Tr("Search..."), hierarchySearchBuf_, sizeof(hierarchySearchBuf_));

		// Type filter: a filtered list is flat, like a search
		static const char* const kFilterNames[] = { "All", "Mesh", "Prefab", "Light", "Camera", "VFX", "UI" };
		static_assert(std::size(kFilterNames) == static_cast<size_t>(HierarchyFilter::Count));
		ImGui::SameLine();
		const bool filtering = hierarchyFilter_ != HierarchyFilter::All;
		if (filtering) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
		if (ImGui::Button(ICON_MD_FILTER_LIST "##HierarchyFilter", ImVec2(filterW, 0.0f))) ImGui::OpenPopup("##HierarchyFilterMenu");
		if (filtering) ImGui::PopStyleColor();
		ImGui::SetItemTooltip(Tr("Show only: %s"), Tr(kFilterNames[static_cast<int>(hierarchyFilter_)]));
		if (ImGui::BeginPopup("##HierarchyFilterMenu")) {
			for (int f = 0; f < static_cast<int>(HierarchyFilter::Count); ++f) {
				if (ImGui::MenuItem(TrId(kFilterNames[f]), nullptr, static_cast<int>(hierarchyFilter_) == f)) hierarchyFilter_ = static_cast<HierarchyFilter>(f);
			}
			ImGui::EndPopup();
		}

		ImGui::Separator();

		if (ImGui::BeginPopup("HierarchyCreationPopup")) {
			DrawHierarchyCreationMenu();
			ImGui::EndPopup();
		}
		if (ImGui::BeginPopupContextWindow("HierarchyContextWindow", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
			DrawHierarchyCreationMenu();
			ImGui::EndPopup();
		}

		// Hierarchy Scene Name with dynamic name and dirty flag '*'
		std::string sceneLabel = currentSceneName_ + (isSceneDirty_ ? "*" : "");

		if (isEditingSceneName_) {
			ImGui::SetNextItemWidth(-1.0f);
			if (focusSceneNameEdit_) { ImGui::SetKeyboardFocusHere(); focusSceneNameEdit_ = false; } // typing right away must not trigger tool shortcuts
			const bool entered = ImGui::InputText("##EditSceneName", sceneNameEditBuf_, sizeof(sceneNameEditBuf_), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
			// Renames the scene file too, so Ctrl+S keeps the new name (a refused name keeps the old one and logs why)
			if (entered || ImGui::IsItemDeactivatedAfterEdit()) RenameCurrentScene(sceneNameEditBuf_);
			if (entered || ImGui::IsItemDeactivated()) isEditingSceneName_ = false;
		} else {
			// OpenOnArrow: the double-click that starts a rename must not also collapse the scene
			if (hierarchyScrollToId_ != 0) ImGui::SetNextItemOpen(true);
			bool nodeOpen = ImGui::TreeNodeEx("##SceneTreeHeader", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_Framed | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow, "%s", sceneLabel.c_str());

			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
				isEditingSceneName_ = true;
				focusSceneNameEdit_ = true;
				strncpy_s(sceneNameEditBuf_, currentSceneName_.c_str(), sizeof(sceneNameEditBuf_) - 1);
			}

			if (ImGui::BeginPopupContextItem("SceneHeaderContext")) {
				if (ImGui::MenuItem(TrId("Rename Scene"))) {
					isEditingSceneName_ = true;
					focusSceneNameEdit_ = true;
					strncpy_s(sceneNameEditBuf_, currentSceneName_.c_str(), sizeof(sceneNameEditBuf_) - 1);
				}
				if (ImGui::MenuItem(TrId("Save Scene"), "Ctrl+S")) {
					if (currentScenePath_.empty()) showSaveSceneAsModal_ = true;
					else SaveScene(currentScenePath_);
				}
				ImGui::EndPopup();
			}

			if (nodeOpen) {
				const bool searching = (hierarchySearchBuf_[0] != '\0') || hierarchyFilter_ != HierarchyFilter::All;

				// Reparenting is deferred until after the rows are drawn so the tree is not modified while iterating it
				bool hasPendingReparent = false;
				uint32_t pendingSiblingMoveId = 0;
				int pendingSiblingMove = 0;
				uint32_t pendingReparentChildId = 0;
				int pendingReparentParentId = -1;

				auto acceptReparentDrop = [&](int targetParentId) {
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("RIZE_GAMEOBJECT")) {
						if (payload->DataSize == static_cast<int>(sizeof(uint32_t))) {
							hasPendingReparent = true;
							pendingReparentChildId = *static_cast<const uint32_t*>(payload->Data);
							pendingReparentParentId = targetParentId;
						}
					}
				};

				// Children lists (in gameObjects_ order) for the tree view; roots are objects without a valid parent
				std::unordered_map<uint32_t, std::vector<size_t>> childIndices;
				std::vector<size_t> rootIndices;
				if (!searching) {
					std::unordered_set<uint32_t> knownIds;
					knownIds.reserve(gameObjects_.size());
					for (const auto& o : gameObjects_) knownIds.insert(o.id);
					for (size_t i = 0; i < gameObjects_.size(); ++i) {
						const GameObject& o = gameObjects_[i];
						if (o.parentId != -1 && knownIds.count(static_cast<uint32_t>(o.parentId)) > 0 && static_cast<uint32_t>(o.parentId) != o.id) {
							childIndices[static_cast<uint32_t>(o.parentId)].push_back(i);
						} else {
							rootIndices.push_back(i);
						}
					}
				}
				std::vector<bool> visited(gameObjects_.size(), false);
				const std::unordered_map<uint32_t, int> mergeCounts = MergeConflictCountsByObject();

				auto drawRow = [&](auto&& self, size_t i) -> void {
					auto& obj = gameObjects_[i];
					visited[i] = true;

					const std::vector<size_t>* kids = nullptr;
					if (!searching) {
						auto it = childIndices.find(obj.id);
						if (it != childIndices.end() && !it->second.empty()) kids = &it->second;
					}

					ImGui::PushID(static_cast<int>(obj.id));

					const char* typeName = Tr("Empty");
					if (obj.type == GameObjectType::Cube) typeName = Tr("Cube");
					else if (obj.type == GameObjectType::Sphere) typeName = Tr("Sphere");
					else if (obj.type == GameObjectType::Plane) typeName = Tr("Plane");
					else if (obj.type == GameObjectType::Quad) typeName = Tr("Quad");
					else if (obj.type == GameObjectType::Camera) typeName = Tr("Camera");
					else if (obj.type == GameObjectType::DirectionalLight) typeName = Tr("Light");
					else if (obj.type == GameObjectType::PointLight) typeName = Tr("Point Light");
					else if (obj.type == GameObjectType::SpotLight) typeName = Tr("Spot Light");
					else if (obj.type == GameObjectType::ParticleSystem) typeName = Tr("Particles");
					else if (obj.type == GameObjectType::MapchipGrid) typeName = Tr("Mapchip");
					else if (obj.type == GameObjectType::Sprite) typeName = Tr("Sprite");
					else if (obj.type == GameObjectType::AudioSource || obj.hasAudioSource) typeName = Tr("Audio");

					// Row layout: [ name ............ type  (x) ] -- active toggle on the right, type tag dimmed
					const float rowStartX = ImGui::GetCursorPosX();
					const float rowW = ImGui::GetContentRegionAvail().x;
					const float toggleSize = ImGui::GetFontSize();
					const float typeW = ImGui::CalcTextSize(typeName).x;

					ImGuiTreeNodeFlags nodeFlags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick |
						ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
					if (!kids) nodeFlags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
					if (IsSelected(obj.id)) nodeFlags |= ImGuiTreeNodeFlags_Selected;

					const bool isPrefabLinked = !obj.prefabSource.empty();
					const auto mergeCount = mergeCounts.find(obj.id);
					const int conflictCount = mergeCount == mergeCounts.end() ? 0 : mergeCount->second;
					const bool coloured = conflictCount > 0 || !obj.isActive || isPrefabLinked;
					if (conflictCount > 0) {
						ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.85f, 0.2f, 1.0f));
					} else if (!obj.isActive) {
						ImGui::PushStyleColor(ImGuiCol_Text, isPrefabLinked ? ImVec4(0.35f, 0.52f, 0.68f, 1.0f) : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
					} else if (isPrefabLinked) {
						ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.52f, 0.80f, 1.0f, 1.0f));
					}
					if (kids && hierarchyScrollToId_ != 0 && IsDescendantOf(hierarchyScrollToId_, obj.id)) ImGui::SetNextItemOpen(true);
					ImGui::SetNextItemAllowOverlap();
					const char* rowIcon = HierarchyIcon(obj);
					const bool nodeIsOpen = conflictCount > 0 ? ImGui::TreeNodeEx("##Row", nodeFlags, "%s %s  (!)", rowIcon, obj.name.c_str())
						: ImGui::TreeNodeEx("##Row", nodeFlags, "%s %s", rowIcon, obj.name.c_str());
					if (coloured) ImGui::PopStyleColor();
					const bool rowHovered = ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(), ImVec2(ImGui::GetItemRectMin().x + rowW, ImGui::GetItemRectMax().y)) &&
						ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
					if (conflictCount > 0 && ImGui::IsItemHovered()) ImGui::SetTooltip("%s: %d %s", Tr("Merge conflict"), conflictCount, Tr("field(s)"));
					if (obj.id == hierarchyScrollToId_) {
						ImGui::SetScrollHereY(0.5f);
						hierarchyScrollToId_ = 0;
					}

					if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
						if (ImGui::GetIO().KeyShift) {
							SelectObjectRange(static_cast<int>(i));
						} else {
							SelectObject(static_cast<int>(i), ImGui::GetIO().KeyCtrl);
						}
					}

					// Drag & drop reparenting: drag a row onto another row to make it a child
					if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
						const uint32_t dragId = obj.id;
						ImGui::SetDragDropPayload("RIZE_GAMEOBJECT", &dragId, sizeof(dragId));
						ImGui::TextUnformatted(obj.name.c_str());
						ImGui::EndDragDropSource();
					}
					if (ImGui::BeginDragDropTarget()) {
						acceptReparentDrop(static_cast<int>(obj.id));
						// A mesh graph from the Project panel becomes this object's Mesh Material (other files are not taken)
						if (const ImGuiPayload* peek = ImGui::AcceptDragDropPayload("RIZE_ASSET_PATH", ImGuiDragDropFlags_AcceptPeekOnly)) {
							const std::string path = static_cast<const char*>(peek->Data);
							const GraphDomainInfo* graphDomain = GraphDomainForFile(path);
							if (obj.hasMesh && graphDomain && graphDomain->kind == GraphKind::Mesh && ImGui::AcceptDragDropPayload("RIZE_ASSET_PATH")) {
								AssignMeshGraph(obj.id, path);
							}
						}
						ImGui::EndDragDropTarget();
					}

					if (ImGui::BeginPopupContextItem()) {
						if (!IsSelected(obj.id)) SelectObject(static_cast<int>(i), false);
						if (ImGui::MenuItem(TrId("Focus in Scene"), "F")) {
							FocusSelectedObject();
						}
						if (ImGui::MenuItem(TrId("Delete GameObject"), "Del")) {
							QueueDeleteGameObject(static_cast<int>(i));
						}
						if (ImGui::MenuItem(TrId("Duplicate"), "Ctrl+D")) {
							pendingDuplicateIndex_ = static_cast<int>(i);
						}
						if (ImGui::MenuItem(TrId("Unparent"), nullptr, false, obj.parentId != -1)) {
							hasPendingReparent = true;
							pendingReparentChildId = obj.id;
							pendingReparentParentId = -1;
						}
						if (ImGui::MenuItem(TrId("Move Up"))) {
							pendingSiblingMoveId = obj.id;
							pendingSiblingMove = -1;
						}
						if (ImGui::MenuItem(TrId("Move Down"))) {
							pendingSiblingMoveId = obj.id;
							pendingSiblingMove = 1;
						}
						ImGui::Separator();
						if (isPrefabLinked && ImGui::MenuItem(TrId("Open Prefab"))) {
							const std::string prefabToOpen = obj.prefabSource;
							ImGui::EndPopup();
							if (kids && nodeIsOpen) ImGui::TreePop();
							ImGui::PopID();
							OpenPrefabMode(prefabToOpen);
							return;
						}
						if (ImGui::MenuItem(TrId("Save as Prefab"))) {
							SavePrefab(obj.id, obj.name);
						}
						ImGui::SetItemTooltip("%s", Tr("Saves this object and its children to Assets/Prefabs/<name>.prefab.json"));
						ImGui::EndPopup();
					}

					const float toggleX = rowStartX + rowW - toggleSize - 2.0f;
					const float typeX = toggleX - typeW - ImGui::GetStyle().ItemSpacing.x;
					if (typeX > rowStartX + ImGui::CalcTextSize(obj.name.c_str()).x + 24.0f) {
						ImGui::SameLine(typeX);
						ImGui::TextDisabled("%s", typeName);
					}
					// Eye: shown while the row is hovered, and always on hidden objects so their state stays visible
					if (rowHovered || !obj.isActive) {
						ImGui::SameLine(toggleX);
						ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
						ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
						ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(obj.isActive ? ImGuiCol_Text : ImGuiCol_TextDisabled));
						if (ImGui::SmallButton(obj.isActive ? ICON_MD_VISIBILITY "##Active" : ICON_MD_VISIBILITY_OFF "##Active")) {
							obj.isActive = !obj.isActive;
							isSceneDirty_ = true;
							PushUndoSnapshot();
						}
						ImGui::PopStyleColor(2);
						ImGui::PopStyleVar();
						ImGui::SetItemTooltip("%s", obj.isActive ? Tr("Active (click to disable)") : Tr("Inactive (click to enable)"));
					}

					if (kids && nodeIsOpen) {
						for (size_t child : *kids) {
							if (!visited[child]) self(self, child);
						}
						ImGui::TreePop();
					} else if (kids) {
						// Collapsed: the hidden descendants are handled, or the cycle fallback below would list them as roots
						std::vector<size_t> hidden(kids->begin(), kids->end());
						while (!hidden.empty()) {
							const size_t h = hidden.back();
							hidden.pop_back();
							if (visited[h]) continue;
							visited[h] = true;
							if (auto it = childIndices.find(gameObjects_[h].id); it != childIndices.end()) hidden.insert(hidden.end(), it->second.begin(), it->second.end());
						}
					}

					ImGui::PopID();
				};

				if (searching) {
					for (size_t i = 0; i < gameObjects_.size(); ++i) {
						if (gameObjects_[i].name.find(hierarchySearchBuf_) == std::string::npos) continue;
						if (!HierarchyFilterMatches(gameObjects_[i], hierarchyFilter_)) continue;
						drawRow(drawRow, i);
					}
				} else {
					for (size_t r : rootIndices) {
						if (!visited[r]) drawRow(drawRow, r);
					}
					// Objects stuck in a parent cycle have no root; show them at the top level so they stay reachable
					for (size_t i = 0; i < gameObjects_.size(); ++i) {
						if (!visited[i]) drawRow(drawRow, i);
					}
				}

				// Empty area below the rows: drop here to unparent; right-click opens the creation menu
				{
					const float dropH = (std::max)(24.0f, ImGui::GetContentRegionAvail().y);
					ImGui::InvisibleButton("##HierarchyDropArea", ImVec2(-1.0f, dropH));
					if (ImGui::BeginDragDropTarget()) {
						acceptReparentDrop(-1);
						ImGui::EndDragDropTarget();
					}
					if (ImGui::BeginPopupContextItem("HierarchyEmptyAreaContext")) {
						DrawHierarchyCreationMenu();
						ImGui::EndPopup();
					}
				}

				if (hasPendingReparent) {
					ReparentGameObject(pendingReparentChildId, pendingReparentParentId, true);
				}
				if (pendingSiblingMove != 0) MoveGameObjectAmongSiblings(pendingSiblingMoveId, pendingSiblingMove);
				ImGui::TreePop();
			}
		}
	}
	ImGui::End();
#endif
}

void EditorSuite::DrawHierarchyCreationMenu()
{
#ifdef USE_IMGUI
	if (ImGui::MenuItem(TrId("Create Empty"), "Ctrl+Shift+N")) {
		CreateGameObject("GameObject", GameObjectType::Empty);
	}
	if (ImGui::MenuItem(TrId("Create Empty Child"), "Alt+Shift+N")) {
		int parentIdx = selectedObjectIndex_;
		int parentId = (parentIdx >= 0 && parentIdx < static_cast<int>(gameObjects_.size())) ? static_cast<int>(gameObjects_[parentIdx].id) : -1;
		auto& child = CreateGameObject("ChildGameObject", GameObjectType::Empty);
		child.parentIndex = parentIdx;
		child.parentId = parentId;
		if (parentIdx >= 0 && parentIdx < static_cast<int>(gameObjects_.size()) - 1) {
			gameObjects_[parentIdx].childrenIds.push_back(child.id);
		}
		RebuildHierarchyLinks();
		UpdateWorldMatrices();
	}
	if (ImGui::MenuItem(TrId("Create Empty Parent"), "Ctrl+Shift+G")) {
		int childIdx = selectedObjectIndex_;
		auto& parent = CreateGameObject("ParentGameObject", GameObjectType::Empty);
		if (childIdx >= 0 && childIdx < static_cast<int>(gameObjects_.size()) - 1) {
			// The new parent sits at the child's world position with identity rotation/scale,
			// so the child's local translation becomes zero and its world transform is unchanged
			Vector3 childWorldPos{};
			Quaternion childWorldRot = Quaternion::Identity();
			Vector3 childWorldScale{};
			UpdateWorldMatrices();
			GetWorldTRS(gameObjects_[childIdx], childWorldPos, childWorldRot, childWorldScale);
			parent.translation = childWorldPos;
			gameObjects_[childIdx].translation = { 0.0f, 0.0f, 0.0f };
			if (gameObjects_[childIdx].parentId != -1) {
				// The child leaves its old parent: bake its world rotation/scale into the local values
				gameObjects_[childIdx].rotationQuat = childWorldRot;
				gameObjects_[childIdx].rotation = childWorldRot.ToEuler();
				gameObjects_[childIdx].scale = childWorldScale;
			}
			gameObjects_[childIdx].parentId = static_cast<int>(parent.id);
			gameObjects_[childIdx].parentIndex = static_cast<int>(gameObjects_.size()) - 1;
			parent.childrenIds.push_back(gameObjects_[childIdx].id);
			RebuildHierarchyLinks();
			UpdateWorldMatrices();
		}
	}
	ImGui::Separator();

	if (ImGui::BeginMenu(TrId("2D Object"))) {
		if (ImGui::MenuItem(TrId("Sprite"))) {
			CreateGameObject("Sprite", GameObjectType::Sprite);
		}
		if (ImGui::MenuItem(TrId("Textured Rectangle"))) {
			CreateQuad("Textured Rectangle", { 0.0f, 0.5f, 0.0f });
		}
		if (ImGui::MenuItem(TrId("Mapchip Grid"))) {
			auto& map = CreateGameObject("Level Mapchip Grid", GameObjectType::MapchipGrid);
			map.hasMapchip = true;
		}
		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu(TrId("3D Object"))) {
		if (ImGui::MenuItem(TrId("Cube (with Box Collider)"))) {
			CreateCube("Cube", { 0.0f, 0.5f, 0.0f });
		}
		if (ImGui::MenuItem(TrId("Sphere (with Sphere Collider)"))) {
			CreateSphere("Sphere", { 0.0f, 0.5f, 0.0f });
		}
		if (ImGui::MenuItem(TrId("Plane (Ground)"))) {
			CreatePlane("Plane", { 0.0f, 0.0f, 0.0f });
		}
		if (ImGui::MenuItem(TrId("Textured Quad"))) {
			CreateQuad("Textured Quad", { 0.0f, 0.5f, 0.0f });
		}
		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu(TrId("Visual Effects"))) {
		if (ImGui::MenuItem(TrId("Particle System"))) {
			auto& ps = CreateGameObject("Particle System", GameObjectType::ParticleSystem);
			AddComponentByName(ps, kGpuParticlesComponent);
			isSceneDirty_ = true;
			PushUndoSnapshot();
		}
		if (ImGui::BeginMenu(TrId("Effect"))) {
			for (const char* name : kEffectTemplates) {
				if (ImGui::MenuItem(Tr(name)) && CreateEffectFromTemplate(name, NewEffectPosition()) != 0) showEffectEditor_ = true;
			}
			ImGui::EndMenu();
		}
		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu(TrId("Light"))) {
		if (ImGui::MenuItem(TrId("Directional Light"))) {
			auto& light = CreateGameObject("Directional Light", GameObjectType::DirectionalLight);
			light.hasLight = true;
			light.lightType = GameObject::LightType::Directional;
			light.lightDirection = { 0.5f, -1.0f, 0.5f };
			Vector3 d = light.lightDirection;
			float dLen = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
			if (dLen > 0.0001f) { d.x /= dLen; d.y /= dLen; d.z /= dLen; }
			light.rotation = { std::asin(std::clamp(-d.y, -1.0f, 1.0f)), std::atan2(d.x, d.z), 0.0f };
			light.rotationQuat = Quaternion::FromEuler(light.rotation);
		}
		if (ImGui::MenuItem(TrId("Point Light"))) {
			auto& light = CreateGameObject("Point Light", GameObjectType::PointLight);
			light.hasLight = true;
			light.lightType = GameObject::LightType::Point;
			light.lightRange = 10.0f;
			light.lightDecay = 2.0f;
		}
		if (ImGui::MenuItem(TrId("Spot Light"))) {
			auto& light = CreateGameObject("Spot Light", GameObjectType::SpotLight);
			light.hasLight = true;
			light.lightType = GameObject::LightType::Spot;
			light.lightRange = 7.0f;
			light.lightDecay = 2.0f;
			light.lightSpotAngle = 30.0f;
			light.lightSpotFalloffStart = 20.0f;
			light.rotation = { 0.5f, 0.0f, 0.0f };
			light.rotationQuat = Quaternion::FromEuler(light.rotation); // world matrix / cone direction use the quaternion
		}
		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu(TrId("Audio"))) {
		if (ImGui::MenuItem(TrId("Audio Source"))) {
			auto& audio = CreateGameObject("Audio Source", GameObjectType::AudioSource);
			audio.hasAudioSource = true;
		}
		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu(TrId("UI"))) {
		if (ImGui::MenuItem(TrId("Canvas"))) CreateUIObject(UIObjectKind::Canvas);
		if (ImGui::MenuItem(TrId("Panel"))) CreateUIObject(UIObjectKind::Panel);
		if (ImGui::MenuItem(TrId("Image"))) CreateUIObject(UIObjectKind::Image);
		if (ImGui::MenuItem(TrId("Text"))) CreateUIObject(UIObjectKind::Text);
		if (ImGui::MenuItem(TrId("Progress Bar"))) CreateUIObject(UIObjectKind::ProgressBar);
		if (ImGui::MenuItem(TrId("Button"))) CreateUIObject(UIObjectKind::Button);
		if (ImGui::MenuItem(TrId("Scroll View"))) CreateUIObject(UIObjectKind::ScrollView);
		ImGui::EndMenu();
	}

	ImGui::Separator();
	if (ImGui::BeginMenu(TrId("Samples"))) {
		const bool canCreate = (sceneState_ == EditorSceneState::Edit) && !currentProjectRoot_.empty();
		if (ImGui::MenuItem(TrId("Survivors Demo (new scene)"), nullptr, false, canCreate)) {
			CreateSurvivorsDemo();
		}
		ImGui::SetItemTooltip("%s", Tr("Creates Assets/Scenes/SurvivorsDemo.scene.json and the Enemy / Bullet prefabs,\n"
			"using the Survivors* sample scripts in GameScripts. Unsaved changes in the current scene are discarded."));
		if (ImGui::MenuItem(TrId("Third Person Demo (new scene)"), nullptr, false, canCreate)) {
			CreateThirdPersonDemo();
		}
		if (ImGui::MenuItem(TrId("Tornado Effect (new scene)"), nullptr, false, canCreate)) {
			CreateEffectTemplateSample("Tornado");
		}
		ImGui::EndMenu();
	}
#endif
}

void EditorSuite::DrawViewportsPanel()
{
#ifdef USE_IMGUI
	ImGuiIO& io = ImGui::GetIO();
	const EditorAreas& areas = editorAreas_;
	ImGui::SetNextWindowPos(ImVec2(areas.left, areas.top));
	ImGui::SetNextWindowSize(ImVec2(areas.center, areas.middle));
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;

	if (ImGui::Begin(TrId("Viewport"), nullptr, flags)) {
		DrawPrefabModeBar();
		if (ImGui::BeginTabBar("ViewportTabs")) {
			// TAB 1: # SCENE VIEW (Interactive 3D Viewport)
			if (ImGui::BeginTabItem(TrId("# Scene"))) {
				sceneViewShown_ = true;
				DrawInteractiveSceneImage(ImGui::GetContentRegionAvail());
				ImGui::EndTabItem();
			}

			// TAB 2: GAME VIEW (Player Camera)
			if (ImGui::BeginTabItem(TrId("Game"))) {
				gameViewShown_ = true;
				const ImVec2 area = ImGui::GetContentRegionAvail();
				const ImVec2 areaPos = ImGui::GetCursorScreenPos();
				// Aspect lock: the picture keeps the chosen shape inside the panel (bars around it), like the exported game's window
				const ScenePicking::FitRect fit = ScenePicking::FitToAspect(area.x, area.y, ScenePicking::GameAspectValue(gameAspectChoice_));
				const ImVec2 avail(fit.width, fit.height);
				const ImVec2 imgPos(areaPos.x + fit.x, areaPos.y + fit.y);
				if (fit.x > 0.0f || fit.y > 0.0f) ImGui::GetWindowDrawList()->AddRectFilled(areaPos, ImVec2(areaPos.x + area.x, areaPos.y + area.y), IM_COL32(0, 0, 0, 255));
				ImGui::SetCursorScreenPos(imgPos);
				ImGui::Image(ImTextureRef((ImTextureID)gameViewRT_.GetSrvGPUHandle().ptr), avail);
				RecordGameViewRect(ImGui::GetItemRectMin().x, ImGui::GetItemRectMin().y, ImGui::GetItemRectSize().x, ImGui::GetItemRectSize().y);

				if (isTetrisActive_) {
					DrawTetrisHUD(imgPos, avail);
				}
				const char* aspects[ScenePicking::kGameAspectCount] = { Tr("Free Aspect"), "16:9", "16:10", "4:3", "21:9" };
				ImGui::SetCursorScreenPos(ImVec2(areaPos.x + area.x - 118.0f, areaPos.y + 6.0f));
				ImGui::SetNextItemWidth(112.0f);
				ImGui::Combo("##GameAspect", &gameAspectChoice_, aspects, ScenePicking::kGameAspectCount);
				ImGui::SetItemTooltip("%s", Tr("Shape of the Game view. Free follows the panel; the others show the game as a window of that shape would."));
				ImGui::EndTabItem();
			}

			// TAB 3: DUAL SPLIT VIEW
			if (ImGui::BeginTabItem(TrId("Dual Split"))) {
				sceneViewShown_ = gameViewShown_ = true;
				ImVec2 avail = ImGui::GetContentRegionAvail();
				float halfW = (avail.x - 8.0f) * 0.5f;
				const ImVec2 start = ImGui::GetCursorScreenPos();
				DrawInteractiveSceneImage(ImVec2(halfW, avail.y)); // the left half moves and edits like the Scene tab
				ImGui::SetCursorScreenPos(ImVec2(start.x + halfW + 8.0f, start.y)); // the overlays moved the cursor
				ImGui::Image(ImTextureRef((ImTextureID)gameViewRT_.GetSrvGPUHandle().ptr), ImVec2(halfW, avail.y));
				RecordGameViewRect(ImGui::GetItemRectMin().x, ImGui::GetItemRectMin().y, ImGui::GetItemRectSize().x, ImGui::GetItemRectSize().y);
				ImGui::EndTabItem();
			}

			ImGui::EndTabBar();
		}
		if (sceneState_ == EditorSceneState::Play || sceneState_ == EditorSceneState::Pause) {
			const ImVec2 wPos = ImGui::GetWindowPos();
			const ImVec2 wSize = ImGui::GetWindowSize();
			const ImU32 borderCol = (sceneState_ == EditorSceneState::Play)
				? IM_COL32(55, 205, 95, 210)
				: IM_COL32(235, 175, 50, 210);
			ImGui::GetForegroundDrawList()->AddRect(
				wPos, ImVec2(wPos.x + wSize.x, wPos.y + wSize.y), borderCol, 0.0f, 0, 2.5f);
		}
	}
	ImGui::End();
#endif
}


void EditorSuite::SetEditorLayout(const StudioLayout& layout)
{
	editorLayout_ = layout;
	if (!isRunningTests_) SaveStudioLayout(editorLayout_, "editor");
}

bool EditorSuite::DrawFoldedPanelStrip(const char* id, float x, float y, float w, float h, const char* icon, const char* tooltip)
{
	bool clicked = false;
#ifdef USE_IMGUI
	ImGui::SetNextWindowPos(ImVec2(x, y));
	ImGui::SetNextWindowSize(ImVec2(w, h));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(2.0f, 4.0f));
	if (ImGui::Begin(id, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
		clicked = ImGui::Button(icon, ImVec2(w - 4.0f, (std::min)(h - 8.0f, 28.0f)));
		ImGui::SetItemTooltip("%s", tooltip);
	}
	ImGui::End();
	ImGui::PopStyleVar();
#else
	(void)id; (void)x; (void)y; (void)w; (void)h; (void)icon; (void)tooltip;
#endif
	return clicked;
}

void EditorSuite::DrawEditorLayoutDividers()
{
#ifdef USE_IMGUI
	// The gaps between the panels: drag to resize, double-click to fold. Handled from the mouse directly (the panel
	// windows do not resize themselves), so a panel that is in front never hides its own edge.
	const ImGuiIO& io = ImGui::GetIO();
	const EditorAreas& a = editorAreas_;
	const float screenW = io.DisplaySize.x;
	const float rows = a.statusTop - a.top;
	constexpr float kGrab = 4.0f; // pixels either side of a gap
	const ImVec2 mouse = io.MousePos;
	const float rightEdge = screenW - a.right;
	const float bottomEdge = a.top + a.middle;
	const auto hoverV = [&](float x) { return std::abs(mouse.x - x) <= kGrab && mouse.y >= a.top && mouse.y <= bottomEdge; };
	const auto hoverH = [&](float y) { return std::abs(mouse.y - y) <= kGrab && mouse.y <= a.statusTop; };
	int hovered = -1;
	if (a.leftShown && hoverV(a.left)) hovered = 0;
	else if (a.rightShown && hoverV(rightEdge)) hovered = 1;
	else if (a.bottomShown && hoverH(bottomEdge)) hovered = 2;
	const bool popupOpen = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
	// A floating window (Effect Studio, Animator, ...) in front of a gap gets the mouse: the panels are NoMove, floating windows are not
	const ImGuiWindow* over = ImGui::GetCurrentContext()->HoveredWindow;
	const bool floatingInFront = over && !(over->RootWindow->Flags & ImGuiWindowFlags_NoMove);
	const bool free = !popupOpen && !floatingInFront && !ImGui::IsAnyItemActive() && layoutDrag_.divider < 0;
	if (free && hovered >= 0) {
		ImGui::SetMouseCursor(hovered == 2 ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeEW);
		if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
			StudioLayout l = editorLayout_;
			if (hovered == 0) l.leftFolded = true;
			else if (hovered == 1) l.rightFolded = true;
			else l.bottomFolded = true;
			SetEditorLayout(l);
		} else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			layoutDrag_ = { hovered, editorLayout_, mouse.x, mouse.y };
		}
	}
	if (layoutDrag_.divider >= 0) {
		ImGui::SetMouseCursor(layoutDrag_.divider == 2 ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeEW);
		const float dx = mouse.x - layoutDrag_.startX;
		const float dy = mouse.y - layoutDrag_.startY;
		if (layoutDrag_.divider == 0) editorLayout_ = DragDivider(layoutDrag_.start, StudioDivider::Left, dx, screenW);
		else if (layoutDrag_.divider == 1) editorLayout_ = DragDivider(layoutDrag_.start, StudioDivider::Right, dx, screenW);
		else editorLayout_ = DragBottomDivider(layoutDrag_.start, dy, rows);
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			layoutDrag_.divider = -1;
			SetEditorLayout(editorLayout_); // remembered once, when the drag ends
		}
	}
	// A thin accent line shows which gap the mouse is on
	const int shown = layoutDrag_.divider >= 0 ? layoutDrag_.divider : (free ? hovered : -1);
	if (shown >= 0) {
		ImDrawList* draw = ImGui::GetForegroundDrawList();
		const ImU32 col = ImGui::GetColorU32(ImGuiCol_SeparatorActive);
		if (shown == 0) draw->AddLine(ImVec2(a.left, a.top), ImVec2(a.left, bottomEdge), col, 2.0f);
		else if (shown == 1) draw->AddLine(ImVec2(rightEdge, a.top), ImVec2(rightEdge, bottomEdge), col, 2.0f);
		else draw->AddLine(ImVec2(0.0f, bottomEdge), ImVec2(screenW, bottomEdge), col, 2.0f);
		if (layoutDrag_.divider < 0) ImGui::SetTooltip("%s", Tr("Drag to resize. Double-click to fold this panel."));
	}
#endif
}

void EditorSuite::DrawStatusBar()
{
#ifdef USE_IMGUI
	const ImGuiIO& io = ImGui::GetIO();
	ImGui::SetNextWindowPos(ImVec2(0.0f, editorAreas_.statusTop));
	ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, kEditorStatusBarHeight));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 3.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, 1.0f));
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus;
	if (ImGui::Begin("##StatusBar", nullptr, flags)) {
		// Left: the scene and what is selected
		const std::string scene = currentSceneName_.empty() ? std::string(Tr("Untitled")) : currentSceneName_;
		ImGui::TextUnformatted(std::format("{} {}{}", ICON_MD_LANDSCAPE, scene, isSceneDirty_ ? " *" : "").c_str());
		if (!currentScenePath_.empty()) ImGui::SetItemTooltip("%s", currentScenePath_.c_str());
		ImGui::SameLine(0.0f, 16.0f);
		const int selected = selectedObjectIndex_ >= 0 ? 1 + static_cast<int>(extraSelection_.size()) : 0;
		const std::string counts = std::format("{} {}  |  {} {}", gameObjects_.size(), Tr("objects"), selected, Tr("selected"));
		ImGui::TextDisabled("%s", counts.c_str());

		// Right: frame time, then the warnings and errors (click: Console)
		const std::string frame = std::format("{} {:.0f} FPS  {:.1f} ms", ICON_MD_SPEED, io.Framerate, io.Framerate > 0.0f ? 1000.0f / io.Framerate : 0.0f);
		const std::string warnings = std::format("{} {}", ICON_MD_WARNING, warningCount_);
		const std::string errors = std::format("{} {}", ICON_MD_ERROR, errorCount_);
		const ImGuiStyle& style = ImGui::GetStyle();
		const float pillW = [&](const std::string& s) { return ImGui::CalcTextSize(s.c_str()).x + style.FramePadding.x * 2.0f; }(warnings)
			+ ImGui::CalcTextSize(errors.c_str()).x + style.FramePadding.x * 2.0f + style.ItemSpacing.x;
		const float rightW = ImGui::CalcTextSize(frame.c_str()).x + 16.0f + pillW;
		ImGui::SameLine((std::max)(ImGui::GetCursorPosX() + 16.0f, ImGui::GetWindowWidth() - rightW - 8.0f));
		ImGui::TextDisabled("%s", frame.c_str());
		ImGui::SameLine(0.0f, 16.0f);
		const auto pill = [&](const std::string& text, int count, const ImVec4& colour, const char* tip) {
			ImGui::PushStyleColor(ImGuiCol_Text, count > 0 ? colour : style.Colors[ImGuiCol_TextDisabled]);
			const bool clicked = ImGui::SmallButton(text.c_str());
			ImGui::PopStyleColor();
			ImGui::SetItemTooltip("%s", tip);
			if (clicked) {
				focusConsoleTab_ = true;
				if (editorLayout_.bottomFolded) { StudioLayout l = editorLayout_; l.bottomFolded = false; SetEditorLayout(l); }
			}
		};
		pill(warnings + "##StatusWarnings", warningCount_, ImVec4(1.0f, 0.78f, 0.25f, 1.0f), Tr("Warnings in the Console. Click to open it."));
		ImGui::SameLine();
		pill(errors + "##StatusErrors", errorCount_, ImVec4(1.0f, 0.40f, 0.40f, 1.0f), Tr("Errors in the Console. Click to open it."));
	}
	ImGui::End();
	ImGui::PopStyleVar(2);
#endif
}

void EditorSuite::DrawInteractiveSceneImage(const ImVec2& size)
{
#ifdef USE_IMGUI
	// The Scene view image with everything it does: fly / pan / zoom, terrain sculpting, gizmos and overlays.
	// Used by the "# Scene" tab and the left half of "Dual Split".
	ImGuiIO& io = ImGui::GetIO();
	ImVec2 imgPos = ImGui::GetCursorScreenPos();

	sceneViewAspect_ = ViewAspect(size.x, size.y, sceneViewAspect_);
	ImGui::Image(ImTextureRef((ImTextureID)editViewRT_.GetSrvGPUHandle().ptr), size);

	bool isHovered = ImGui::IsItemHovered();
	AcceptSceneViewDrop(imgPos, size);

	// Flight Camera Navigation (RMB held inside # Scene)
	if (isHovered && ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
		isFlightNavigating_ = true;
		ImVec2 mouseDelta = io.MouseDelta;
		float rotSpeed = 0.003f;
		editorCamera_.rotation.y += mouseDelta.x * rotSpeed;
		editorCamera_.rotation.x += mouseDelta.y * rotSpeed;
		editorCamera_.rotation.x = std::clamp(editorCamera_.rotation.x, -1.5f, 1.5f);

		float moveSpeed = sceneCameraSpeed_ * io.DeltaTime;
		if (io.KeyShift) moveSpeed *= 2.5f;

		Vector3 forward = { std::sin(editorCamera_.rotation.y), 0.0f, std::cos(editorCamera_.rotation.y) };
		Vector3 right = { std::cos(editorCamera_.rotation.y), 0.0f, -std::sin(editorCamera_.rotation.y) };

		if (ImGui::IsKeyDown(ImGuiKey_W)) editorCamera_.translation = editorCamera_.translation + (forward * moveSpeed);
		if (ImGui::IsKeyDown(ImGuiKey_S)) editorCamera_.translation = editorCamera_.translation - (forward * moveSpeed);
		if (ImGui::IsKeyDown(ImGuiKey_D)) editorCamera_.translation = editorCamera_.translation + (right * moveSpeed);
		if (ImGui::IsKeyDown(ImGuiKey_A)) editorCamera_.translation = editorCamera_.translation - (right * moveSpeed);
		if (ImGui::IsKeyDown(ImGuiKey_E)) editorCamera_.translation.y += moveSpeed;
		if (ImGui::IsKeyDown(ImGuiKey_Q)) editorCamera_.translation.y -= moveSpeed;
	} else {
		isFlightNavigating_ = false;
	}

	// MMB Pan
	if (isHovered && ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
		float panSpeed = 0.015f;
		Vector3 right = { std::cos(editorCamera_.rotation.y), 0.0f, -std::sin(editorCamera_.rotation.y) };
		editorCamera_.translation = editorCamera_.translation - (right * (io.MouseDelta.x * panSpeed));
		editorCamera_.translation.y += io.MouseDelta.y * panSpeed;
	}

	// Mouse Wheel Zoom (over the orientation widget the wheel sets the fly speed instead)
	const ImVec2 widget = OrientationWidgetCenter(imgPos, size);
	const bool overWidget = (io.MousePos.x - widget.x) * (io.MousePos.x - widget.x) + (io.MousePos.y - widget.y) * (io.MousePos.y - widget.y) < 36.0f * 36.0f;
	if (isHovered && !overWidget && io.MouseWheel != 0.0f) {
		Vector3 forward = { std::sin(editorCamera_.rotation.y), -std::sin(editorCamera_.rotation.x), std::cos(editorCamera_.rotation.y) };
		editorCamera_.translation = editorCamera_.translation + (forward * (io.MouseWheel * 1.5f));
	}

	UpdateTerrainSculptInput(imgPos, size, isHovered);
	DrawSceneViewOverlays(imgPos, size);
	HandleSceneViewMouse(imgPos, size, isHovered);
#else
	(void)size;
#endif
}
