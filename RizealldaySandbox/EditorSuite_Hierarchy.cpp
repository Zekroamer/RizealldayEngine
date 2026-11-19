#include "EditorSuiteInternal.h"

// Transform hierarchy: parentId (saved) is the source of truth, parentIndex / childrenIds / worldMatrix are derived.

void EditorSuite::RebuildHierarchyLinks()
{
	std::unordered_map<uint32_t, size_t> idToIndex;
	idToIndex.reserve(gameObjects_.size());
	for (size_t i = 0; i < gameObjects_.size(); ++i) {
		idToIndex[gameObjects_[i].id] = i;
	}

	for (auto& obj : gameObjects_) {
		obj.childrenIds.clear();
		obj.parentIndex = -1;
	}

	for (size_t i = 0; i < gameObjects_.size(); ++i) {
		GameObject& obj = gameObjects_[i];
		if (obj.parentId == -1) continue;

		auto it = idToIndex.find(static_cast<uint32_t>(obj.parentId));
		if (it == idToIndex.end() || it->second == i) {
			// Missing parent or self-parenting: treat as a root
			obj.parentId = -1;
			continue;
		}
		obj.parentIndex = static_cast<int>(it->second);
		gameObjects_[it->second].childrenIds.push_back(obj.id);
	}

	hierarchyCycleWarned_ = false;
}

void EditorSuite::UpdateWorldMatrices()
{
	const size_t count = gameObjects_.size();
	if (count == 0) return;

	std::unordered_map<uint32_t, size_t> idToIndex;
	idToIndex.reserve(count);
	for (size_t i = 0; i < count; ++i) {
		idToIndex[gameObjects_[i].id] = i;
	}

	// The Effect Editor's preview motion moves the previewed effect's picture, never its saved position
	const bool previewMotion = effectPreviewRoot_ != 0 && effectPreviewMotion_ != EffectPreviewMotion::None && sceneState_ == EditorSceneState::Edit;
	const Vector3 previewOffset = previewMotion
		? EffectPreviewOffset(effectPreviewMotion_, effectPreviewRadius_, effectPreviewCycles_, static_cast<float>(effectPreviewClock_))
		: Vector3{ 0.0f, 0.0f, 0.0f };

	enum class State : uint8_t { Unvisited, InProgress, Done };
	std::vector<State> state(count, State::Unvisited);
	bool cycleFound = false;

	// Resolves one object's world matrix (parents first); a cycle is broken by treating the object as a root
	auto resolve = [&](auto&& self, size_t index) -> void {
		GameObject& obj = gameObjects_[index];
		state[index] = State::InProgress;

		Matrix4x4 parentWorld = Mathematics::MakeIdentity4x4();
		bool hasParent = false;
		if (obj.parentId != -1) {
			auto it = idToIndex.find(static_cast<uint32_t>(obj.parentId));
			if (it != idToIndex.end() && it->second != index) {
				const size_t p = it->second;
				if (state[p] == State::InProgress) {
					cycleFound = true;
				} else {
					if (state[p] == State::Unvisited) self(self, p);
					parentWorld = gameObjects_[p].worldMatrix;
					hasParent = true;
					Matrix4x4 boneMatrix;
					if (!obj.components.Empty() && ResolveBoneAttachment(obj, gameObjects_[p], boneMatrix)) {
						parentWorld = Mathematics::Multiply(boneMatrix, parentWorld);
					}
				}
			}
		}

		// Effect Curves scale a layer while its effect plays; the saved scale does not change
		const float curveScale = effectLayerScale_.empty() ? 1.0f : EffectLayerScale(obj.id);
		const Vector3 scale{ obj.scale.x * curveScale, obj.scale.y * curveScale, obj.scale.z * curveScale };
		const Matrix4x4 local = TransformUtil::ComposeTRS(obj.translation, obj.rotationQuat, scale);
		obj.worldMatrix = hasParent ? Mathematics::Multiply(local, parentWorld) : local;
		if (previewMotion && obj.id == effectPreviewRoot_) { // its children follow through parentWorld
			obj.worldMatrix.m[3][0] += previewOffset.x;
			obj.worldMatrix.m[3][1] += previewOffset.y;
			obj.worldMatrix.m[3][2] += previewOffset.z;
		}
		state[index] = State::Done;
	};

	for (size_t i = 0; i < count; ++i) {
		if (state[i] == State::Unvisited) resolve(resolve, i);
	}

	if (cycleFound && !hierarchyCycleWarned_) {
		hierarchyCycleWarned_ = true;
		LogMessage("[Hierarchy] Parent cycle detected; the affected objects are treated as roots.", 1);
	}
}

bool EditorSuite::IsDescendantOf(uint32_t candidateId, uint32_t ancestorId) const
{
	if (candidateId == ancestorId) return false;

	std::unordered_map<uint32_t, int> parentOf;
	parentOf.reserve(gameObjects_.size());
	for (const auto& obj : gameObjects_) {
		parentOf[obj.id] = obj.parentId;
	}

	uint32_t current = candidateId;
	for (size_t step = 0; step <= gameObjects_.size(); ++step) {
		auto it = parentOf.find(current);
		if (it == parentOf.end() || it->second == -1) return false;
		current = static_cast<uint32_t>(it->second);
		if (current == ancestorId) return true;
	}
	return false; // Cycle guard
}

bool EditorSuite::ReparentGameObject(uint32_t childId, int newParentId, bool keepWorldTransform)
{
	GameObject* child = FindGameObjectById(childId, false);
	if (!child) {
		LogMessage("[Hierarchy] Reparent failed: object not found.", 1);
		return false;
	}

	if (newParentId != -1) {
		const uint32_t parentUid = static_cast<uint32_t>(newParentId);
		if (parentUid == childId) {
			LogMessage("[Hierarchy] Cannot parent an object to itself.", 1);
			return false;
		}
		if (!FindGameObjectById(parentUid, false)) {
			LogMessage("[Hierarchy] Reparent failed: parent not found.", 1);
			return false;
		}
		if (IsDescendantOf(parentUid, childId)) {
			LogMessage("[Hierarchy] Cannot parent an object to one of its own descendants.", 1);
			return false;
		}
	}

	if (child->parentId == newParentId) return true;

	if (keepWorldTransform) {
		UpdateWorldMatrices();
		Matrix4x4 newParentWorld = Mathematics::MakeIdentity4x4();
		if (newParentId != -1) {
			if (const GameObject* parent = FindGameObjectById(static_cast<uint32_t>(newParentId), false)) {
				newParentWorld = parent->worldMatrix;
			}
		}
		const Matrix4x4 local = Mathematics::Multiply(child->worldMatrix, Mathematics::Inverse(newParentWorld));
		Vector3 t{};
		Quaternion q = Quaternion::Identity();
		Vector3 s{};
		TransformUtil::Decompose(local, t, q, s);
		child->translation = t;
		child->rotationQuat = q;
		child->scale = s;
		child->rotation = q.ToEuler();
	}

	child->parentId = newParentId;
	RebuildHierarchyLinks();
	UpdateWorldMatrices();
	isSceneDirty_ = true;
	PushUndoSnapshot();
	return true;
}

bool EditorSuite::MoveGameObjectAmongSiblings(uint32_t id, int direction)
{
	const int index = FindGameObjectIndexById(id);
	if (index < 0 || direction == 0) return false;
	direction = direction < 0 ? -1 : 1;
	// The Hierarchy lists siblings in object-list order: the neighbour is the nearest object with the same parent
	const int parent = gameObjects_[index].parentId;
	int other = -1;
	for (int i = index + direction; i >= 0 && i < static_cast<int>(gameObjects_.size()); i += direction) {
		if (gameObjects_[i].parentId == parent) {
			other = i;
			break;
		}
	}
	if (other < 0) return false; // already first / last
	const uint32_t selectedId = (selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size()))
		? gameObjects_[selectedObjectIndex_].id : 0;
	auto at = [&](int i) { return gameObjects_.begin() + i; };
	if (direction < 0) std::rotate(at(other), at(index), at(index + 1));
	else std::rotate(at(index), at(index + 1), at(other + 1));
	RebuildHierarchyLinks();
	selectedObjectIndex_ = selectedId ? FindGameObjectIndexById(selectedId) : -1;
	isSceneDirty_ = true;
	PushUndoSnapshot();
	return true;
}

void EditorSuite::GetWorldTRS(const GameObject& obj, Vector3& t, Quaternion& q, Vector3& s) const
{
	if (obj.parentId == -1) {
		t = obj.translation;
		q = obj.rotationQuat;
		s = obj.scale;
		return;
	}
	TransformUtil::Decompose(obj.worldMatrix, t, q, s);
}
