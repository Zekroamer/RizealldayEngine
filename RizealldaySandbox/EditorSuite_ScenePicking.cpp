#include "EditorSuiteInternal.h"
#include "GraphDomain.h"
#include "MeshMaterial.h"
#include "PbrMaterial.h"
#include "VfxComponents.h"

// Scene view mouse (U3): click to select (Ctrl / Shift add, a second click on the same spot takes the object behind),
// drag on empty space for a selection box, assets dropped from the Project panel. ScenePicking.h holds the pure parts.

namespace {
	std::string LowerExtension(const std::string& path)
	{
		std::string ext = std::filesystem::path(path).extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return ext;
	}
	bool IsModelFile(const std::string& ext) { return ext == ".obj" || ext == ".fbx" || ext == ".gltf" || ext == ".glb"; }
	bool IsTextureFile(const std::string& ext) { return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".dds"; }
}

bool EditorSuite::PickableInScene(const GameObject& obj, size_t index) const
{
	if (!obj.isActive || EffectLayerHidden(obj.id)) return false;
	return std::find(pendingDeletes_.begin(), pendingDeletes_.end(), static_cast<int>(index)) == pendingDeletes_.end();
}

std::vector<ScenePicking::Hit> EditorSuite::PickObjectsAt(const Camera& camera, float ndcX, float ndcY)
{
	UpdateWorldMatrices();
	const ScenePicking::Ray ray = ScenePicking::MakeRay(camera.GetViewProjectionMatrix(), ndcX, ndcY);
	std::vector<ScenePicking::Hit> hits;
	for (size_t i = 0; i < gameObjects_.size(); ++i) {
		const GameObject& obj = gameObjects_[i];
		if (!PickableInScene(obj, i)) continue;
		float distance = 0.0f;
		const Model* model = (obj.hasMesh && obj.meshEnabled) ? ResolveMeshModel(obj) : nullptr;
		if (model) {
			// The model's own box, kept at least 2 cm thick so a plane can be clicked
			AABB box = model->GetLocalAABB();
			for (float* lo : { &box.min.x, &box.min.y, &box.min.z }) *lo -= 0.01f;
			for (float* hi : { &box.max.x, &box.max.y, &box.max.z }) *hi += 0.01f;
			if (ScenePicking::RayHitsBox(ray, obj.worldMatrix, box.min, box.max, distance)) hits.push_back({ obj.id, distance });
			continue;
		}
		// No mesh (light, camera, empty, effect, sound): a small box at its position, whatever its scale
		const Vector3 position = { obj.worldMatrix.m[3][0], obj.worldMatrix.m[3][1], obj.worldMatrix.m[3][2] };
		constexpr float kHalf = 0.3f;
		if (ScenePicking::RayHitsBox(ray, Mathematics::MakeTranslateMatrix(position), { -kHalf, -kHalf, -kHalf }, { kHalf, kHalf, kHalf }, distance)) {
			hits.push_back({ obj.id, distance });
		}
	}
	return hits;
}

uint32_t EditorSuite::ClickSelect(const Camera& camera, float ndcX, float ndcY, bool additive, bool cycle)
{
	const uint32_t current = (selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size())) ? gameObjects_[selectedObjectIndex_].id : 0;
	const uint32_t id = ScenePicking::ChoosePick(PickObjectsAt(camera, ndcX, ndcY), current, cycle && !additive);
	if (id == 0) {
		if (!additive) SelectObject(-1, false); // a click on nothing clears the selection
		return 0;
	}
	SelectObject(FindGameObjectIndexById(id), additive);
	return id;
}

void EditorSuite::BoxSelect(const Camera& camera, float ndcAX, float ndcAY, float ndcBX, float ndcBY, bool additive)
{
	UpdateWorldMatrices();
	const Matrix4x4& vp = camera.GetViewProjectionMatrix();
	std::vector<uint32_t> inside;
	for (size_t i = 0; i < gameObjects_.size(); ++i) {
		const GameObject& obj = gameObjects_[i];
		if (!PickableInScene(obj, i)) continue;
		// Its centre: the model's box centre, else its position
		Vector3 centre = { 0.0f, 0.0f, 0.0f };
		if (const Model* model = (obj.hasMesh && obj.meshEnabled) ? ResolveMeshModel(obj) : nullptr) {
			const AABB box = model->GetLocalAABB();
			centre = (box.min + box.max) * 0.5f;
		}
		const Vector3 world = Mathematics::Transform(centre, obj.worldMatrix);
		const float w = world.x * vp.m[0][3] + world.y * vp.m[1][3] + world.z * vp.m[2][3] + vp.m[3][3];
		if (w <= 0.01f) continue; // behind the camera
		const Vector3 ndc = Mathematics::Transform(world, vp);
		if (ScenePicking::InRect(ndc.x, ndc.y, ndcAX, ndcAY, ndcBX, ndcBY)) inside.push_back(obj.id);
	}
	if (!additive) {
		SelectIds(inside);
		return;
	}
	for (uint32_t id : inside) {
		if (!IsSelected(id)) SelectObject(FindGameObjectIndexById(id), true);
	}
}

uint32_t EditorSuite::SpawnModelObject(const std::string& modelPath, const Vector3& position)
{
	GameObject& obj = CreateGameObject(std::filesystem::path(modelPath).stem().string(), GameObjectType::Cube);
	obj.hasMesh = true;
	obj.meshEnabled = true;
	obj.meshType = GameObject::MeshType::CustomModel;
	obj.modelPath = modelPath;
	obj.translation = position;
	// Stand on the point instead of sinking into it by half its height
	if (const Model* model = ResolveMeshModel(obj)) obj.translation.y -= model->GetLocalAABB().min.y;
	const uint32_t id = obj.id;
	isSceneDirty_ = true;
	PushUndoSnapshot();
	LogMessage(std::format("[Scene] Placed 3D Model '{}' from '{}'", obj.name, modelPath), 0);
	return id;
}

bool EditorSuite::DropAssetInScene(const std::string& assetPath, const Camera& camera, float ndcX, float ndcY)
{
	if (assetPath.empty() || sceneState_ != EditorSceneState::Edit) return false;
	const std::string ext = LowerExtension(assetPath);
	const std::string file = std::filesystem::path(assetPath).filename().string();

	// What the mouse points at, and where: on that object, else on the ground (y = 0), else 10 m ahead
	std::vector<ScenePicking::Hit> hits = PickObjectsAt(camera, ndcX, ndcY);
	std::sort(hits.begin(), hits.end(), [](const ScenePicking::Hit& a, const ScenePicking::Hit& b) { return a.distance < b.distance; });
	const ScenePicking::Ray ray = ScenePicking::MakeRay(camera.GetViewProjectionMatrix(), ndcX, ndcY);
	Vector3 point = ray.origin + ray.direction * 10.0f;
	if (!hits.empty()) point = ray.origin + ray.direction * hits.front().distance;
	else if (Vector3 ground{}; ScreenRayToPlaneY(camera.GetViewProjectionMatrix(), ndcX, ndcY, 0.0f, ground)) point = ground;
	GameObject* target = hits.empty() ? nullptr : FindGameObjectById(hits.front().id, false);
	const uint32_t targetId = target ? target->id : 0;

	const auto selectNew = [&](uint32_t id) {
		if (id == 0) return false;
		SelectObject(FindGameObjectIndexById(id), false);
		return true;
	};
	if (file.ends_with(".prefab.json")) {
		const uint32_t id = InstantiatePrefabNow(file.substr(0, file.size() - std::string_view(".prefab.json").size()), point);
		if (id == 0) return false;
		isSceneDirty_ = true;
		PushUndoSnapshot();
		return selectNew(id);
	}
	if (IsModelFile(ext)) return selectNew(SpawnModelObject(assetPath, point));
	if (file.ends_with(".scene.json")) {
		RequestSceneSwitch([this, path = ResolveAssetPath(assetPath)] { return LoadScene(path); });
		return true;
	}
	if (const GraphDomainInfo* domain = GraphDomainForFile(assetPath)) {
		if (domain->kind == GraphKind::Screen) return AddScreenEffectToScene(assetPath) >= 0; // a screen effect belongs to the scene, not an object
		if (!target) return false;
		if (domain->kind == GraphKind::Mesh) return AssignMeshGraph(targetId, assetPath);
		SelectObject(FindGameObjectIndexById(targetId), false);
		return AssignMaterialToSelection(assetPath);
	}
	if (!target || !target->hasMesh) return false; // textures and materials go onto the object under the mouse
	if (IsTextureFile(ext)) {
		target->texturePath = assetPath;
		target->textureHandle = TextureManager::GetInstance()->LoadTexture(ResolveAssetPath(assetPath));
	} else if (file.ends_with(".material.json")) {
		if (!target->components.Has("PBR Material")) AddComponentByName(*target, "PBR Material");
		target = FindGameObjectById(targetId, false);
		auto* pbr = target ? target->components.Get<PbrMaterialComponent>("PBR Material") : nullptr;
		if (!pbr) return false;
		strncpy_s(pbr->material, assetPath.c_str(), _TRUNCATE);
	} else {
		return false;
	}
	SelectObject(FindGameObjectIndexById(targetId), false);
	isSceneDirty_ = true;
	PushUndoSnapshot();
	return true;
}

void EditorSuite::SetSceneViewSide(ScenePicking::ViewSide side)
{
	// Turn round what the view looks at: the selection when there is one, else the point 10 m ahead
	const auto forwardOf = [](const Vector3& rotation) {
		const Matrix4x4 m = Mathematics::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, rotation, { 0.0f, 0.0f, 0.0f });
		return Vector3{ m.m[2][0], m.m[2][1], m.m[2][2] };
	};
	Vector3 pivot = editorCamera_.translation + forwardOf(editorCamera_.rotation) * 10.0f;
	float distance = 10.0f;
	if (selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size())) {
		UpdateWorldMatrices();
		const Matrix4x4& world = gameObjects_[selectedObjectIndex_].worldMatrix;
		pivot = { world.m[3][0], world.m[3][1], world.m[3][2] };
		const Vector3 offset = pivot - editorCamera_.translation;
		distance = std::clamp(std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z), 2.0f, 500.0f);
	}
	editorCamera_.rotation = ScenePicking::ViewSideRotation(side);
	editorCamera_.translation = pivot - forwardOf(editorCamera_.rotation) * distance;
	editorCamera_.Update();
}

void EditorSuite::AcceptSceneViewDrop(const ImVec2& imgPos, const ImVec2& size)
{
#ifdef USE_IMGUI
	// Right after the Scene image (the drop target is the last item): assets from the Project panel
	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 ndc((io.MousePos.x - imgPos.x) / (std::max)(size.x, 1.0f) * 2.0f - 1.0f, 1.0f - (io.MousePos.y - imgPos.y) / (std::max)(size.y, 1.0f) * 2.0f);
	if (sceneState_ == EditorSceneState::Edit && ImGui::BeginDragDropTarget()) {
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("RIZE_ASSET_PATH")) {
			const std::string path = static_cast<const char*>(payload->Data);
			if (!DropAssetInScene(path, editorCamera_, ndc.x, ndc.y)) {
				LogMessage(std::format("[Scene] '{}' cannot be dropped there. Models, prefabs and screen effects go anywhere; textures and materials onto a 3D object.",
					std::filesystem::path(path).filename().string()), 1);
			}
		}
		ImGui::EndDragDropTarget();
	}

#else
	(void)imgPos; (void)size;
#endif
}

void EditorSuite::HandleSceneViewMouse(const ImVec2& imgPos, const ImVec2& size, bool hovered)
{
#ifdef USE_IMGUI
	// Runs after the gizmo and the overlays: a grabbed gizmo handle or a clicked overlay button already owns the press
	const ImGuiIO& io = ImGui::GetIO();
	const auto toNdc = [&](const ImVec2& p) {
		return ImVec2((p.x - imgPos.x) / (std::max)(size.x, 1.0f) * 2.0f - 1.0f, 1.0f - (p.y - imgPos.y) / (std::max)(size.y, 1.0f) * 2.0f);
	};

	const bool busy = isDraggingGizmo_ || activeGizmoAxis_ != GizmoAxis::None || terrainSculpt_.active || isFlightNavigating_ ||
		ImGui::IsAnyItemActive() || ImGui::IsAnyItemHovered() || ImGui::GetDragDropPayload() != nullptr;
	if (!scenePress_.active) {
		if (hovered && !busy && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) scenePress_ = { true, false, io.MousePos.x, io.MousePos.y };
		return;
	}
	const ImVec2 start(scenePress_.startX, scenePress_.startY);
	const float dx = io.MousePos.x - start.x;
	const float dy = io.MousePos.y - start.y;
	if (!scenePress_.boxing && dx * dx + dy * dy > ScenePicking::kDragThreshold * ScenePicking::kDragThreshold) scenePress_.boxing = true;
	if (isDraggingGizmo_) { scenePress_ = {}; return; }
	const bool additive = io.KeyCtrl || io.KeyShift;
	if (scenePress_.boxing) {
		// Clipped to the view: the box may leave the image while the mouse is held
		const ImVec2 end(std::clamp(io.MousePos.x, imgPos.x, imgPos.x + size.x), std::clamp(io.MousePos.y, imgPos.y, imgPos.y + size.y));
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const ImVec2 lo((std::min)(start.x, end.x), (std::min)(start.y, end.y));
		const ImVec2 hi((std::max)(start.x, end.x), (std::max)(start.y, end.y));
		const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
		draw->AddRectFilled(lo, hi, ImGui::GetColorU32(ImVec4(accent.x, accent.y, accent.z, 0.12f)));
		draw->AddRect(lo, hi, ImGui::GetColorU32(ImVec4(accent.x, accent.y, accent.z, 0.9f)));
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			const ImVec2 a = toNdc(start);
			const ImVec2 b = toNdc(end);
			BoxSelect(editorCamera_, a.x, a.y, b.x, b.y, additive);
			scenePress_ = {};
		}
		return;
	}
	if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
		const ImVec2 ndc = toNdc(start);
		// Clicking the same spot again goes one object deeper
		const bool sameSpot = std::abs(start.x - lastPickX_) < ScenePicking::kDragThreshold && std::abs(start.y - lastPickY_) < ScenePicking::kDragThreshold;
		ClickSelect(editorCamera_, ndc.x, ndc.y, additive, sameSpot);
		lastPickX_ = start.x;
		lastPickY_ = start.y;
		scenePress_ = {};
	}
#else
	(void)imgPos; (void)size; (void)hovered;
#endif
}
