#include "EditorSuiteInternal.h"
#include "PhysicsComponents.h"

float EditorSuite::SnapValue(float value, float step)
{
	if (!(step > 1e-6f)) return value;
	return std::round(value / step) * step;
}

float EditorSuite::ProjectGizmoDrag(const ImVec2& mouseDelta, const ImVec2& screenAxisFromOrigin, float probeMeters)
{
	const float lenSq = screenAxisFromOrigin.x * screenAxisFromOrigin.x + screenAxisFromOrigin.y * screenAxisFromOrigin.y;
	if (lenSq < 1e-3f || !(probeMeters > 1e-6f)) {
		return (mouseDelta.x - mouseDelta.y) * 0.03f;
	}
	// Pixels along the axis / pixels per probe. An axis pointing at the camera is only a few pixels long:
	// count it as at least 20 px, or each pixel of mouse movement would be metres.
	const float length = std::sqrt(lenSq);
	const float along = (mouseDelta.x * screenAxisFromOrigin.x + mouseDelta.y * screenAxisFromOrigin.y) / length;
	return along / (std::max)(length, 20.0f) * probeMeters;
}

float EditorSuite::GizmoSweepAngle(const ImVec2& center, const ImVec2& from, const ImVec2& to)
{
	const float ax = from.x - center.x, ay = center.y - from.y; // y up, so counter-clockwise on screen is positive
	const float bx = to.x - center.x, by = center.y - to.y;
	if ((ax == 0.0f && ay == 0.0f) || (bx == 0.0f && by == 0.0f)) return 0.0f;
	return std::atan2(ax * by - ay * bx, ax * bx + ay * by); // signed angle between them, -pi..pi
}

Quaternion EditorSuite::RotateAboutAxis(const Quaternion& start, const Vector3& axis, float angle)
{
	return Quaternion::Normalize(Quaternion::Multiply(Quaternion::FromAxisAngle(axis, angle), start));
}

float EditorSuite::GizmoTurnAngle(const Vector3& center, const Vector3& worldAxis, bool snap) const
{
	// Left-handed space: looking along the axis (it points away from the camera), a counter-clockwise sweep is a positive turn
	const Vector3 toCamera = editorCamera_.translation - center;
	const float facing = (worldAxis.x * toCamera.x + worldAxis.y * toCamera.y + worldAxis.z * toCamera.z) >= 0.0f ? -1.0f : 1.0f;
	float angle = gizmoRotateSweep_ * facing;
	if (snap) angle = SnapValue(angle, gizmoRotateSnapDeg_ * (3.1415926535f / 180.0f));
	return angle;
}

void EditorSuite::GetGizmoAxes(const GameObject& obj, Vector3& outAxisX, Vector3& outAxisY, Vector3& outAxisZ) const
{
	if (!gizmoLocalSpace_ && currentGizmo_ != GizmoType::Scale && currentGizmo_ != GizmoType::Bounds) {
		outAxisX = { 1.0f, 0.0f, 0.0f };
		outAxisY = { 0.0f, 1.0f, 0.0f };
		outAxisZ = { 0.0f, 0.0f, 1.0f };
		return;
	}
	auto normOr = [](Vector3 v, const Vector3& fallback) {
		const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
		return len > 1e-4f ? Vector3{ v.x / len, v.y / len, v.z / len } : fallback;
	};
	outAxisX = normOr(TransformUtil::TransformDirection({ 1.0f, 0.0f, 0.0f }, obj.worldMatrix), { 1.0f, 0.0f, 0.0f });
	outAxisY = normOr(TransformUtil::TransformDirection({ 0.0f, 1.0f, 0.0f }, obj.worldMatrix), { 0.0f, 1.0f, 0.0f });
	outAxisZ = normOr(TransformUtil::TransformDirection({ 0.0f, 0.0f, 1.0f }, obj.worldMatrix), { 0.0f, 0.0f, 1.0f });
}

bool EditorSuite::FocusSelectedObject()
{
	const std::vector<uint32_t> ids = SelectedIds();
	if (ids.empty()) return false;

	UpdateWorldMatrices();
	Vector3 minB{ 1e30f, 1e30f, 1e30f };
	Vector3 maxB{ -1e30f, -1e30f, -1e30f };
	int count = 0;

	for (uint32_t id : ids) {
		const GameObject* obj = FindGameObjectById(id, false);
		if (!obj) continue;
		Vector3 wPos{};
		Quaternion wRot = Quaternion::Identity();
		Vector3 wScale{};
		GetWorldTRS(*obj, wPos, wRot, wScale);
		const Vector3 half = {
			(std::max)(std::abs(wScale.x) * 0.5f, 0.5f),
			(std::max)(std::abs(wScale.y) * 0.5f, 0.5f),
			(std::max)(std::abs(wScale.z) * 0.5f, 0.5f)
		};
		minB.x = (std::min)(minB.x, wPos.x - half.x);
		minB.y = (std::min)(minB.y, wPos.y - half.y);
		minB.z = (std::min)(minB.z, wPos.z - half.z);
		maxB.x = (std::max)(maxB.x, wPos.x + half.x);
		maxB.y = (std::max)(maxB.y, wPos.y + half.y);
		maxB.z = (std::max)(maxB.z, wPos.z + half.z);
		++count;
	}
	if (count == 0) return false;

	const Vector3 center = {
		(minB.x + maxB.x) * 0.5f,
		(minB.y + maxB.y) * 0.5f,
		(minB.z + maxB.z) * 0.5f
	};
	const Vector3 ext = {
		(maxB.x - minB.x) * 0.5f,
		(maxB.y - minB.y) * 0.5f,
		(maxB.z - minB.z) * 0.5f
	};
	const float radius = (std::max)(std::sqrt(ext.x * ext.x + ext.y * ext.y + ext.z * ext.z), 1.0f);
	const float distance = (std::clamp)(radius * 2.6f, 3.0f, 250.0f);

	const Matrix4x4 camWorld = Mathematics::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, editorCamera_.rotation, { 0.0f, 0.0f, 0.0f });
	const Vector3 forward = { camWorld.m[2][0], camWorld.m[2][1], camWorld.m[2][2] };
	editorCamera_.translation = center - forward * distance;
	editorCamera_.Update();
	return true;
}

bool EditorSuite::WorldToScreen(const Vector3& worldPos, const Camera& cam, const ImVec2& vpPos, const ImVec2& vpSize, ImVec2& outScreenPos, float& outDepth)
{
	const Matrix4x4& vp = cam.GetViewProjectionMatrix();
	Vector4 clip = {
		worldPos.x * vp.m[0][0] + worldPos.y * vp.m[1][0] + worldPos.z * vp.m[2][0] + vp.m[3][0],
		worldPos.x * vp.m[0][1] + worldPos.y * vp.m[1][1] + worldPos.z * vp.m[2][1] + vp.m[3][1],
		worldPos.x * vp.m[0][2] + worldPos.y * vp.m[1][2] + worldPos.z * vp.m[2][2] + vp.m[3][2],
		worldPos.x * vp.m[0][3] + worldPos.y * vp.m[1][3] + worldPos.z * vp.m[2][3] + vp.m[3][3]
	};

	if (clip.w <= 0.01f) {
		return false;
	}

	float invW = 1.0f / clip.w;
	float ndcX = clip.x * invW;
	float ndcY = clip.y * invW;

	outScreenPos.x = vpPos.x + (ndcX * 0.5f + 0.5f) * vpSize.x;
	outScreenPos.y = vpPos.y + (-ndcY * 0.5f + 0.5f) * vpSize.y;
	outDepth = clip.w;
	return true;
}

void EditorSuite::DrawSceneViewOverlays(const ImVec2& vpPos, const ImVec2& vpSize)
{
#ifdef USE_IMGUI
	// The ground grid is rendered in 3D with depth testing (see RenderViewports), not as an overlay
	if (showWireframe_ || isEditingColliderBounds_ || (showGizmos_ && selectedObjectIndex_ >= 0)) DrawColliderWireframes(vpPos, vpSize);
	if (showSkeletonOverlay_) DrawSkeletonOverlay(vpPos, vpSize);
	if (showNavMeshOverlay_) DrawNavMeshOverlay(vpPos, vpSize);

	if (selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size())) {
		const auto& sel = gameObjects_[selectedObjectIndex_];
		if (sel.type == GameObjectType::Camera || sel.hasCamera) {
			DrawCameraFrustum(vpPos, vpSize, sel);
		} else if (sel.type == GameObjectType::DirectionalLight || sel.type == GameObjectType::PointLight || sel.type == GameObjectType::SpotLight || sel.hasLight) {
			DrawLightGizmo(vpPos, vpSize, sel);
		}
		if (showGizmos_) DrawParticleShapeGizmo(vpPos, vpSize, sel);
	}

	if (showGizmos_ && !terrainSculpt_.active && selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size())) {
		DrawTransformGizmo(vpPos, vpSize);
	}

	DrawFloatingToolStrip(vpPos, vpSize);
	DrawOrientationCompass(vpPos, vpSize);
	DrawFloatingBottomBar(vpPos, vpSize);
#endif
}

void EditorSuite::DrawFloatingToolStrip(const ImVec2& vpPos, const ImVec2& vpSize)
{
#ifdef USE_IMGUI
	(void)vpSize;
	// Top-left pill: the gizmo tools, then Local/World, Snap (+ its steps) and Post FX
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const ImVec2 stripPos = ImVec2(vpPos.x + 12.0f, vpPos.y + 12.0f);
	constexpr float btnW = 28.0f;
	constexpr float btnH = 24.0f;
	constexpr float gap = 2.0f;
	constexpr float groupGap = 8.0f;
	constexpr int kTools = 6;
	constexpr int kToggles = 4; // Local/World, Snap, Snap steps, Post FX
	const float width = 8.0f + kTools * (btnW + gap) + groupGap + kToggles * (btnW + gap) - gap;
	drawList->AddRectFilled(stripPos, ImVec2(stripPos.x + width, stripPos.y + btnH + 8.0f), IM_COL32(28, 28, 30, 220), 12.0f);

	const char* toolLabels[kTools] = { ICON_MD_PAN_TOOL, ICON_MD_OPEN_WITH, ICON_MD_ROTATE_RIGHT, ICON_MD_OPEN_IN_FULL, ICON_MD_CROP_SQUARE, ICON_MD_BORDER_OUTER };
	const char* toolTips[kTools] = {
		Tr("Hand / Pan Tool (Q)"),
		Tr("Move / Translate Gizmo (W)"),
		Tr("Rotate Gizmo (E)"),
		Tr("Scale Gizmo (R)"),
		Tr("Rect / Bounds Transform Tool (T)"),
		Tr("Edit Box Collider Bounds (C)")
	};
	const GizmoType toolTypes[kTools] = { GizmoType::Hand, GizmoType::Move, GizmoType::Rotate, GizmoType::Scale, GizmoType::Bounds, GizmoType::Collider };
	const auto button = [&](int slot, float x, const char* icon, bool active, const char* tip) {
		const ImVec2 bMin = ImVec2(x, stripPos.y + 4.0f);
		const ImVec2 bMax = ImVec2(bMin.x + btnW, bMin.y + btnH);
		ImGui::SetCursorScreenPos(bMin);
		const bool clicked = ImGui::InvisibleButton(std::format("##ToolStripBtn{}", slot).c_str(), ImVec2(btnW, btnH));
		const ImU32 col = active ? ImGui::GetColorU32(ImGuiCol_CheckMark) : (ImGui::IsItemHovered() ? IM_COL32(62, 62, 66, 255) : IM_COL32(45, 45, 48, 255));
		drawList->AddRectFilled(bMin, bMax, col, 8.0f);
		const ImVec2 textSize = ImGui::CalcTextSize(icon);
		drawList->AddText(ImVec2(bMin.x + (btnW - textSize.x) * 0.5f, bMin.y + (btnH - textSize.y) * 0.5f), IM_COL32(240, 240, 240, 255), icon);
		ImGui::SetItemTooltip("%s", tip);
		return clicked;
	};
	float x = stripPos.x + 4.0f;
	for (int t = 0; t < kTools; ++t, x += btnW + gap) {
		const bool active = currentGizmo_ == toolTypes[t] || (t == 5 && isEditingColliderBounds_);
		if (!button(t, x, toolLabels[t], active, toolTips[t])) continue;
		if (t == 5) isEditingColliderBounds_ = !isEditingColliderBounds_;
		else currentGizmo_ = toolTypes[t];
	}
	x += groupGap - gap;
	if (button(6, x, gizmoLocalSpace_ ? ICON_MD_3D_ROTATION : ICON_MD_PUBLIC, false,
		gizmoLocalSpace_ ? Tr("Gizmo axes: Local (the object's own). Click for World.") : Tr("Gizmo axes: World. Click for Local (the object's own)."))) {
		gizmoLocalSpace_ = !gizmoLocalSpace_;
	}
	x += btnW + gap;
	if (button(7, x, ICON_MD_GRID_ON, gizmoSnapEnabled_, Tr("Snap Move/Rotate/Scale increments (or hold Ctrl while dragging)"))) gizmoSnapEnabled_ = !gizmoSnapEnabled_;
	x += btnW + gap;
	if (button(8, x, ICON_MD_ARROW_DROP_DOWN, false, Tr("Snap steps"))) ImGui::OpenPopup("##SnapSteps");
	x += btnW + gap;
	if (button(9, x, ICON_MD_AUTO_AWESOME, scenePostPreview_, Tr("Preview the game's post-processing (bloom, grading, screen effects) in the Scene view"))) {
		scenePostPreview_ = !scenePostPreview_;
		Localization::SetEditorSettingBool("scenePostPreview", scenePostPreview_);
	}
	// Debug view mode combo (Edit only, not saved)
	if (sceneState_ == EditorSceneState::Edit) {
		static constexpr const char* kViewModeNames[] = {
			"Lit", "Albedo", "Normals", "Roughness", "Depth", "Ambient", "Unlit"
		};
		static_assert(std::size(kViewModeNames) == static_cast<size_t>(SceneGbuffer::ViewMode::Count));
		const float comboW = 104.0f;
		const ImVec2 pillMin(stripPos.x + width + 8.0f, stripPos.y);
		const ImVec2 pillMax(pillMin.x + comboW + 8.0f, stripPos.y + btnH + 8.0f);
		drawList->AddRectFilled(pillMin, pillMax, IM_COL32(28, 28, 30, 220), 12.0f);
		ImGui::SetCursorScreenPos(ImVec2(pillMin.x + 4.0f, pillMin.y + 4.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, 3.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
		ImGui::SetNextItemWidth(comboW);
		const int current = std::clamp(static_cast<int>(sceneViewMode_), 0, static_cast<int>(SceneGbuffer::ViewMode::Count) - 1);
		if (ImGui::BeginCombo("##SceneViewMode", Tr(kViewModeNames[current]))) {
			for (int i = 0; i < static_cast<int>(SceneGbuffer::ViewMode::Count); ++i) {
				const bool selected = (i == current);
				if (ImGui::Selectable(Tr(kViewModeNames[i]), selected)) {
					sceneViewMode_ = static_cast<SceneGbuffer::ViewMode>(i);
				}
				if (selected) ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("%s", Tr("Scene View Mode (Edit only, not saved)"));
		ImGui::PopStyleVar(2);
	}
	if (ImGui::BeginPopup("##SnapSteps")) {
		ImGui::Checkbox(TrId("Snap"), &gizmoSnapEnabled_);
		ImGui::SetNextItemWidth(120.0f);
		ImGui::DragFloat(TrId("Move Step"), &gizmoMoveSnap_, 0.01f, 0.01f, 100.0f, "%.2f m");
		ImGui::SetNextItemWidth(120.0f);
		ImGui::DragFloat(TrId("Rotate Step"), &gizmoRotateSnapDeg_, 0.5f, 1.0f, 180.0f, "%.1f deg");
		ImGui::SetNextItemWidth(120.0f);
		ImGui::DragFloat(TrId("Scale Step"), &gizmoScaleSnap_, 0.01f, 0.01f, 10.0f, "%.2f");
		ImGui::TextDisabled("%s", Tr("Hold Ctrl while dragging to snap once."));
		ImGui::EndPopup();
	}
#endif
}

ImVec2 EditorSuite::OrientationWidgetCenter(const ImVec2& vpPos, const ImVec2& vpSize)
{
	return ImVec2(vpPos.x + vpSize.x - 50.0f, vpPos.y + 50.0f);
}

void EditorSuite::DrawOrientationCompass(const ImVec2& vpPos, const ImVec2& vpSize)
{
#ifdef USE_IMGUI
	// Top-right: the world axes as the camera sees them. Click an axis to look from that side, the middle for
	// an angled view; scroll over it to change the fly speed.
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const ImVec2 center = OrientationWidgetCenter(vpPos, vpSize);
	constexpr float kRadius = 36.0f;
	constexpr float kArm = 24.0f;
	const Matrix4x4 camWorld = Mathematics::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, editorCamera_.rotation, { 0.0f, 0.0f, 0.0f });
	const Vector3 right = { camWorld.m[0][0], camWorld.m[0][1], camWorld.m[0][2] };
	const Vector3 up = { camWorld.m[1][0], camWorld.m[1][1], camWorld.m[1][2] };
	const Vector3 forward = { camWorld.m[2][0], camWorld.m[2][1], camWorld.m[2][2] };
	const auto dot = [](const Vector3& a, const Vector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };

	ImGui::SetCursorScreenPos(ImVec2(center.x - kRadius, center.y - kRadius));
	const bool clicked = ImGui::InvisibleButton("##ViewAxes", ImVec2(kRadius * 2.0f, kRadius * 2.0f));
	const bool hovered = ImGui::IsItemHovered();
	drawList->AddCircleFilled(center, kRadius, hovered ? IM_COL32(40, 40, 44, 225) : IM_COL32(28, 28, 30, 200), 32);

	struct End { Vector3 dir; ImU32 colour; const char* label; ScenePicking::ViewSide side; const char* tip; };
	const End ends[6] = {
		{ { 1.0f, 0.0f, 0.0f }, IM_COL32(225, 70, 70, 255), "X", ScenePicking::ViewSide::Right, Tr("View from +X (right)") },
		{ { -1.0f, 0.0f, 0.0f }, IM_COL32(225, 70, 70, 255), nullptr, ScenePicking::ViewSide::Left, Tr("View from -X (left)") },
		{ { 0.0f, 1.0f, 0.0f }, IM_COL32(110, 200, 70, 255), "Y", ScenePicking::ViewSide::Top, Tr("View from +Y (top)") },
		{ { 0.0f, -1.0f, 0.0f }, IM_COL32(110, 200, 70, 255), nullptr, ScenePicking::ViewSide::Bottom, Tr("View from -Y (bottom)") },
		{ { 0.0f, 0.0f, 1.0f }, IM_COL32(70, 130, 240, 255), "Z", ScenePicking::ViewSide::Back, Tr("View from +Z (back)") },
		{ { 0.0f, 0.0f, -1.0f }, IM_COL32(70, 130, 240, 255), nullptr, ScenePicking::ViewSide::Front, Tr("View from -Z (front)") },
	};
	// Far ends first, so the ones toward the viewer are drawn on top
	int order[6] = { 0, 1, 2, 3, 4, 5 };
	std::sort(order, order + 6, [&](int a, int b) { return dot(ends[a].dir, forward) > dot(ends[b].dir, forward); });
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	int hoveredEnd = -1;
	ImVec2 tips[6];
	for (int i = 0; i < 6; ++i) {
		tips[i] = ImVec2(center.x + dot(ends[i].dir, right) * kArm, center.y - dot(ends[i].dir, up) * kArm);
		const float dx = mouse.x - tips[i].x;
		const float dy = mouse.y - tips[i].y;
		if (hovered && dx * dx + dy * dy < 81.0f && (hoveredEnd < 0 || dot(ends[i].dir, forward) < dot(ends[hoveredEnd].dir, forward))) hoveredEnd = i;
	}
	for (const int i : order) {
		const End& e = ends[i];
		const float size = i == hoveredEnd ? 9.0f : 7.0f;
		if (e.label) {
			drawList->AddLine(center, tips[i], e.colour, 2.0f);
			drawList->AddCircleFilled(tips[i], size, e.colour, 16);
			const ImVec2 textSize = ImGui::CalcTextSize(e.label);
			drawList->AddText(ImVec2(tips[i].x - textSize.x * 0.5f, tips[i].y - textSize.y * 0.5f), IM_COL32(20, 20, 20, 255), e.label);
		} else {
			drawList->AddCircleFilled(tips[i], size - 1.0f, IM_COL32(28, 28, 30, 230), 16);
			drawList->AddCircle(tips[i], size - 1.0f, e.colour, 16, 1.5f);
		}
	}
	const float cx = mouse.x - center.x;
	const float cy = mouse.y - center.y;
	const bool overMiddle = hovered && hoveredEnd < 0 && cx * cx + cy * cy < 64.0f;
	drawList->AddCircleFilled(center, overMiddle ? 5.0f : 3.5f, IM_COL32(220, 220, 220, 255), 12);
	if (hoveredEnd >= 0) ImGui::SetTooltip("%s", ends[hoveredEnd].tip);
	else if (overMiddle) ImGui::SetTooltip("%s", Tr("Angled view (from above, 45 degrees round)"));
	else if (hovered) ImGui::SetTooltip("%s", Tr("Click an axis to look from that side. Scroll to change the camera speed."));
	if (clicked && hoveredEnd >= 0) SetSceneViewSide(ends[hoveredEnd].side);
	else if (clicked && overMiddle) SetSceneViewSide(ScenePicking::ViewSide::Iso);
	if (hovered && ImGui::GetIO().MouseWheel != 0.0f) {
		sceneCameraSpeed_ = std::clamp(sceneCameraSpeed_ * std::pow(1.25f, ImGui::GetIO().MouseWheel), 0.5f, 200.0f);
	}
	const std::string speed = std::format("{} {:.1f} m/s", ICON_MD_VIDEOCAM, sceneCameraSpeed_);
	const ImVec2 speedSize = ImGui::CalcTextSize(speed.c_str());
	drawList->AddText(ImVec2(center.x - speedSize.x * 0.5f, center.y + kRadius + 4.0f), IM_COL32(200, 200, 200, 220), speed.c_str());
#endif
}

void EditorSuite::DrawFloatingBottomBar(const ImVec2& vpPos, const ImVec2& vpSize)
{
#ifdef USE_IMGUI
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const float barH = ImGui::GetFontSize() + 10.0f;
	ImVec2 barPos = ImVec2(vpPos.x + 12.0f, vpPos.y + vpSize.y - barH - 10.0f);

	// Draw the widgets first (channel 1), then size the background (channel 0) to fit them
	drawList->ChannelsSplit(2);
	drawList->ChannelsSetCurrent(1);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2.0f, 2.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f, 4.0f));
	ImGui::SetCursorScreenPos(ImVec2(barPos.x + 8.0f, barPos.y + 3.0f));
	ImGui::BeginGroup();
	ImGui::Checkbox(TrId("Grid"), &showGrid_);
	ImGui::SetItemTooltip(Tr("Toggle 3D ground plane grid"));
	ImGui::SameLine();
	ImGui::Checkbox(TrId("Gizmos"), &showGizmos_);
	ImGui::SetItemTooltip(Tr("Toggle 3D transform gizmos"));
	ImGui::SameLine();
	ImGui::Checkbox(TrId("Wire"), &showWireframe_);
	ImGui::SetItemTooltip(Tr("Toggle collider wireframe rendering"));
	ImGui::SameLine();
	ImGui::Checkbox(TrId("Bones"), &showSkeletonOverlay_);
	ImGui::SetItemTooltip("%s", Tr("Show the skeleton of the selected animated object"));
	ImGui::SameLine();
	ImGui::Checkbox(TrId("Nav"), &showNavMeshOverlay_);
	ImGui::SetItemTooltip("%s", Tr("Show the navigation mesh FindPath walks on (blue). It is made from Static colliders and follows the level by itself."));
	ImGui::SameLine();
	ImGui::Checkbox(TrId("Light"), &enableLighting_);
	ImGui::SetItemTooltip(Tr("Toggle viewport scene lighting"));
	ImGui::SameLine();
	ImGui::Checkbox(TrId("Cull"), &enableFrustumCulling_);
	ImGui::SetItemTooltip(Tr("Toggle view frustum AABB culling"));
	ImGui::SameLine();
	ImGui::TextDisabled(Tr("Visible %d  Culled %d"), lastVisibleObjects_, lastCulledObjects_);
	if (showNavMeshOverlay_ && navMeshValid_) {
		ImGui::SameLine();
		if (navOpenField_) {
			ImGui::TextDisabled("%s", Tr("Navmesh: no Static colliders"));
		} else if (navMesh_.IsEmpty()) {
			ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1.0f), "%s", Tr("Navmesh: nothing walkable"));
			ImGui::SetItemTooltip("%s", Tr("Mark floors as Static and give them a collider. Floors must be wider than the agent and no steeper than 45 degrees."));
		} else {
			ImGui::TextDisabled(Tr("Navmesh: %d polygons"), navMesh_.PolygonCount());
		}
	}
	ImGui::EndGroup();
	ImGui::PopStyleVar(2);

	drawList->ChannelsSetCurrent(0);
	const float barRight = ImGui::GetItemRectMax().x + 8.0f;
	drawList->AddRectFilled(barPos, ImVec2(barRight, barPos.y + barH), IM_COL32(20, 20, 22, 215), 5.0f);
	drawList->ChannelsMerge();
#endif
}

void EditorSuite::DrawTransformGizmo(const ImVec2& vpPos, const ImVec2& vpSize)
{
#ifdef USE_IMGUI
	if (selectedObjectIndex_ < 0 || selectedObjectIndex_ >= static_cast<int>(gameObjects_.size())) return;
	auto& sel = gameObjects_[selectedObjectIndex_];
	// Whatever this function does to the primary, the rest of the selection follows when it returns
	struct FollowPrimary {
		EditorSuite& suite;
		uint32_t id;
		Vector3 before;
		Vector3 rotationBefore;
		Vector3 scaleBefore;
		~FollowPrimary() {
			const GameObject* primary = suite.FindGameObjectById(id, false);
			if (!primary) return;
			const auto ratio = [](float now, float was) { return was != 0.0f ? now / was : 1.0f; };
			suite.RotateScaleExtraSelection(primary->rotation - rotationBefore,
				{ ratio(primary->scale.x, scaleBefore.x), ratio(primary->scale.y, scaleBefore.y), ratio(primary->scale.z, scaleBefore.z) });
			const Vector3 local = primary->translation - before;
			const GameObject* parent = primary->parentId >= 0 ? suite.FindGameObjectById(static_cast<uint32_t>(primary->parentId), false) : nullptr;
			suite.MoveExtraSelection(parent ? TransformUtil::TransformDirection(local, parent->worldMatrix) : local);
		}
	} follow{ *this, sel.id, sel.translation, sel.rotation, sel.scale };

	ImVec2 originScreen; float originDepth;
	Vector3 selWorldPos{};
	{
		Quaternion selWorldRot = Quaternion::Identity();
		Vector3 selWorldScale{};
		GetWorldTRS(sel, selWorldPos, selWorldRot, selWorldScale);
	}
	if (!WorldToScreen(selWorldPos, editorCamera_, vpPos, vpSize, originScreen, originDepth)) return;

	ImDrawList* drawList = ImGui::GetWindowDrawList();
	float axisLength = 55.0f;

	Vector3 axisX{}, axisY{}, axisZ{};
	GetGizmoAxes(sel, axisX, axisY, axisZ);

	Vector3 xTarget = selWorldPos + axisX;
	Vector3 yTarget = selWorldPos + axisY;
	Vector3 zTarget = selWorldPos + axisZ;

	ImVec2 xScreen, yScreen, zScreen; float xd, yd, zd;
	if (!WorldToScreen(xTarget, editorCamera_, vpPos, vpSize, xScreen, xd)) return;
	if (!WorldToScreen(yTarget, editorCamera_, vpPos, vpSize, yScreen, yd)) return;
	if (!WorldToScreen(zTarget, editorCamera_, vpPos, vpSize, zScreen, zd)) return;

	const ImVec2 rawDirX = ImVec2(xScreen.x - originScreen.x, xScreen.y - originScreen.y);
	const ImVec2 rawDirY = ImVec2(yScreen.x - originScreen.x, yScreen.y - originScreen.y);
	const ImVec2 rawDirZ = ImVec2(zScreen.x - originScreen.x, zScreen.y - originScreen.y);

	ImVec2 dirX = rawDirX;
	ImVec2 dirY = rawDirY;
	ImVec2 dirZ = rawDirZ;

	float lenX = std::sqrt(dirX.x * dirX.x + dirX.y * dirX.y);
	float lenY = std::sqrt(dirY.x * dirY.x + dirY.y * dirY.y);
	float lenZ = std::sqrt(dirZ.x * dirZ.x + dirZ.y * dirZ.y);

	if (lenX > 0.01f) { dirX.x = dirX.x / lenX * axisLength; dirX.y = dirX.y / lenX * axisLength; }
	if (lenY > 0.01f) { dirY.x = dirY.x / lenY * axisLength; dirY.y = dirY.y / lenY * axisLength; }
	if (lenZ > 0.01f) { dirZ.x = dirZ.x / lenZ * axisLength; dirZ.y = dirZ.y / lenZ * axisLength; }

	ImVec2 tipX = ImVec2(originScreen.x + dirX.x, originScreen.y + dirX.y);
	ImVec2 tipY = ImVec2(originScreen.x + dirY.x, originScreen.y + dirY.y);
	ImVec2 tipZ = ImVec2(originScreen.x + dirZ.x, originScreen.y + dirZ.y);

	ImGuiIO& io = ImGui::GetIO();
	ImVec2 mousePos = io.MousePos;

	// Rotate: one ring per axis, in the plane that axis is normal to (like Blender); the grabbed ring turns the object
	const bool rotateMode = currentGizmo_ == GizmoType::Rotate;
	std::vector<ImVec2> rings[3];
	if (rotateMode) {
		const float radius = axisLength / (std::max)({ lenX, lenY, lenZ, 1.0f }); // about axisLength pixels on screen
		const Vector3 planes[3][2] = { { axisY, axisZ }, { axisZ, axisX }, { axisX, axisY } };
		for (int a = 0; a < 3; ++a) {
			for (int i = 0; i <= 64; ++i) {
				const float t = 6.2831853f * static_cast<float>(i) / 64.0f;
				const Vector3 p = selWorldPos + planes[a][0] * (std::cos(t) * radius) + planes[a][1] * (std::sin(t) * radius);
				ImVec2 screen{};
				float depth = 0.0f;
				if (WorldToScreen(p, editorCamera_, vpPos, vpSize, screen, depth)) rings[a].push_back(screen);
			}
		}
	}

	auto DistToSegment = [](const ImVec2& p, const ImVec2& a, const ImVec2& b) -> float {
		float l2 = (b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y);
		if (l2 < 0.001f) return std::sqrt((p.x - a.x) * (p.x - a.x) + (p.y - a.y) * (p.y - a.y));
		float t = std::clamp(((p.x - a.x) * (b.x - a.x) + (p.y - a.y) * (b.y - a.y)) / l2, 0.0f, 1.0f);
		ImVec2 proj = ImVec2(a.x + t * (b.x - a.x), a.y + t * (b.y - a.y));
		return std::sqrt((p.x - proj.x) * (p.x - proj.x) + (p.y - proj.y) * (p.y - proj.y));
	};

	if (!isDraggingGizmo_) {
		activeGizmoAxis_ = GizmoAxis::None;
		if (rotateMode) {
			float nearest = 7.0f;
			for (int a = 0; a < 3; ++a) {
				for (size_t i = 1; i < rings[a].size(); ++i) {
					const float d = DistToSegment(mousePos, rings[a][i - 1], rings[a][i]);
					if (d < nearest) {
						nearest = d;
						activeGizmoAxis_ = a == 0 ? GizmoAxis::X : a == 1 ? GizmoAxis::Y : GizmoAxis::Z;
					}
				}
			}
		} else if (DistToSegment(mousePos, originScreen, tipX) < 8.0f) activeGizmoAxis_ = GizmoAxis::X;
		else if (DistToSegment(mousePos, originScreen, tipY) < 8.0f) activeGizmoAxis_ = GizmoAxis::Y;
		else if (DistToSegment(mousePos, originScreen, tipZ) < 8.0f) activeGizmoAxis_ = GizmoAxis::Z;

		if (activeGizmoAxis_ != GizmoAxis::None && io.MouseClicked[0]) {
			isDraggingGizmo_ = true;
			gizmoDragStartMouse_ = mousePos;
			// Fixed for the whole drag: measured again as the object moves, a shrinking axis would make it run away
			gizmoDragStartAxis_ = (activeGizmoAxis_ == GizmoAxis::X) ? rawDirX : (activeGizmoAxis_ == GizmoAxis::Y) ? rawDirY : rawDirZ;
			gizmoStartTranslation_ = sel.translation;
			gizmoStartRotation_ = sel.rotation;
			gizmoStartRotationQuat_ = sel.rotationQuat;
			gizmoRotatePrevMouse_ = mousePos;
			gizmoRotateSweep_ = 0.0f;
			gizmoStartScale_ = sel.scale;
		}
	} else {
		if (io.MouseDown[0]) {
			const ImVec2 mouseDelta = ImVec2(mousePos.x - gizmoDragStartMouse_.x, mousePos.y - gizmoDragStartMouse_.y);
			const ImVec2 activeRawDir = gizmoDragStartAxis_;
			const Vector3 activeWorldAxis = (activeGizmoAxis_ == GizmoAxis::X) ? axisX
				: (activeGizmoAxis_ == GizmoAxis::Y) ? axisY : axisZ;
			const bool snap = gizmoSnapEnabled_ || io.KeyCtrl;

			if (currentGizmo_ == GizmoType::Move) {
				float moveMeters = ProjectGizmoDrag(mouseDelta, activeRawDir, 1.0f);
				if (snap) moveMeters = SnapValue(moveMeters, gizmoMoveSnap_);
				const Vector3 worldDelta = activeWorldAxis * moveMeters;

				if (sel.parentId == -1) {
					sel.translation = gizmoStartTranslation_ + worldDelta;
				} else {
					Matrix4x4 parentWorld = Mathematics::MakeIdentity4x4();
					if (const GameObject* parentObj = FindGameObjectById(static_cast<uint32_t>(sel.parentId), false)) {
						parentWorld = parentObj->worldMatrix;
					}
					const Vector3 localDelta = TransformUtil::TransformDirection(worldDelta, Mathematics::Inverse(parentWorld));
					sel.translation = gizmoStartTranslation_ + localDelta;
				}
			} else if (currentGizmo_ == GizmoType::Rotate) {
				// The angle swept around the centre, added up frame by frame so turns past 180 degrees keep going
				gizmoRotateSweep_ += GizmoSweepAngle(originScreen, gizmoRotatePrevMouse_, mousePos);
				gizmoRotatePrevMouse_ = mousePos;
				const float angleRad = GizmoTurnAngle(selWorldPos, activeWorldAxis, snap);
				Vector3 axis = activeWorldAxis;
				if (sel.parentId != -1) {
					if (const GameObject* parentObj = FindGameObjectById(static_cast<uint32_t>(sel.parentId), false)) {
						axis = TransformUtil::TransformDirection(axis, Mathematics::Inverse(parentObj->worldMatrix));
					}
				}
				sel.rotationQuat = RotateAboutAxis(gizmoStartRotationQuat_, axis, angleRad);
				sel.rotation = sel.rotationQuat.ToEuler();
			} else if (currentGizmo_ == GizmoType::Scale || currentGizmo_ == GizmoType::Bounds) {
				float delta = ProjectGizmoDrag(mouseDelta, activeRawDir, 1.0f);
				if (snap) delta = SnapValue(delta, gizmoScaleSnap_);
				if (activeGizmoAxis_ == GizmoAxis::X) sel.scale.x = (std::max)(0.01f, gizmoStartScale_.x + delta);
				else if (activeGizmoAxis_ == GizmoAxis::Y) sel.scale.y = (std::max)(0.01f, gizmoStartScale_.y + delta);
				else if (activeGizmoAxis_ == GizmoAxis::Z) sel.scale.z = (std::max)(0.01f, gizmoStartScale_.z + delta);
			}
			isSceneDirty_ = true;
		} else {
			// Gizmo drag ended: push snapshot and mark scene dirty
			isDraggingGizmo_ = false;
			activeGizmoAxis_ = GizmoAxis::None;
			isSceneDirty_ = true;
			PushUndoSnapshot();
		}
	}

	if (rotateMode) {
		const ImU32 ringColors[3] = { IM_COL32(230, 50, 50, 255), IM_COL32(50, 220, 60, 255), IM_COL32(50, 110, 240, 255) };
		const GizmoAxis ringAxes[3] = { GizmoAxis::X, GizmoAxis::Y, GizmoAxis::Z };
		for (int a = 0; a < 3; ++a) {
			if (rings[a].size() < 2) continue;
			const bool active = activeGizmoAxis_ == ringAxes[a];
			if (isDraggingGizmo_ && !active) continue; // like Blender: only the ring being turned while dragging
			drawList->AddPolyline(rings[a].data(), static_cast<int>(rings[a].size()), active ? IM_COL32(255, 230, 50, 255) : ringColors[a], ImDrawFlags_None, active ? 3.0f : 2.0f);
		}
		if (isDraggingGizmo_ && activeGizmoAxis_ != GizmoAxis::None) {
			// The swept slice: from where the drag began, around the centre, to the mouse, with an arrow for the direction
			const ImVec2 from(gizmoDragStartMouse_.x - originScreen.x, gizmoDragStartMouse_.y - originScreen.y);
			const float radius = (std::max)(std::sqrt(from.x * from.x + from.y * from.y), 24.0f);
			const float startAngle = std::atan2(-from.y, from.x);
			const float sweep = gizmoRotateSweep_;
			const int segments = std::clamp(static_cast<int>(std::abs(sweep) * 24.0f), 2, 240);
			std::vector<ImVec2> arc;
			for (int i = 0; i <= segments; ++i) {
				const float t = startAngle + sweep * static_cast<float>(i) / static_cast<float>(segments);
				arc.push_back(ImVec2(originScreen.x + std::cos(t) * radius, originScreen.y - std::sin(t) * radius));
			}
			const ImU32 fill = IM_COL32(255, 230, 50, 55);
			const ImU32 edge = IM_COL32(255, 230, 50, 230);
			for (int i = 1; i <= segments; ++i) drawList->AddTriangleFilled(originScreen, arc[i - 1], arc[i], fill);
			drawList->AddPolyline(arc.data(), static_cast<int>(arc.size()), edge, ImDrawFlags_None, 2.0f);
			drawList->AddLine(originScreen, arc.front(), edge, 1.5f);
			drawList->AddLine(originScreen, arc.back(), edge, 2.0f);
			if (std::abs(sweep) > 0.02f) {
				const float endAngle = startAngle + sweep;
				const float turn = sweep > 0.0f ? 1.0f : -1.0f; // tangent of the arc in the turning direction
				const ImVec2 tangent(-std::sin(endAngle) * turn, -std::cos(endAngle) * turn);
				const ImVec2 normal(std::cos(endAngle), -std::sin(endAngle));
				const ImVec2 tip = arc.back();
				drawList->AddTriangleFilled(ImVec2(tip.x + tangent.x * 12.0f, tip.y + tangent.y * 12.0f),
					ImVec2(tip.x + normal.x * 6.0f, tip.y + normal.y * 6.0f), ImVec2(tip.x - normal.x * 6.0f, tip.y - normal.y * 6.0f), edge);
			}
			const Vector3 worldAxis = activeGizmoAxis_ == GizmoAxis::X ? axisX : activeGizmoAxis_ == GizmoAxis::Y ? axisY : axisZ;
			const std::string label = std::format("{:.1f}\u00B0", GizmoTurnAngle(selWorldPos, worldAxis, gizmoSnapEnabled_ || io.KeyCtrl) * (180.0f / 3.1415926535f));
			drawList->AddText(ImVec2(mousePos.x + 16.0f, mousePos.y - 6.0f), IM_COL32(255, 255, 255, 255), label.c_str());
		}
		drawList->AddCircleFilled(originScreen, 3.0f, IM_COL32(255, 255, 255, 200));
		return;
	}

	ImU32 colX = (activeGizmoAxis_ == GizmoAxis::X) ? IM_COL32(255, 230, 50, 255) : IM_COL32(230, 50, 50, 255);
	drawList->AddLine(originScreen, tipX, colX, (activeGizmoAxis_ == GizmoAxis::X) ? 3.0f : 2.0f);
	drawList->AddCircleFilled(tipX, 4.0f, colX);

	ImU32 colY = (activeGizmoAxis_ == GizmoAxis::Y) ? IM_COL32(255, 230, 50, 255) : IM_COL32(50, 220, 60, 255);
	drawList->AddLine(originScreen, tipY, colY, (activeGizmoAxis_ == GizmoAxis::Y) ? 3.0f : 2.0f);
	drawList->AddCircleFilled(tipY, 4.0f, colY);

	ImU32 colZ = (activeGizmoAxis_ == GizmoAxis::Z) ? IM_COL32(255, 230, 50, 255) : IM_COL32(50, 110, 240, 255);
	drawList->AddLine(originScreen, tipZ, colZ, (activeGizmoAxis_ == GizmoAxis::Z) ? 3.0f : 2.0f);
	drawList->AddCircleFilled(tipZ, 4.0f, colZ);
#endif
}

void EditorSuite::DrawColliderWireframes(const ImVec2& vpPos, const ImVec2& vpSize)
{
#ifdef USE_IMGUI
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const bool drawAll = showWireframe_ || isEditingColliderBounds_;

	auto drawCircle3D = [&](const Vector3& center, const Vector3& uAxis, const Vector3& vAxis, float radius, ImU32 col, int segments = 24, float startAngle = 0.0f, float endAngle = 6.2831853f) {
		ImVec2 prev{};
		bool hasPrev = false;
		for (int i = 0; i <= segments; ++i) {
			const float a = startAngle + (endAngle - startAngle) * (static_cast<float>(i) / static_cast<float>(segments));
			const float c = std::cos(a) * radius;
			const float s = std::sin(a) * radius;
			const Vector3 pt = {
				center.x + uAxis.x * c + vAxis.x * s,
				center.y + uAxis.y * c + vAxis.y * s,
				center.z + uAxis.z * c + vAxis.z * s
			};
			ImVec2 sc{};
			float depth = 0.0f;
			if (WorldToScreen(pt, editorCamera_, vpPos, vpSize, sc, depth)) {
				if (hasPrev) drawList->AddLine(prev, sc, col, 1.2f);
				prev = sc;
				hasPrev = true;
			} else {
				hasPrev = false;
			}
		}
	};

	for (const auto& obj : gameObjects_) {
		if (!obj.isActive) continue;
		if (!drawAll && !IsSelected(obj.id)) continue;

		const ImU32 col = obj.isColliding ? IM_COL32(255, 50, 50, 220) : IM_COL32(50, 255, 100, 180);

		// 1. Box Collider wireframe
		if (obj.hasBoxCollider && obj.boxColliderEnabled) {
			// The box physics uses, turned with the object (the axis-aligned bounds ignore rotation)
			Vector3 corners[8];
			ComputeBoxColliderCorners(obj, corners);

			ImVec2 sc[8]; float sd[8]; bool allOk = true;
			for (int i = 0; i < 8; ++i) {
				if (!WorldToScreen(corners[i], editorCamera_, vpPos, vpSize, sc[i], sd[i])) { allOk = false; break; }
			}

			if (allOk) {
				// Corner i: bit 0 = +x, bit 1 = +y, bit 2 = +z; an edge joins corners that differ in one bit
				int edges[12][2] = {
					{0,1},{2,3},{4,5},{6,7},
					{0,2},{1,3},{4,6},{5,7},
					{0,4},{1,5},{2,6},{3,7}
				};
				for (int e = 0; e < 12; ++e) {
					drawList->AddLine(sc[edges[e][0]], sc[edges[e][1]], col, 1.2f);
				}
			}
		}

		// 2. Sphere Collider wireframe (3 orthogonal circles)
		if (obj.hasSphereCollider && obj.sphereColliderEnabled) {
			Vector3 center{};
			float radius = 0.0f;
			ComputeSphereColliderWorld(obj, center, radius);
			if (radius > 0.001f) {
				drawCircle3D(center, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, radius, col);
				drawCircle3D(center, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, radius, col);
				drawCircle3D(center, { 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, radius, col);
			}
		}

		// 3. Jolt Capsule Collider wireframe (top & bottom rings, 4 vertical side lines, 2 hemispherical arcs)
		Vector3 capCenter{};
		float capRadius = 0.0f;
		float capHalfHeight = 0.0f;
		if (ComputeCapsuleColliderWorld(obj, capCenter, capRadius, capHalfHeight) && capRadius > 0.001f) {
			const Vector3 topCenter = { capCenter.x, capCenter.y + capHalfHeight, capCenter.z };
			const Vector3 botCenter = { capCenter.x, capCenter.y - capHalfHeight, capCenter.z };
			drawCircle3D(topCenter, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, capRadius, col);
			drawCircle3D(botCenter, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, capRadius, col);
			drawCircle3D(topCenter, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, capRadius, col, 12, 0.0f, 3.14159265f);
			drawCircle3D(topCenter, { 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, capRadius, col, 12, 0.0f, 3.14159265f);
			drawCircle3D(botCenter, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, capRadius, col, 12, 3.14159265f, 6.2831853f);
			drawCircle3D(botCenter, { 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, capRadius, col, 12, 3.14159265f, 6.2831853f);
			const Vector3 dirs[4] = { { 1.0f, 0.0f, 0.0f }, { -1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, -1.0f } };
			for (const Vector3& d : dirs) {
				ImVec2 a{}, b{};
				float da = 0.0f, db = 0.0f;
				if (WorldToScreen(topCenter + d * capRadius, editorCamera_, vpPos, vpSize, a, da) &&
					WorldToScreen(botCenter + d * capRadius, editorCamera_, vpPos, vpSize, b, db)) {
					drawList->AddLine(a, b, col, 1.2f);
				}
			}
		}
	}
#endif
}

void EditorSuite::DrawCameraFrustum(const ImVec2& vpPos, const ImVec2& vpSize, const GameObject& camObj)
{
#ifdef USE_IMGUI
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	ImVec2 camPos; float camDepth;
	Vector3 camWorldPos{};
	Quaternion camWorldRot = Quaternion::Identity();
	Vector3 camWorldScale{};
	GetWorldTRS(camObj, camWorldPos, camWorldRot, camWorldScale);
	// Roots keep their exact Euler angles; children derive Euler from the world rotation
	const Vector3 camEuler = (camObj.parentId == -1) ? camObj.rotation : camWorldRot.ToEuler();
	if (!WorldToScreen(camWorldPos, editorCamera_, vpPos, vpSize, camPos, camDepth)) return;

	Vector3 forward = { std::sin(camEuler.y), -std::sin(camEuler.x), std::cos(camEuler.y) };
	Vector3 right = { std::cos(camEuler.y), 0.0f, -std::sin(camEuler.y) };
	Vector3 up = { 0.0f, 1.0f, 0.0f };

	float dist = 4.0f;
	// Orthographic: a box as wide as the visible area; perspective: a pyramid from the lens
	float halfH = camObj.isOrthographic ? camObj.orthoSize : dist * std::tan(camObj.fov * 0.5f * 3.14159265f / 180.0f);
	float halfW = halfH * (16.0f / 9.0f);

	Vector3 center = camWorldPos + (forward * dist);
	Vector3 fCorners[4] = {
		center + (right * -halfW) + (up *  halfH),
		center + (right *  halfW) + (up *  halfH),
		center + (right *  halfW) + (up * -halfH),
		center + (right * -halfW) + (up * -halfH)
	};

	ImVec2 sc[4]; float sd[4];
	for (int i = 0; i < 4; ++i) {
		if (WorldToScreen(fCorners[i], editorCamera_, vpPos, vpSize, sc[i], sd[i])) {
			ImVec2 from = camPos;
			float fromDepth = 0.0f;
			if (camObj.isOrthographic && !WorldToScreen(fCorners[i] - (forward * dist), editorCamera_, vpPos, vpSize, from, fromDepth)) continue;
			drawList->AddLine(from, sc[i], IM_COL32(240, 240, 240, 160), 1.0f);
		}
	}
	for (int i = 0; i < 4; ++i) {
		drawList->AddLine(sc[i], sc[(i + 1) % 4], IM_COL32(255, 255, 255, 200), 1.2f);
	}
#endif
}

void EditorSuite::DrawParticleShapeGizmo(const ImVec2& vpPos, const ImVec2& vpSize, const GameObject& obj)
{
#ifdef USE_IMGUI
	const GpuParticlesComponent* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
	if (!p) return;
	// The same world-space shape the emitter uses (ApplyGpuParticleShape)
	GpuParticleSettings shape;
	ApplyGpuParticleShape(*p, obj.worldMatrix, shape);
	const Vector3 origin{ obj.worldMatrix.m[3][0], obj.worldMatrix.m[3][1], obj.worldMatrix.m[3][2] };
	Vector3 dir = TransformUtil::TransformDirection(p->direction, obj.worldMatrix);
	const float dirLength = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
	dir = dirLength > 1.0e-6f ? Vector3{ dir.x / dirLength, dir.y / dirLength, dir.z / dirLength } : Vector3{ 0.0f, 1.0f, 0.0f };

	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const ImU32 col = IM_COL32(255, 170, 60, 220);
	const auto line = [&](const Vector3& a, const Vector3& b) {
		ImVec2 sa, sb;
		float da = 0.0f, db = 0.0f;
		if (WorldToScreen(a, editorCamera_, vpPos, vpSize, sa, da) && WorldToScreen(b, editorCamera_, vpPos, vpSize, sb, db)) drawList->AddLine(sa, sb, col, 1.3f);
	};
	const auto at = [](const Vector3& c, const Vector3& u, float a, const Vector3& v, float b) {
		return Vector3{ c.x + u.x * a + v.x * b, c.y + u.y * a + v.y * b, c.z + u.z * a + v.z * b };
	};
	const auto circle = [&](const Vector3& u, const Vector3& v, float radius) {
		constexpr int kSegments = 32;
		for (int i = 0; i < kSegments; ++i) {
			const float a0 = 6.2831853f * i / kSegments, a1 = 6.2831853f * (i + 1) / kSegments;
			line(at(origin, u, std::cos(a0) * radius, v, std::sin(a0) * radius), at(origin, u, std::cos(a1) * radius, v, std::sin(a1) * radius));
		}
	};

	Vector3 t, b;
	GpuParticleTangents(dir, t, b);
	switch (static_cast<GpuParticleShape>(shape.shape)) {
	case GpuParticleShape::Sphere:
		circle({ 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, shape.shapeRadius);
		circle({ 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, shape.shapeRadius);
		circle({ 0.0f, 0.0f, 1.0f }, { 1.0f, 0.0f, 0.0f }, shape.shapeRadius);
		break;
	case GpuParticleShape::Box: {
		Vector3 corners[8];
		for (int i = 0; i < 8; ++i) {
			const float sx = (i & 1) ? 1.0f : -1.0f, sy = (i & 2) ? 1.0f : -1.0f, sz = (i & 4) ? 1.0f : -1.0f;
			corners[i] = at(at(origin, shape.shapeAxisX, sx, shape.shapeAxisY, sy), shape.shapeAxisZ, sz, Vector3{}, 0.0f);
		}
		for (int i = 0; i < 8; ++i) {
			for (int bit : { 1, 2, 4 }) {
				if (!(i & bit)) line(corners[i], corners[i | bit]);
			}
		}
		break;
	}
	case GpuParticleShape::Cone: {
		// Base disc plus the spread around the direction, drawn one unit long
		circle(t, b, shape.shapeRadius);
		const float spread = std::clamp(p->spreadDegrees, 0.0f, 89.0f) * 3.14159265f / 180.0f;
		const float reach = (std::max)(shape.shapeRadius, 1.0f);
		const float topRadius = shape.shapeRadius + std::tan(spread) * reach;
		for (int i = 0; i < 4; ++i) {
			const float a = 1.5707963f * i;
			const Vector3 base = at(origin, t, std::cos(a) * shape.shapeRadius, b, std::sin(a) * shape.shapeRadius);
			const Vector3 top = at(at(origin, dir, reach, Vector3{}, 0.0f), t, std::cos(a) * topRadius, b, std::sin(a) * topRadius);
			line(base, top);
		}
		break;
	}
	case GpuParticleShape::Ring:
		circle(t, b, shape.shapeRadius);
		break;
	default:
		break;
	}
	// Which way they fly: the direction, or (Radial) four arrows away from the centre
	const float arrow = (std::max)(shape.shapeRadius, 0.5f) + 0.5f;
	if (shape.velocityMode == static_cast<uint32_t>(GpuParticleVelocity::Radial)) {
		for (int i = 0; i < 4; ++i) {
			const float a = 1.5707963f * i;
			const Vector3 out{ t.x * std::cos(a) + b.x * std::sin(a), t.y * std::cos(a) + b.y * std::sin(a), t.z * std::cos(a) + b.z * std::sin(a) };
			line(at(origin, out, shape.shapeRadius, Vector3{}, 0.0f), at(origin, out, arrow, Vector3{}, 0.0f));
		}
	} else {
		line(origin, at(origin, dir, arrow, Vector3{}, 0.0f));
	}
#else
	(void)vpPos; (void)vpSize; (void)obj;
#endif
}

void EditorSuite::DrawLightGizmo(const ImVec2& vpPos, const ImVec2& vpSize, const GameObject& lightObj)
{
#ifdef USE_IMGUI
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	ImVec2 lPos; float lDepth;
	Vector3 lightWorldPos{};
	{
		Quaternion lightWorldRot = Quaternion::Identity();
		Vector3 lightWorldScale{};
		GetWorldTRS(lightObj, lightWorldPos, lightWorldRot, lightWorldScale);
	}
	if (!WorldToScreen(lightWorldPos, editorCamera_, vpPos, vpSize, lPos, lDepth)) return;

	ImU32 lightCol = IM_COL32(255, 220, 80, 240);
	drawList->AddCircleFilled(lPos, 6.0f, lightCol);
	drawList->AddCircle(lPos, 7.5f, IM_COL32(40, 40, 40, 200), 16, 1.5f);

	if (lightObj.lightType == GameObject::LightType::Directional) {
		// 1. 2D radiating sun rays around center icon
		for (int k = 0; k < 8; ++k) {
			float angle = k * (3.14159265f / 4.0f);
			ImVec2 rStart = ImVec2(lPos.x + std::cos(angle) * 10.0f, lPos.y + std::sin(angle) * 10.0f);
			ImVec2 rEnd = ImVec2(lPos.x + std::cos(angle) * 17.0f, lPos.y + std::sin(angle) * 17.0f);
			drawList->AddLine(rStart, rEnd, IM_COL32(255, 230, 90, 220), 1.5f);
		}

		// 2. 3D directional sun rays (central ray + 4 surrounding parallel rays)
		Vector3 dir = lightObj.lightDirection;
		float len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
		if (len > 0.001f) { dir.x /= len; dir.y /= len; dir.z /= len; }
		else { dir = { 0.0f, -1.0f, 0.0f }; }

		Vector3 up = (std::abs(dir.y) < 0.99f) ? Vector3{ 0.0f, 1.0f, 0.0f } : Vector3{ 1.0f, 0.0f, 0.0f };
		Vector3 u = { dir.y * up.z - dir.z * up.y, dir.z * up.x - dir.x * up.z, dir.x * up.y - dir.y * up.x };
		float ulen = std::sqrt(u.x * u.x + u.y * u.y + u.z * u.z);
		if (ulen > 0.0001f) { u.x /= ulen; u.y /= ulen; u.z /= ulen; }
		Vector3 v = { dir.y * u.z - dir.z * u.y, dir.z * u.x - dir.x * u.z, dir.x * u.y - dir.y * u.x };
		float vlen = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
		if (vlen > 0.0001f) { v.x /= vlen; v.y /= vlen; v.z /= vlen; }

		Vector3 offsets[5] = {
			{ 0.0f, 0.0f, 0.0f },
			u * 1.0f,
			u * -1.0f,
			v * 1.0f,
			v * -1.0f
		};

		for (int i = 0; i < 5; ++i) {
			Vector3 rStart = lightWorldPos + offsets[i];
			Vector3 rEnd = rStart + (dir * 3.5f);
			ImVec2 s0, s1; float d0, d1;
			if (WorldToScreen(rStart, editorCamera_, vpPos, vpSize, s0, d0) &&
				WorldToScreen(rEnd, editorCamera_, vpPos, vpSize, s1, d1)) {
				drawList->AddLine(s0, s1, (i == 0) ? IM_COL32(255, 240, 100, 255) : IM_COL32(255, 220, 80, 180), (i == 0) ? 2.0f : 1.2f);
			}
		}
	} else if (lightObj.lightType == GameObject::LightType::Point) {
		// Wireframe radius sphere (XZ, XY, YZ orthogonal circles)
		const int segs = 32;
		float r = (std::max)(0.1f, lightObj.lightRange);
		Vector3 center = lightWorldPos;
		ImU32 sphereCol = IM_COL32(255, 220, 80, 180);

		// 1. Equator circle (XZ plane)
		ImVec2 prevP;
		for (int i = 0; i <= segs; ++i) {
			float theta = i * 2.0f * 3.14159265f / segs;
			Vector3 pt = center + Vector3{ std::cos(theta) * r, 0.0f, std::sin(theta) * r };
			ImVec2 sp; float sdep;
			if (WorldToScreen(pt, editorCamera_, vpPos, vpSize, sp, sdep)) {
				if (i > 0) drawList->AddLine(prevP, sp, sphereCol, 1.2f);
				prevP = sp;
			}
		}

		// 2. Vertical front circle (XY plane)
		for (int i = 0; i <= segs; ++i) {
			float theta = i * 2.0f * 3.14159265f / segs;
			Vector3 pt = center + Vector3{ std::cos(theta) * r, std::sin(theta) * r, 0.0f };
			ImVec2 sp; float sdep;
			if (WorldToScreen(pt, editorCamera_, vpPos, vpSize, sp, sdep)) {
				if (i > 0) drawList->AddLine(prevP, sp, sphereCol, 1.2f);
				prevP = sp;
			}
		}

		// 3. Vertical side circle (YZ plane)
		for (int i = 0; i <= segs; ++i) {
			float theta = i * 2.0f * 3.14159265f / segs;
			Vector3 pt = center + Vector3{ 0.0f, std::sin(theta) * r, std::cos(theta) * r };
			ImVec2 sp; float sdep;
			if (WorldToScreen(pt, editorCamera_, vpPos, vpSize, sp, sdep)) {
				if (i > 0) drawList->AddLine(prevP, sp, sphereCol, 1.2f);
				prevP = sp;
			}
		}
	} else if (lightObj.lightType == GameObject::LightType::Spot) {
		// Wireframe cone matching Distance and Spot Angle
		float dist = (std::max)(0.1f, lightObj.lightRange);
		float angleRad = lightObj.lightSpotAngle * 3.14159265f / 180.0f;
		float baseRadius = dist * std::tan(angleRad);

		Vector3 dir = lightObj.lightDirection;
		float len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
		if (len > 0.001f) { dir.x /= len; dir.y /= len; dir.z /= len; }
		else { dir = { 0.0f, -1.0f, 0.0f }; }

		Vector3 up = (std::abs(dir.y) < 0.99f) ? Vector3{ 0.0f, 1.0f, 0.0f } : Vector3{ 1.0f, 0.0f, 0.0f };
		Vector3 u = { dir.y * up.z - dir.z * up.y, dir.z * up.x - dir.x * up.z, dir.x * up.y - dir.y * up.x };
		float ulen = std::sqrt(u.x * u.x + u.y * u.y + u.z * u.z);
		if (ulen > 0.0001f) { u.x /= ulen; u.y /= ulen; u.z /= ulen; }
		Vector3 v = { dir.y * u.z - dir.z * u.y, dir.z * u.x - dir.x * u.z, dir.x * u.y - dir.y * u.x };
		float vlen = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
		if (vlen > 0.0001f) { v.x /= vlen; v.y /= vlen; v.z /= vlen; }

		Vector3 apex = lightWorldPos;
		Vector3 baseCenter = apex + (dir * dist);
		const int segs = 32;
		ImU32 coneCol = IM_COL32(255, 220, 80, 200);

		// Outer base circle
		ImVec2 prevP;
		for (int i = 0; i <= segs; ++i) {
			float theta = i * 2.0f * 3.14159265f / segs;
			Vector3 pt = baseCenter + (u * (std::cos(theta) * baseRadius)) + (v * (std::sin(theta) * baseRadius));
			ImVec2 sp; float sdep;
			if (WorldToScreen(pt, editorCamera_, vpPos, vpSize, sp, sdep)) {
				if (i > 0) drawList->AddLine(prevP, sp, coneCol, 1.2f);
				prevP = sp;
			}
		}

		// Inner falloff circle (if falloff start angle < spot angle)
		if (lightObj.lightSpotFalloffStart > 0.0f && lightObj.lightSpotFalloffStart < lightObj.lightSpotAngle) {
			float innerRadius = dist * std::tan(lightObj.lightSpotFalloffStart * 3.14159265f / 180.0f);
			ImU32 innerCol = IM_COL32(255, 240, 140, 130);
			for (int i = 0; i <= segs; ++i) {
				float theta = i * 2.0f * 3.14159265f / segs;
				Vector3 pt = baseCenter + (u * (std::cos(theta) * innerRadius)) + (v * (std::sin(theta) * innerRadius));
				ImVec2 sp; float sdep;
				if (WorldToScreen(pt, editorCamera_, vpPos, vpSize, sp, sdep)) {
					if (i > 0) drawList->AddLine(prevP, sp, innerCol, 1.0f);
					prevP = sp;
				}
			}
		}

		// 4 Side generator lines connecting apex to base cardinal points
		Vector3 cardinalPts[4] = {
			baseCenter + (u * baseRadius),
			baseCenter - (u * baseRadius),
			baseCenter + (v * baseRadius),
			baseCenter - (v * baseRadius)
		};
		for (int i = 0; i < 4; ++i) {
			ImVec2 s0, s1; float d0, d1;
			if (WorldToScreen(apex, editorCamera_, vpPos, vpSize, s0, d0) &&
				WorldToScreen(cardinalPts[i], editorCamera_, vpPos, vpSize, s1, d1)) {
				drawList->AddLine(s0, s1, coneCol, 1.2f);
			}
		}

		// Central axis line
		ImVec2 a0, a1; float da0, da1;
		if (WorldToScreen(apex, editorCamera_, vpPos, vpSize, a0, da0) &&
			WorldToScreen(baseCenter, editorCamera_, vpPos, vpSize, a1, da1)) {
			drawList->AddLine(a0, a1, IM_COL32(255, 240, 100, 140), 1.0f);
		}
	}
#endif
}

// ---------------------------------------------------------------------------
// Navigation mesh overlay (Scene view, "Nav" toggle)
// ---------------------------------------------------------------------------
void EditorSuite::DrawNavMeshOverlay(const ImVec2& vpPos, const ImVec2& vpSize)
{
#ifdef USE_IMGUI
	if (sceneState_ == EditorSceneState::Edit) {
		// Follow the level: compare the static colliders at most twice a second, rebuild when they changed
		const double now = ImGui::GetTime();
		if (!navMeshValid_ || now - navOverlayCheckTime_ >= 0.5) {
			navOverlayCheckTime_ = now;
			const std::vector<Physics::BodyDesc> bodies = CollectNavBodies();
			uint64_t signature = 1469598103934665603ull;
			const auto mix = [&](const void* data, size_t size) {
				const auto* bytes = static_cast<const unsigned char*>(data);
				for (size_t i = 0; i < size; ++i) signature = (signature ^ bytes[i]) * 1099511628211ull;
			};
			mix(&navCellSize_, sizeof(navCellSize_));
			mix(&navAgentRadius_, sizeof(navAgentRadius_));
			for (const Physics::BodyDesc& body : bodies) {
				mix(&body.position, sizeof(body.position));
				mix(&body.rotation, sizeof(body.rotation));
				for (const Physics::ShapeDesc& shape : body.shapes) {
					const float values[] = { static_cast<float>(shape.type), shape.center.x, shape.center.y, shape.center.z,
						shape.halfExtents.x, shape.halfExtents.y, shape.halfExtents.z, shape.radius, shape.halfHeight };
					mix(values, sizeof(values));
					const void* mesh = shape.mesh.get();
					mix(&mesh, sizeof(mesh));
				}
			}
			if (!navMeshValid_ || signature != navOverlaySignature_) {
				BuildNavMesh(bodies, true);
				navOverlaySignature_ = signature;
			}
		}
	} else if (!navMeshValid_) {
		BuildNavMesh(CollectNavBodies(), false); // the mesh FindPath will use
	}

	const NavMesh::DebugGeometry geometry = navMesh_.Debug();
	ImDrawList* dl = ImGui::GetWindowDrawList();
	const auto project = [&](const Vector3& p, ImVec2& out) {
		float depth = 0.0f;
		return WorldToScreen(p, editorCamera_, vpPos, vpSize, out, depth);
	};
	ImVec2 a{}, b{}, c{};
	for (size_t i = 0; i + 2 < geometry.triangles.size(); i += 3) {
		if (project(geometry.triangles[i], a) && project(geometry.triangles[i + 1], b) && project(geometry.triangles[i + 2], c)) {
			dl->AddTriangleFilled(a, b, c, IM_COL32(60, 160, 255, 55));
		}
	}
	for (size_t i = 0; i + 1 < geometry.edges.size(); i += 2) {
		if (project(geometry.edges[i], a) && project(geometry.edges[i + 1], b)) dl->AddLine(a, b, IM_COL32(60, 160, 255, 90), 1.0f);
	}
	for (size_t i = 0; i + 1 < geometry.outline.size(); i += 2) {
		if (project(geometry.outline[i], a) && project(geometry.outline[i + 1], b)) dl->AddLine(a, b, IM_COL32(130, 210, 255, 220), 2.0f);
	}
#else
	(void)vpPos; (void)vpSize;
#endif
}
