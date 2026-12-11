#include "EditorSuiteInternal.h"
#include "PhysicsComponents.h"
#include "PrefabOverrides.h"
#include "SceneJson.h"
#include "UIComponents.h"

// Multi-select (Fase 8). selectedObjectIndex_ stays the primary object (Inspector, gizmo); extraSelection_ holds the
// other selected objects by id, because indices move when objects are deleted.

void EditorSuite::SelectObject(int index, bool additive)
{
	const bool valid = index >= 0 && index < static_cast<int>(gameObjects_.size());
	if (!valid || !additive) {
		extraSelection_.clear();
		selectedObjectIndex_ = valid ? index : -1;
		return;
	}
	const uint32_t id = gameObjects_[index].id;
	const bool hasPrimary = selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size());
	if (!hasPrimary) {
		selectedObjectIndex_ = index;
		return;
	}
	if (selectedObjectIndex_ == index) {
		// The primary leaves: the next selected object takes its place
		selectedObjectIndex_ = -1;
		while (!extraSelection_.empty() && selectedObjectIndex_ < 0) {
			selectedObjectIndex_ = FindGameObjectIndexById(extraSelection_.front());
			extraSelection_.erase(extraSelection_.begin());
		}
		return;
	}
	if (const auto it = std::find(extraSelection_.begin(), extraSelection_.end(), id); it != extraSelection_.end()) {
		extraSelection_.erase(it);
	} else {
		extraSelection_.push_back(id);
	}
}

void EditorSuite::SelectObjectRange(int toIndex)
{
	const int count = static_cast<int>(gameObjects_.size());
	if (toIndex < 0 || toIndex >= count) return;
	if (selectedObjectIndex_ < 0 || selectedObjectIndex_ >= count) {
		SelectObject(toIndex, false);
		return;
	}
	const int lo = (std::min)(selectedObjectIndex_, toIndex);
	const int hi = (std::max)(selectedObjectIndex_, toIndex);
	extraSelection_.clear();
	for (int i = lo; i <= hi; ++i) {
		if (i == selectedObjectIndex_) continue;
		extraSelection_.push_back(gameObjects_[i].id);
	}
}

std::vector<uint32_t> EditorSuite::SelectedIds() const
{
	std::vector<uint32_t> ids;
	if (selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size())) ids.push_back(gameObjects_[selectedObjectIndex_].id);
	for (uint32_t id : extraSelection_) {
		const bool exists = std::any_of(gameObjects_.begin(), gameObjects_.end(), [&](const GameObject& o) { return o.id == id; });
		if (exists && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
	}
	return ids;
}

void EditorSuite::SelectIds(const std::vector<uint32_t>& ids)
{
	selectedObjectIndex_ = ids.empty() ? -1 : FindGameObjectIndexById(ids.front());
	extraSelection_.clear();
	for (size_t i = 1; i < ids.size(); ++i) {
		if (FindGameObjectIndexById(ids[i]) >= 0) extraSelection_.push_back(ids[i]);
	}
}

bool EditorSuite::IsSelected(uint32_t id) const
{
	const std::vector<uint32_t> ids = SelectedIds();
	return std::find(ids.begin(), ids.end(), id) != ids.end();
}

void EditorSuite::RemapJointTarget(GameObject& obj, const std::unordered_map<uint32_t, uint32_t>& idMap)
{
	auto* joint = obj.components.Get<JointComponent>("Joint");
	if (!joint || joint->connectedObjectId <= 0) return;
	const auto it = idMap.find(static_cast<uint32_t>(joint->connectedObjectId));
	if (it != idMap.end()) joint->connectedObjectId = static_cast<int>(it->second);
}

std::vector<uint32_t> EditorSuite::DuplicateObjects(const std::vector<uint32_t>& ids)
{
	const auto inList = [&](int id) { return id >= 0 && std::find(ids.begin(), ids.end(), static_cast<uint32_t>(id)) != ids.end(); };
	const auto hasListedAncestor = [&](const GameObject& obj) {
		for (int parent = obj.parentId; parent >= 0;) {
			if (inList(parent)) return true;
			const GameObject* p = FindGameObjectById(static_cast<uint32_t>(parent), false);
			parent = p ? p->parentId : -1;
		}
		return false;
	};

	std::vector<uint32_t> newRoots;
	for (uint32_t rootId : ids) {
		const GameObject* root = FindGameObjectById(rootId, false);
		if (!root || hasListedAncestor(*root)) continue; // copied with its ancestor
		// The subtree, parents before children
		std::vector<uint32_t> subtree{ rootId };
		for (size_t i = 0; i < subtree.size(); ++i) {
			for (const GameObject& o : gameObjects_) {
				if (o.parentId == static_cast<int>(subtree[i])) subtree.push_back(o.id);
			}
		}
		std::unordered_map<uint32_t, uint32_t> idMap;
		for (uint32_t id : subtree) idMap[id] = nextObjectId_++;
		std::vector<GameObject> copies;
		copies.reserve(subtree.size());
		for (uint32_t id : subtree) {
			GameObject* original = FindGameObjectById(id, false);
			for (auto& sc : original->scripts) CaptureScriptFieldsToSaved(sc);
			GameObject copy = *original;
			copy.id = idMap[id];
			copy.childrenIds.clear();
			copy.parentIndex = -1;
			if (id == rootId) {
				copy.name += " (Copy)"; // keeps the original's parent
				copy.translation.x += 1.0f;
			} else {
				copy.parentId = static_cast<int>(idMap[static_cast<uint32_t>(copy.parentId)]);
			}
			RemapJointTarget(copy, idMap);
			copies.push_back(std::move(copy));
		}
		// Right after the original's subtree, like Unity, not at the end of the Hierarchy
		int insertAt = 0;
		for (uint32_t id : subtree) insertAt = (std::max)(insertAt, FindGameObjectIndexById(id) + 1);
		const int count = static_cast<int>(copies.size());
		for (int& pending : pendingDeletes_) {
			if (pending >= insertAt) pending += count; // queued deletes are indices: keep them on their objects
		}
		if (selectedObjectIndex_ >= insertAt) selectedObjectIndex_ += count;
		gameObjects_.insert(gameObjects_.begin() + insertAt, std::make_move_iterator(copies.begin()), std::make_move_iterator(copies.end()));
		newRoots.push_back(idMap[rootId]);
	}
	if (newRoots.empty()) return newRoots;

	RebuildHierarchyLinks();
	selectedObjectIndex_ = FindGameObjectIndexById(newRoots.front());
	extraSelection_.assign(newRoots.begin() + 1, newRoots.end());
	RefreshAllScriptObjectViews();
	EnsureEditModeScriptInstances();
	isSceneDirty_ = true;
	PushUndoSnapshot();
	return newRoots;
}

void EditorSuite::MoveExtraSelection(const Vector3& delta)
{
	if ((delta.x == 0.0f && delta.y == 0.0f && delta.z == 0.0f) || extraSelection_.empty()) return;
	const std::vector<uint32_t> selected = SelectedIds();
	const auto hasSelectedAncestor = [&](const GameObject& obj) {
		for (int parent = obj.parentId; parent >= 0;) {
			if (std::find(selected.begin(), selected.end(), static_cast<uint32_t>(parent)) != selected.end()) return true;
			const GameObject* p = FindGameObjectById(static_cast<uint32_t>(parent), false);
			parent = p ? p->parentId : -1;
		}
		return false;
	};
	for (uint32_t id : extraSelection_) {
		GameObject* obj = FindGameObjectById(id, false);
		if (!obj || hasSelectedAncestor(*obj)) continue; // it moves with its parent
		// delta is in world units: into the space of this object's parent (turned or scaled parents move it the same way)
		const GameObject* parent = obj->parentId >= 0 ? FindGameObjectById(static_cast<uint32_t>(obj->parentId), false) : nullptr;
		const Vector3 local = parent ? TransformUtil::TransformDirection(delta, Mathematics::Inverse(parent->worldMatrix)) : delta;
		obj->translation = obj->translation + local;
	}
	isSceneDirty_ = true;
}

void EditorSuite::RotateScaleExtraSelection(const Vector3& eulerDelta, const Vector3& scaleRatio)
{
	const bool turned = eulerDelta.x != 0.0f || eulerDelta.y != 0.0f || eulerDelta.z != 0.0f;
	const bool scaled = scaleRatio.x != 1.0f || scaleRatio.y != 1.0f || scaleRatio.z != 1.0f;
	if ((!turned && !scaled) || extraSelection_.empty()) return;
	for (uint32_t id : extraSelection_) {
		GameObject* obj = FindGameObjectById(id, false);
		if (!obj) continue;
		// Each one around its own pivot, like the primary
		if (turned) {
			obj->rotation = obj->rotation + eulerDelta;
			obj->rotationQuat = Quaternion::FromEuler(obj->rotation);
		}
		if (scaled) obj->scale = { obj->scale.x * scaleRatio.x, obj->scale.y * scaleRatio.y, obj->scale.z * scaleRatio.z };
	}
	isSceneDirty_ = true;
}

bool EditorSuite::HierarchyFilterMatches(const GameObject& obj, HierarchyFilter filter)
{
	switch (filter) {
	case HierarchyFilter::Mesh: return obj.hasMesh;
	case HierarchyFilter::Prefab: return !obj.prefabSource.empty();
	case HierarchyFilter::Light:
		return obj.hasLight || obj.type == GameObjectType::DirectionalLight || obj.type == GameObjectType::PointLight || obj.type == GameObjectType::SpotLight;
	case HierarchyFilter::Camera: return obj.hasCamera || obj.type == GameObjectType::Camera;
	case HierarchyFilter::Vfx:
		return obj.type == GameObjectType::ParticleSystem || obj.components.Has(kGpuParticlesComponent) || obj.components.Has(kTrailComponent) ||
			obj.components.Has(kEffectTimingComponent) || obj.components.Has(kDecalComponent) || obj.components.Has(kScreenEffectComponent);
	case HierarchyFilter::UI:
		return obj.type == GameObjectType::Canvas || obj.type == GameObjectType::Sprite || obj.components.Has(kUIRectComponent) ||
			obj.components.Has(kUIImageComponent) || obj.components.Has(kUITextComponent) || obj.components.Has(kUIButtonComponent) ||
			obj.components.Has(kUIProgressBarComponent);
	default: return true;
	}
}

namespace {
	// Rotation is one key for prefab overrides (euler + quaternion are saved); multi-edit takes it per axis like position
	void SplitRotationKey(const SceneJson::Json& a, const SceneJson::Json& b, std::vector<std::string>& keys)
	{
		keys.erase(std::remove(keys.begin(), keys.end(), std::string("rotationQuat")), keys.end());
		const auto it = std::find(keys.begin(), keys.end(), std::string("rotation"));
		if (it == keys.end()) return;
		keys.erase(it);
		const SceneJson::Json* ra = SceneJson::Find(a, "rotation");
		const SceneJson::Json* rb = SceneJson::Find(b, "rotation");
		if (!ra || !rb || !ra->is_array() || !rb->is_array() || ra->size() != rb->size()) {
			keys.push_back("rotation");
			return;
		}
		for (size_t i = 0; i < ra->size(); ++i) {
			if ((*ra)[i] != (*rb)[i]) keys.push_back("rotation/" + std::to_string(i));
		}
	}
}

void EditorSuite::BeginMultiEdit()
{
	multiEdit_ = {};
	// Edit only: the other objects are rebuilt from JSON, which would restart running scripts in Play
	if (sceneState_ != EditorSceneState::Edit) return;
	const std::vector<uint32_t> ids = SelectedIds();
	if (ids.size() < 2) return;
	const GameObject* primary = FindGameObjectById(ids.front(), false);
	if (!primary) return;
	SceneJson::Json before;
	WriteGameObjectJson(*primary, &before);
	for (size_t i = 1; i < ids.size(); ++i) {
		const GameObject* other = FindGameObjectById(ids[i], false);
		if (!other) continue;
		SceneJson::Json json;
		WriteGameObjectJson(*other, &json);
		std::vector<std::string> keys;
		CollectPrefabOverrideKeys(before, json, false, keys);
		SplitRotationKey(before, json, keys);
		for (std::string& key : keys) {
			if (std::find(multiEdit_.mixed.begin(), multiEdit_.mixed.end(), key) == multiEdit_.mixed.end()) multiEdit_.mixed.push_back(std::move(key));
		}
	}
	multiEdit_.active = true;
	multiEdit_.sourceId = primary->id;
	multiEdit_.before = before.dump();
	deferUndoPush_ = true;
	undoPushDeferred_ = false;
}

bool EditorSuite::IsMixedInSelection(const std::string& key) const
{
	if (!multiEdit_.active) return false;
	for (const std::string& mixed : multiEdit_.mixed) {
		// "components/Trail" also covers its fields, "translation" all three axes
		if (mixed == key || key.rfind(mixed + "/", 0) == 0) return true;
	}
	return false;
}

void EditorSuite::EndMultiEdit()
{
	deferUndoPush_ = false;
	if (multiEdit_.active) {
		const MultiEditState state = std::move(multiEdit_);
		multiEdit_ = {};
		const GameObject* source = FindGameObjectById(state.sourceId, false);
		const std::optional<SceneJson::Json> before = SceneJson::Parse(state.before);
		if (source && before) {
			SceneJson::Json after;
			WriteGameObjectJson(*source, &after);
			std::vector<std::string> keys;
			CollectPrefabOverrideKeys(*before, after, false, keys);
			SplitRotationKey(*before, after, keys);
			keys.erase(std::remove(keys.begin(), keys.end(), std::string("name")), keys.end()); // renaming one does not rename all
			if (!keys.empty()) {
				bool changed = false;
				for (uint32_t id : SelectedIds()) {
					if (id == state.sourceId) continue;
					GameObject* target = FindGameObjectById(id, false);
					if (!target) continue;
					SceneJson::Json node;
					WriteGameObjectJson(*target, &node);
					const SceneJson::Json was = node;
					for (const std::string& key : keys) MergePrefabOverride(node, after, key);
					if (node == was) continue;
					// Rebuilt from its JSON like an undo step does (GPU objects come back when it is drawn)
					GameObject rebuilt;
					rebuilt.id = id;
					ReadGameObjectJson(&node, rebuilt);
					rebuilt.id = id;
					rebuilt.rotationQuat = Quaternion::FromEuler(rebuilt.rotation);
					// Keep what is alive (GPU objects, script instances, a playing voice), like the Play snapshot restore
					rebuilt.editObject3d = std::move(target->editObject3d);
					rebuilt.runtimeVoiceHandle = target->runtimeVoiceHandle;
					for (size_t k = 0; k < rebuilt.scripts.size() && k < target->scripts.size(); ++k) {
						if (rebuilt.scripts[k].className == target->scripts[k].className) rebuilt.scripts[k].instance = std::move(target->scripts[k].instance);
					}
					*target = std::move(rebuilt);
					changed = true;
				}
				if (changed) {
					isSceneDirty_ = true;
					RebuildHierarchyLinks();
					UpdateWorldMatrices();
					EnsureEditModeScriptInstances();
				}
			}
		}
	}
	if (undoPushDeferred_) {
		undoPushDeferred_ = false;
		PushUndoSnapshot();
	}
}
