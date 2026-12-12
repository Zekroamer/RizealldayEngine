#include "EditorSuiteInternal.h"

void EditorSuite::RefreshAvailableCubemaps()
{
	availableCubemaps_.clear();
	std::vector<std::string> searchDirs = { "Resources", "Resources/Skybox", "Assets" };
	for (const auto& dir : searchDirs) {
		if (std::filesystem::exists(dir)) {
			for (const auto& entry : std::filesystem::recursive_directory_iterator(dir)) {
				if (entry.is_regular_file() && entry.path().extension() == ".dds") {
					availableCubemaps_.push_back(entry.path().string());
				}
			}
		}
	}
	if (availableCubemaps_.empty()) {
		availableCubemaps_.push_back("Resources/skybox.dds");
	}
}

void EditorSuite::DrawPostProcessSettingsUI()
{
#ifdef USE_IMGUI
	ImGui::Spacing();
	ImGui::TextColored(ImVec4(0.3f, 0.7f, 1.0f, 1.0f), "%s", Tr("Post Processing (Game view)"));
	ImGui::Separator();

	PostProcessSettings& post = postSettings_;
	bool changed = ImGui::Checkbox(TrId("Enable Post Processing"), &post.enabled);
	if (ImGui::BeginCombo(TrId("Look Preset"), Tr("Choose..."))) {
		for (const char* preset : kPostLookPresets) {
			if (ImGui::Selectable(Tr(preset))) changed |= ApplyPostLookPreset(post, preset);
		}
		ImGui::EndCombo();
	}
	ImGui::SetItemTooltip("%s", Tr("Sets grading, bloom, vignette and letterbox. Shadows, ambient occlusion and fog stay."));
	if (ImGui::Checkbox(TrId("Preview in Scene View"), &scenePostPreview_)) Localization::SetEditorSettingBool("scenePostPreview", scenePostPreview_);
	ImGui::SetItemTooltip("%s", Tr("Preview the game's post-processing (bloom, grading, screen effects) in the Scene view"));
	ImGui::BeginDisabled(!post.enabled);
	changed |= ImGui::Checkbox(TrId("Tone Mapping (ACES)"), &post.toneMapping);
	changed |= ImGui::DragFloat(TrId("Exposure"), &post.exposure, 0.01f, 0.0f, 10.0f);
	changed |= ImGui::Checkbox(TrId("Auto Exposure"), &post.autoExposure);
	ImGui::SetItemTooltip("%s", Tr("Adapts exposure to scene brightness like the human eye"));
	if (post.autoExposure) {
		ImGui::Indent();
		changed |= ImGui::DragFloat(TrId("Exposure Compensation (EV)"), &post.exposureCompensation, 0.05f, -10.0f, 10.0f);
		changed |= ImGui::DragFloat(TrId("Min EV"), &post.minEV, 0.1f, -16.0f, post.maxEV);
		changed |= ImGui::DragFloat(TrId("Max EV"), &post.maxEV, 0.1f, post.minEV, 16.0f);
		changed |= ImGui::DragFloat(TrId("Adapt Speed Up"), &post.adaptSpeedUp, 0.05f, 0.01f, 30.0f, "%.2f s");
		ImGui::SetItemTooltip("%s", Tr("Seconds to brighten when entering a dark area"));
		changed |= ImGui::DragFloat(TrId("Adapt Speed Down"), &post.adaptSpeedDown, 0.05f, 0.01f, 30.0f, "%.2f s");
		ImGui::SetItemTooltip("%s", Tr("Seconds to darken when entering a bright area"));
		changed |= ImGui::SliderFloat(TrId("Low Percent"), &post.lowPercent, 0.0f, (std::max)(post.highPercent - 0.01f, 0.0f), "%.2f");
		changed |= ImGui::SliderFloat(TrId("High Percent"), &post.highPercent, (std::min)(post.lowPercent + 0.01f, 1.0f), 1.0f, "%.2f");
		changed |= ImGui::DragFloat(TrId("Center Weight"), &post.centerWeight, 0.05f, 0.0f, 10.0f);
		ImGui::SetItemTooltip("%s", Tr("How much more the center of the screen counts than the edges"));
		if (ImGui::Button(TrId("Reset Exposure"))) ResetExposure();
		ImGui::SetItemTooltip("%s", Tr("Jump straight to the current scene brightness (useful after moving the camera)"));
		ImGui::Unindent();
	}
	changed |= ImGui::Checkbox(TrId("Bloom"), &post.bloom);
	changed |= ImGui::DragFloat(TrId("Bloom Threshold"), &post.bloomThreshold, 0.01f, 0.0f, 10.0f);
	changed |= ImGui::DragFloat(TrId("Bloom Intensity"), &post.bloomIntensity, 0.01f, 0.0f, 5.0f);
	changed |= ImGui::Checkbox(TrId("Diffusion (Soft Glow)"), &post.diffusion);
	ImGui::SetItemTooltip("%s", Tr("Wide, low-threshold anime glow that lifts dark halos without blowing out white surfaces"));
	if (post.diffusion) {
		ImGui::Indent();
		changed |= ImGui::DragFloat(TrId("Diffusion Threshold"), &post.diffusionThreshold, 0.01f, 0.0f, 5.0f);
		changed |= ImGui::SliderInt(TrId("Diffusion Radius"), &post.diffusionRadius, 2, PostProcess::kBloomLevels);
		changed |= ImGui::DragFloat(TrId("Diffusion Intensity"), &post.diffusionIntensity, 0.01f, 0.0f, 2.0f);
		ImGui::Unindent();
	}
	changed |= ImGui::DragFloat(TrId("Contrast"), &post.contrast, 0.01f, 0.0f, 3.0f);
	changed |= ImGui::DragFloat(TrId("Saturation"), &post.saturation, 0.01f, 0.0f, 3.0f);
	changed |= ImGui::ColorEdit3(TrId("Tint"), &post.tint.x);
	changed |= ImGui::DragFloat(TrId("Vignette"), &post.vignette, 0.01f, 0.0f, 1.0f);
	changed |= ImGui::DragFloat(TrId("Letterbox"), &post.letterbox, 0.002f, 0.0f, 0.45f);
	{
		int aaMode = static_cast<int>(post.EffectiveAntiAliasing());
		const char* aaItems[3] = { Tr("None"), Tr("FXAA"), Tr("TAA") };
		if (ImGui::Combo(TrId("Anti-Aliasing"), &aaMode, aaItems, 3)) {
			post.antiAliasing = aaMode;
			post.fxaa = (aaMode == static_cast<int>(AntiAliasingMode::FXAA));
			changed = true;
		}
		ImGui::SetItemTooltip("%s", Tr("FXAA smooths edges in one pass; TAA uses motion vectors and sub-pixel jitter to remove shimmering on thin geometry and foliage"));
	}
	changed |= ImGui::Checkbox(TrId("Motion Blur"), &post.motionBlur);
	ImGui::SetItemTooltip("%s", Tr("Blurs fast camera pans and moving objects along per-pixel motion vectors"));
	if (post.motionBlur) {
		ImGui::Indent();
		changed |= ImGui::DragFloat(TrId("Motion Blur Strength"), &post.motionBlurStrength, 0.02f, 0.0f, 2.0f, "%.2f");
		changed |= ImGui::DragFloat(TrId("Max Blur Pixels"), &post.motionBlurMaxPx, 0.5f, 1.0f, 64.0f, "%.1f px");
		ImGui::Unindent();
	}
	changed |= ImGui::Checkbox(TrId("Ambient Occlusion"), &post.ssao);
	changed |= ImGui::Checkbox(TrId("Ambient Only AO"), &post.aoOnlyAmbient);
	ImGui::SetItemTooltip("%s", Tr("Darkens only ambient and sky light, preserving direct sunlight and emissive surfaces"));
	changed |= ImGui::DragFloat(TrId("Occlusion Radius"), &post.ssaoRadius, 0.01f, 0.05f, 5.0f);
	changed |= ImGui::DragFloat(TrId("Occlusion Intensity"), &post.ssaoIntensity, 0.01f, 0.0f, 3.0f);
	changed |= ImGui::Checkbox(TrId("Depth of Field"), &post.dof);
	ImGui::SetItemTooltip("%s", Tr("Blurs near foreground and far background outside the focus band"));
	if (post.dof) {
		ImGui::Indent();
		changed |= ImGui::DragFloat(TrId("Focus Distance"), &post.focusDistance, 0.1f, 0.05f, 500.0f, "%.2f");
		changed |= ImGui::DragFloat(TrId("Focus Range"), &post.focusRange, 0.1f, 0.0f, 200.0f, "%.2f");
		changed |= ImGui::DragFloat(TrId("Near Blur"), &post.nearBlur, 0.1f, 0.0f, 24.0f, "%.1f px");
		changed |= ImGui::DragFloat(TrId("Far Blur"), &post.farBlur, 0.1f, 0.0f, 24.0f, "%.1f px");
		const GameObject* focusedObj = post.focusObject != 0 ? FindGameObjectById(post.focusObject, false) : nullptr;
		const char* focusPreview = focusedObj ? focusedObj->name.c_str() : Tr("(none)");
		if (ImGui::BeginCombo(TrId("Focus Object"), focusPreview)) {
			if (ImGui::Selectable(Tr("(none)"), post.focusObject == 0)) {
				post.focusObject = 0;
				changed = true;
			}
			for (const GameObject& obj : gameObjects_) {
				ImGui::PushID(static_cast<int>(obj.id));
				const bool selected = (post.focusObject == obj.id);
				if (ImGui::Selectable(obj.name.c_str(), selected)) {
					post.focusObject = obj.id;
					changed = true;
				}
				if (selected) ImGui::SetItemDefaultFocus();
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}
		changed |= ImGui::DragFloat(TrId("Auto Focus Speed"), &post.autoFocusSpeed, 0.1f, 0.0f, 30.0f, "%.1f");
		ImGui::Unindent();
	}
	changed |= ImGui::Checkbox(TrId("Screen-Space Reflections"), &post.ssr);
	ImGui::SetItemTooltip("%s", Tr("Reflects on-screen geometry on glossy floors and water, falling back to the sky probe on miss"));
	if (post.ssr) {
		ImGui::Indent();
		changed |= ImGui::DragFloat(TrId("Max Distance"), &post.ssrMaxDistance, 0.25f, 1.0f, 200.0f, "%.1f");
		changed |= ImGui::DragFloat(TrId("Thickness"), &post.ssrThickness, 0.01f, 0.02f, 5.0f, "%.2f");
		changed |= ImGui::SliderFloat(TrId("Roughness Cutoff"), &post.ssrRoughnessCutoff, 0.05f, 0.85f, "%.2f");
		changed |= ImGui::DragFloat(TrId("Reflection Intensity"), &post.ssrIntensity, 0.02f, 0.0f, 2.0f, "%.2f");
		ImGui::Unindent();
	}
	changed |= ImGui::Checkbox(TrId("Volumetric Fog"), &post.volumetricFog);
	ImGui::SetItemTooltip("%s", Tr("Froxel-grid volumetric fog lit by the sun (with shadow light shafts), local lights, and Fog Volume boxes"));
	if (post.volumetricFog) {
		ImGui::Indent();
		changed |= ImGui::DragFloat(TrId("Volumetric Density"), &post.volumetricDensity, 0.002f, 0.0f, 1.0f, "%.3f");
		changed |= ImGui::SliderFloat(TrId("Anisotropy"), &post.volumetricAnisotropy, -0.85f, 0.85f, "%.2f");
		ImGui::SetItemTooltip("%s", Tr("Henyey-Greenstein phase g (positive = bright forward light shafts toward the light)"));
		changed |= ImGui::DragFloat(TrId("Volumetric Distance"), &post.volumetricDistance, 1.0f, 5.0f, 300.0f, "%.1f");
		changed |= ImGui::DragFloat(TrId("Sun Scattering"), &post.volumetricSunScattering, 0.05f, 0.0f, 10.0f, "%.2f");
		changed |= ImGui::DragFloat(TrId("Local Scattering"), &post.volumetricLocalScattering, 0.05f, 0.0f, 10.0f, "%.2f");
		ImGui::Unindent();
	}
	ImGui::EndDisabled();

	ImGui::Spacing();
	ImGui::TextColored(ImVec4(0.3f, 0.7f, 1.0f, 1.0f), "%s", Tr("Lighting Quality"));
	ImGui::Separator();
	changed |= ImGui::SliderInt(TrId("Shadow Cascades"), &post.shadowCascades, 0, 4);
	ImGui::SetItemTooltip("%s", Tr("0 = one shadow map over the whole scene. More = sharper shadows near the camera."));
	changed |= ImGui::DragFloat(TrId("Shadow Distance"), &post.shadowDistance, 1.0f, 5.0f, 1000.0f);
	changed |= ImGui::DragFloat(TrId("Environment Intensity"), &post.environmentIntensity, 0.01f, 0.0f, 10.0f);
	ImGui::SetItemTooltip("%s", Tr("How much the sky lights PBR materials"));

	ImGui::Spacing();
	ImGui::TextColored(ImVec4(0.3f, 0.7f, 1.0f, 1.0f), "%s", Tr("Fog"));
	ImGui::Separator();
	changed |= ImGui::Checkbox(TrId("Enable Fog"), &post.fogEnabled);
	ImGui::BeginDisabled(!post.fogEnabled);
	changed |= ImGui::ColorEdit3(TrId("Fog Color"), &post.fogColor.x);
	changed |= ImGui::DragFloat(TrId("Fog Density"), &post.fogDensity, 0.001f, 0.0f, 10.0f, "%.3f");
	changed |= ImGui::DragFloat(TrId("Fog Height"), &post.fogHeight, 0.1f);
	changed |= ImGui::DragFloat(TrId("Height Falloff"), &post.fogHeightFalloff, 0.005f, 0.0f, 10.0f, "%.3f");
	ImGui::SetItemTooltip("%s", Tr("How fast the fog thins out above Fog Height. 0 = the same at every height."));
	ImGui::EndDisabled();
	if (changed) {
		isSceneDirty_ = true;
		PushUndoSnapshot();
	}

	// Screen Effects: the scene's own full-screen effects, drawn top to bottom over the picture (saved in the scene)
	ImGui::Spacing();
	ImGui::TextColored(ImVec4(0.3f, 0.7f, 1.0f, 1.0f), "%s", Tr("Screen Effects"));
	ImGui::Separator();
	ImGui::PushTextWrapPos(0.0f);
	ImGui::TextDisabled("%s", Tr("Drawn top to bottom over the scene, in the Game view and in the exported game (Scene view: turn on Post FX). Saved with the scene."));
	ImGui::PopTextWrapPos();
	int moveIndex = -1, moveDelta = 0, removeIndex = -1;
	bool stackChanged = false;
	const std::string previewed = ScreenPreviewAsset();
	const int effectCount = static_cast<int>(sceneScreenEffects_.size());
	for (int i = 0; i < effectCount; ++i) {
		SceneScreenEffect& e = sceneScreenEffects_[i];
		const bool graph = e.file.ends_with(".vfxscreen.json");
		const EffectMaterialEntry* entry = graph ? GetScreenGraph(e.file) : nullptr;
		ImGui::PushID(i);
		ImGui::Separator();
		const float rowRight = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
		stackChanged |= ImGui::Checkbox("##On", &e.enabled);
		ImGui::SetItemTooltip("%s", Tr("Turns this effect on or off"));
		ImGui::SameLine();
		ImGui::TextUnformatted(ScreenEffectDisplayName(e.file).c_str());
		if (ImGui::IsItemHovered()) {
			const std::string hint = graph ? std::string() : ScreenEffectShaderHint("shaders/" + e.file);
			ImGui::SetTooltip("%s", hint.empty() ? e.file.c_str() : hint.c_str());
		}
		// A graph or shader that does not compile shows nothing: say why
		if (e.enabled && e.file != previewed && !postProcess_.HasEffectPass(i)) {
			ImGui::SameLine();
			ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.35f, 1.0f), "%s", ICON_MD_ERROR);
			const std::string why = entry && !entry->errors.empty() ? entry->errors.front().message : std::string(Tr("It does not compile: see the Console"));
			ImGui::SetItemTooltip("%s", why.c_str());
		}
		const float button = ImGui::GetFrameHeight();
		const float spacing = ImGui::GetStyle().ItemSpacing.x;
		const int buttons = graph ? 4 : 3;
		ImGui::SameLine(rowRight - buttons * button - (buttons - 1) * spacing);
		if (graph) {
			if (ImGui::Button(ICON_MD_EDIT "##Edit", ImVec2(button, 0.0f))) OpenMaterialGraph(e.file);
			ImGui::SetItemTooltip("%s", Tr("Edit in the Effect Studio"));
			ImGui::SameLine();
		}
		ImGui::BeginDisabled(i == 0);
		if (ImGui::Button(ICON_MD_ARROW_UPWARD "##Up", ImVec2(button, 0.0f))) {
			moveIndex = i;
			moveDelta = -1;
		}
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("%s", Tr("Move up: drawn earlier"));
		ImGui::SameLine();
		ImGui::BeginDisabled(i + 1 == effectCount);
		if (ImGui::Button(ICON_MD_ARROW_DOWNWARD "##Down", ImVec2(button, 0.0f))) {
			moveIndex = i;
			moveDelta = 1;
		}
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("%s", Tr("Move down: drawn later, over the ones above"));
		ImGui::SameLine();
		if (ImGui::Button(ICON_MD_CLOSE "##Remove", ImVec2(button, 0.0f))) removeIndex = i;
		ImGui::SetItemTooltip("%s", Tr("Remove from the scene"));

		ImGui::BeginDisabled(!e.enabled);
		stackChanged |= ImGui::SliderFloat(TrId("Intensity"), &e.intensity, 0.0f, 1.0f);
		ImGui::SetItemTooltip("%s", Tr("How much of the effect shows: 0 = the scene unchanged, 1 = the full effect"));
		if (graph && entry) {
			// The graph's own parameters by name: parameter i is gParams[i]
			for (size_t p = 0; p < entry->parameters.size() && p < PostProcess::kScreenEffectParams / 4; ++p) {
				float* slot = &e.params[p * 4];
				Vector4 value{ slot[0], slot[1], slot[2], slot[3] };
				if (EditorSuiteDetail::DrawGraphParameterValue(std::format("{}##Param{}", entry->parameters[p].name, p).c_str(), entry->parameters[p].type, value)) {
					slot[0] = value.x;
					slot[1] = value.y;
					slot[2] = value.z;
					slot[3] = value.w;
					stackChanged = true;
				}
			}
		} else if (!graph) {
			stackChanged |= ImGui::DragFloat4(TrId("gParams[0]"), &e.params[0], 0.01f);
			stackChanged |= ImGui::DragFloat4(TrId("gParams[1]"), &e.params[4], 0.01f);
		}
		ImGui::EndDisabled();
		ImGui::PopID();
	}
	if (moveIndex >= 0) MoveScreenEffectInScene(moveIndex, moveDelta);
	if (removeIndex >= 0) RemoveScreenEffectFromScene(removeIndex);
	if (stackChanged) {
		isSceneDirty_ = true;
		PushUndoSnapshot();
	}
	if (sceneScreenEffects_.empty()) ImGui::TextDisabled("%s", Tr("No screen effects in this scene yet."));

	// The project's screen graphs (made in the Effect Studio), then the engine's ScreenEffect shaders
	const bool full = sceneScreenEffects_.size() >= PostProcess::kMaxStackEffects;
	ImGui::BeginDisabled(full);
	if (ImGui::BeginCombo(TrId("Add Screen Effect"), Tr("Choose an effect..."))) {
		const std::vector<std::string> files = ScreenEffectChoices();
		for (const std::string& file : files) {
			if (ImGui::Selectable(std::format("{}##{}", ScreenEffectDisplayName(file), file).c_str())) AddScreenEffectToScene(file);
			ImGui::SetItemTooltip("%s", file.c_str());
		}
		if (files.empty()) ImGui::TextDisabled("%s", Tr("No screen effects yet: make one in the Effect Studio (New > Screen Graph)."));
		ImGui::EndCombo();
	}
	ImGui::EndDisabled();
	// A screen graph dragged from the Project panel goes to the end of the list
	if (std::string dropped; !full && AcceptAssetPathDrop(dropped) && dropped.ends_with(".vfxscreen.json")) AddScreenEffectToScene(dropped);
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
		ImGui::SetTooltip("%s", full ? Tr("A scene has up to 16 screen effects.") : Tr("Adds a screen graph of the project or a ScreenEffect shader of the engine at the end of the list"));
	}
	ImGui::PushTextWrapPos(0.0f);
	ImGui::TextDisabled("%s", Tr("Objects' Screen Effect components draw after these, then the scripts' SetScreenEffect. Play clears the scripts' effects, not the scene's."));
	ImGui::PopTextWrapPos();

	ImGui::Spacing();
	ImGui::TextDisabled("%s", Tr("Impact Pulse"));
	ImGui::DragFloat(TrId("Bloom Boost"), &impactPulseTest_.bloomBoost, 0.05f, 0.0f, 10.0f);
	ImGui::SliderFloat(TrId("Radial Blur"), &impactPulseTest_.radialBlur, 0.0f, 1.0f);
	ImGui::DragFloat(TrId("Shake"), &impactPulseTest_.shake, 0.01f, 0.0f, 2.0f);
	ImGui::DragFloat(TrId("Seconds"), &impactPulseTest_.seconds, 0.01f, 0.05f, 3.0f);
	if (ImGui::Button(TrId("Test Impact Pulse"))) TriggerImpactPulse(impactPulseTest_);
	ImGui::SetItemTooltip("%s", Tr("Flash, blur and shake as a hit would cause them. Turn on Post FX to see it in the Scene view."));
#endif
}

void EditorSuite::DrawSkyboxSettingsUI()
{
#ifdef USE_IMGUI
	ImGui::TextColored(ImVec4(0.3f, 0.7f, 1.0f, 1.0f), Tr("Skybox / Environment Settings"));
	ImGui::Separator();

	const char* modeNames[] = { Tr("Gradient"), Tr("Solid Color"), Tr("Cubemap"), Tr("Procedural") };
	int currentMode = static_cast<int>(skybox_.GetMode());
	if (ImGui::Combo(TrId("Background Mode"), &currentMode, modeNames, 4)) {
		skybox_.SetMode(static_cast<SkyboxMode>(currentMode));
		if (skybox_.GetMode() == SkyboxMode::Cubemap) {
			if (!skybox_.LoadCubemap(skybox_.GetCubemapPath())) {
				LogMessage("[Skybox] Failed to load cubemap: " + skybox_.GetCubemapPath() + ". Falling back to Gradient mode.", 1);
				skybox_.SetMode(SkyboxMode::Gradient);
			}
		} else if (skybox_.GetMode() == SkyboxMode::Procedural) {
			SyncSunToTimeOfDay();
		}
		isSceneDirty_ = true;
		PushUndoSnapshot();
	}
	ImGui::SetItemTooltip("%s", Tr("Select sky background rendering mode: Gradient, Solid Color, Cubemap, or Procedural"));

	ImGui::Spacing();

	if (skybox_.GetMode() == SkyboxMode::Gradient) {
		Vector4 topCol = skybox_.GetTopColor();
		float topArr[3] = { topCol.x, topCol.y, topCol.z };
		if (ImGui::ColorEdit3(TrId("Top Color"), topArr)) {
			skybox_.SetTopColor({ topArr[0], topArr[1], topArr[2], topCol.w });
			isSceneDirty_ = true;
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) PushUndoSnapshot();
		ImGui::SetItemTooltip(Tr("Sky apex / zenith gradient color"));

		Vector4 horizCol = skybox_.GetHorizonColor();
		float horizArr[3] = { horizCol.x, horizCol.y, horizCol.z };
		if (ImGui::ColorEdit3(TrId("Horizon Color"), horizArr)) {
			skybox_.SetHorizonColor({ horizArr[0], horizArr[1], horizArr[2], horizCol.w });
			isSceneDirty_ = true;
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) PushUndoSnapshot();
		ImGui::SetItemTooltip(Tr("Sky horizon midpoint gradient color"));

		Vector4 botCol = skybox_.GetBottomColor();
		float botArr[3] = { botCol.x, botCol.y, botCol.z };
		if (ImGui::ColorEdit3(TrId("Ground Color"), botArr)) {
			skybox_.SetBottomColor({ botArr[0], botArr[1], botArr[2], botCol.w });
			isSceneDirty_ = true;
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) PushUndoSnapshot();
		ImGui::SetItemTooltip(Tr("Nadir / ground hemisphere gradient color"));
	} else if (skybox_.GetMode() == SkyboxMode::SolidColor) {
		Vector4 solidCol = skybox_.GetSolidColor();
		float solidArr[3] = { solidCol.x, solidCol.y, solidCol.z };
		if (ImGui::ColorEdit3(TrId("Solid Color"), solidArr)) {
			skybox_.SetSolidColor({ solidArr[0], solidArr[1], solidArr[2], solidCol.w });
			isSceneDirty_ = true;
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) PushUndoSnapshot();
		ImGui::SetItemTooltip(Tr("Uniform solid clear color for the viewport background"));
	} else if (skybox_.GetMode() == SkyboxMode::Cubemap) {
		if (availableCubemaps_.empty()) {
			RefreshAvailableCubemaps();
		}

		int currentIdx = -1;
		std::string currentPath = skybox_.GetCubemapPath();
		for (int i = 0; i < static_cast<int>(availableCubemaps_.size()); ++i) {
			if (availableCubemaps_[i] == currentPath) {
				currentIdx = i;
				break;
			}
		}

		const char* previewText = (currentIdx >= 0) ? availableCubemaps_[currentIdx].c_str() : "(Select Cubemap...)";
		if (ImGui::BeginCombo(TrId("Cubemap Asset"), previewText)) {
			for (int i = 0; i < static_cast<int>(availableCubemaps_.size()); ++i) {
				bool isSelected = (currentIdx == i);
				if (ImGui::Selectable(availableCubemaps_[i].c_str(), isSelected)) {
					currentPath = availableCubemaps_[i];
					skybox_.SetCubemapPath(currentPath);
					if (!skybox_.LoadCubemap(currentPath)) {
						LogMessage("[Skybox] Failed to load cubemap: " + currentPath + ". Falling back to Gradient mode.", 1);
						skybox_.SetMode(SkyboxMode::Gradient);
					}
					isSceneDirty_ = true;
					PushUndoSnapshot();
				}
				if (isSelected) ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip(Tr("Choose a cubemap DDS file detected in Resources or Assets"));

		ImGui::SameLine();
		if (ImGui::Button(TrId("Refresh"))) {
			RefreshAvailableCubemaps();
		}
		ImGui::SetItemTooltip(Tr("Rescan folders for .dds cubemap textures"));

		char pathBuf[256];
		strncpy_s(pathBuf, currentPath.c_str(), sizeof(pathBuf) - 1);
		if (ImGui::InputText(TrId("File Path"), pathBuf, sizeof(pathBuf))) {
			skybox_.SetCubemapPath(pathBuf);
			isSceneDirty_ = true;
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			if (!skybox_.LoadCubemap(pathBuf)) {
				LogMessage("[Skybox] Failed to load cubemap: " + std::string(pathBuf) + ". Falling back to Gradient mode.", 1);
				skybox_.SetMode(SkyboxMode::Gradient);
			}
			PushUndoSnapshot();
		}
		ImGui::SetItemTooltip(Tr("Manual file path to DDS cubemap (press Enter to apply)"));

		float rot = skybox_.GetRotation();
		if (ImGui::SliderFloat(TrId("Rotation (Y)"), &rot, 0.0f, 360.0f, "%.1f deg")) {
			skybox_.SetRotation(rot);
			isSceneDirty_ = true;
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) PushUndoSnapshot();
		ImGui::SetItemTooltip(Tr("Rotate cubemap around Y axis (in degrees)"));

		float exp = skybox_.GetExposure();
		if (ImGui::SliderFloat(TrId("Exposure"), &exp, 0.1f, 5.0f, "%.2f")) {
			skybox_.SetExposure(exp);
			isSceneDirty_ = true;
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) PushUndoSnapshot();
		ImGui::SetItemTooltip(Tr("Cubemap brightness and exposure multiplier"));

		ImGui::Spacing();
		if (skybox_.HasValidCubemap()) {
			ImGui::TextColored(ImVec4(0.2f, 0.8f, 0.3f, 1.0f), Tr("Status: Cubemap Active & Loaded"));
		} else {
			ImGui::TextColored(ImVec4(0.9f, 0.5f, 0.1f, 1.0f), Tr("Status: Fallback Gradient Active"));
		}
	} else if (skybox_.GetMode() == SkyboxMode::Procedural) {
		ProceduralSkySettings& p = skybox_.GetProcedural();
		bool pChanged = false;
		bool pCommit = false;
		if (ImGui::SliderFloat(TrId("Time of Day"), &p.timeOfDay, 0.0f, 24.0f, "%.2f h")) {
			p.timeOfDay = ProceduralSkyMath::WrapTimeOfDay(p.timeOfDay);
			SyncSunToTimeOfDay();
			pChanged = true;
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) pCommit = true;
		if (ImGui::Checkbox(TrId("Sun Follows Time"), &p.sunFollowsTime)) {
			SyncSunToTimeOfDay();
			pChanged = true;
			pCommit = true;
		}
		ImGui::SetItemTooltip("%s", Tr("Rotates the scene's first directional light to match Time of Day"));
		if (ImGui::SliderFloat(TrId("Latitude"), &p.latitude, -89.0f, 89.0f, "%.1f deg")) {
			SyncSunToTimeOfDay();
			pChanged = true;
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) pCommit = true;

		if (ImGui::DragFloat(TrId("Rayleigh Strength"), &p.rayleighStrength, 0.02f, 0.0f, 4.0f, "%.2f")) pChanged = true;
		if (ImGui::IsItemDeactivatedAfterEdit()) pCommit = true;
		if (ImGui::DragFloat(TrId("Mie Strength"), &p.mieStrength, 0.02f, 0.0f, 4.0f, "%.2f")) pChanged = true;
		if (ImGui::IsItemDeactivatedAfterEdit()) pCommit = true;
		if (ImGui::ColorEdit3(TrId("Ground Albedo"), &p.groundAlbedo.x)) pChanged = true;
		if (ImGui::IsItemDeactivatedAfterEdit()) pCommit = true;

		if (ImGui::DragFloat(TrId("Height Fog Density"), &p.heightFogDensity, 0.0005f, 0.0f, 0.5f, "%.4f")) pChanged = true;
		if (ImGui::IsItemDeactivatedAfterEdit()) pCommit = true;
		if (ImGui::DragFloat(TrId("Height Fog Falloff"), &p.heightFogFalloff, 0.01f, 0.0f, 5.0f, "%.3f")) pChanged = true;
		if (ImGui::IsItemDeactivatedAfterEdit()) pCommit = true;
		if (ImGui::DragFloat(TrId("Height Fog Start"), &p.heightFogStart, 0.5f, 0.0f, 200.0f, "%.1f m")) pChanged = true;
		if (ImGui::IsItemDeactivatedAfterEdit()) pCommit = true;

		if (ImGui::DragFloat(TrId("Stars Intensity"), &p.starsIntensity, 0.05f, 0.0f, 5.0f, "%.2f")) pChanged = true;
		if (ImGui::IsItemDeactivatedAfterEdit()) pCommit = true;
		if (ImGui::DragFloat(TrId("Moon Size"), &p.moonSize, 0.05f, 0.2f, 4.0f, "%.2f")) pChanged = true;
		if (ImGui::IsItemDeactivatedAfterEdit()) pCommit = true;
		if (ImGui::SliderFloat(TrId("Moon Phase"), &p.moonPhase, 0.0f, 1.0f, "%.2f")) pChanged = true;
		if (ImGui::IsItemDeactivatedAfterEdit()) pCommit = true;
		ImGui::SetItemTooltip("%s", Tr("0 = new moon, 0.5 = full moon, 1 = new moon"));

		char starBuf[260] = {};
		strncpy_s(starBuf, p.starTexturePath.c_str(), sizeof(starBuf) - 1);
		if (ImGui::InputText(TrId("Star Texture"), starBuf, sizeof(starBuf))) {
			p.starTexturePath = starBuf;
			pChanged = true;
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			skybox_.LoadStarTexture(starBuf);
			pCommit = true;
		}
		ImGui::SetItemTooltip("%s", Tr("Optional equirectangular star texture asset blended into the night sky"));

		float exp = skybox_.GetExposure();
		if (ImGui::SliderFloat(TrId("Exposure"), &exp, 0.1f, 5.0f, "%.2f")) {
			skybox_.SetExposure(exp);
			pChanged = true;
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) pCommit = true;

		if (pChanged) isSceneDirty_ = true;
		if (pCommit) PushUndoSnapshot();
	}
#endif
}

