#include "EditorSuiteInternal.h"
#include "EffectLayerList.h"
#include "EffectTree.h"

// Effect Studio, left: the Node Tree (add, duplicate, reparent, rename, delete, show / solo) and the chosen node's timing

uint32_t EditorSuite::AddEffectLayer(uint32_t parentId, EffectLayerKind kind)
{
	if (!FindGameObjectById(parentId, false) || EffectRootOf(parentId) == 0) return 0;
	const char* const kBaseNames[] = { "Particles", "Trail", "Mesh", "Decal", "Empty", "Model", "Screen Effect" };
	const std::string base = kBaseNames[static_cast<int>(kind)];
	std::vector<std::string> siblings;
	for (uint32_t child : FindGameObjectById(parentId, false)->childrenIds) {
		if (const GameObject* c = FindGameObjectById(child, false)) siblings.push_back(c->name);
	}
	const std::string name = UniqueChildName(siblings, base);

	const uint32_t id = kind == EffectLayerKind::Mesh ? CreateCube(name).id : CreateGameObject(name, GameObjectType::Empty).id;
	ReparentGameObject(id, static_cast<int>(parentId), false);
	GameObject* layer = FindGameObjectById(id, false);
	if (!layer) return 0;
	layer->translation = { 0.0f, 0.0f, 0.0f };
	switch (kind) {
	case EffectLayerKind::Particles: AddComponentByName(*layer, kGpuParticlesComponent); break;
	case EffectLayerKind::Trail: AddComponentByName(*layer, kTrailComponent); break;
	case EffectLayerKind::Mesh: // a shape that grows, fades or dissolves over the effect: give it a mesh graph and a model
		AddComponentByName(*layer, kMeshMaterialComponent);
		AddComponentByName(*layer, kEffectCurvesComponent);
		break;
	case EffectLayerKind::Decal: // a mark on the ground that fades out
		AddComponentByName(*layer, kDecalComponent);
		AddComponentByName(*layer, kEffectCurvesComponent);
		break;
	case EffectLayerKind::Empty: // a transform only: its children move, turn and scale with it
		break;
	case EffectLayerKind::Screen: // a full-screen effect during the node (a flash, a shockwave, a colour shift) that can fade
		AddComponentByName(*layer, kScreenEffectComponent);
		AddComponentByName(*layer, kEffectCurvesComponent);
		break;
	case EffectLayerKind::Model: // particles that each draw a lit mesh (a cube until a model is chosen)
		if (AddComponentByName(*layer, kGpuParticlesComponent)) {
			if (auto* p = FindGameObjectById(id, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent)) {
				p->renderMode = static_cast<int>(ParticleRenderMode::Model);
				p->additive = false;
				p->sizeStart = 0.25f;
				p->sizeEnd = 0.1f;
				p->colorEnd.w = 1.0f; // solid pieces shrink away instead of fading
				p->emitRate = 20.0f;
			}
		}
		break;
	}
	layer = FindGameObjectById(id, false);
	RebuildHierarchyLinks();
	selectedObjectIndex_ = FindGameObjectIndexById(id);
	extraSelection_.clear();
	isSceneDirty_ = true;
	PushUndoSnapshot();
	return id;
}

uint32_t EditorSuite::DuplicateEffectLayer(uint32_t layerId)
{
	const GameObject* layer = FindGameObjectById(layerId, false);
	const uint32_t root = layer ? EffectRootOf(layerId) : 0;
	if (!layer || !CanDuplicateEffectNode(EffectTreeNodes(), root, layerId)) return 0;
	const Vector3 place = layer->translation;
	const std::vector<uint32_t> copies = DuplicateObjects({ layerId });
	if (copies.empty()) return 0;
	if (GameObject* copy = FindGameObjectById(copies.front(), false)) {
		copy->translation = place; // a layer copy sits where the original does (DuplicateObjects moves it aside)
		PushUndoSnapshot(); // merges with the duplicate's own step
	}
	return copies.front();
}

std::vector<EffectTreeNode> EditorSuite::EffectTreeNodes() const
{
	// The scene as the Node Tree sees it: each object's id and its children in order
	std::vector<EffectTreeNode> nodes;
	nodes.reserve(gameObjects_.size());
	for (const GameObject& obj : gameObjects_) nodes.push_back({ obj.id, obj.childrenIds });
	return nodes;
}

bool EditorSuite::ReparentEffectNode(uint32_t nodeId, uint32_t newParentId)
{
	const uint32_t root = FindGameObjectById(nodeId, false) ? EffectRootOf(nodeId) : 0;
	if (root == 0) return false;
	if (!CanReparentEffectNode(EffectTreeNodes(), root, nodeId, newParentId)) return false;
	undoMergeAllowed_ = false; // a drop is its own step
	return ReparentGameObject(nodeId, static_cast<int>(newParentId), true);
}

bool EditorSuite::RenameEffectNode(uint32_t nodeId, const std::string& name)
{
	GameObject* node = FindGameObjectById(nodeId, false);
	if (!node || name.empty() || EffectRootOf(nodeId) == 0) return false;
	if (node->name == name) return true;
	node->name = name;
	isSceneDirty_ = true;
	undoMergeAllowed_ = false;
	PushUndoSnapshot();
	return true;
}

bool EditorSuite::DeleteEffectLayer(uint32_t layerId)
{
	const uint32_t root = FindGameObjectById(layerId, false) ? EffectRootOf(layerId) : 0;
	const std::vector<EffectTreeNode> nodes = EffectTreeNodes();
	if (!CanDeleteEffectNode(nodes, root, layerId)) return false;
	for (const uint32_t gone : EffectSubtree(nodes, layerId)) { // its children go too: forget their preview state
		effectMutedLayers_.erase(gone);
		if (effectSoloLayer_ == gone) effectSoloLayer_ = 0;
	}
	selectedObjectIndex_ = FindGameObjectIndexById(root); // else the deleted selection empties the Effect Editor
	extraSelection_.clear();
	QueueDeleteGameObjectById(layerId); // removed with its children at the end of the frame, undoable
	return true;
}

void EditorSuite::SetEffectLayerMuted(uint32_t layerId, bool muted)
{
	if (muted) effectMutedLayers_.insert(layerId);
	else effectMutedLayers_.erase(layerId);
}

bool EditorSuite::EffectPreviewSilenced(uint32_t objectId) const
{
	if (effectSoloLayer_ == 0 && effectMutedLayers_.empty()) return false;
	if (sceneState_ != EditorSceneState::Edit || effectPreviewRoot_ == 0 || !EffectLayerSilenced(objectId)) return false;
	return const_cast<EditorSuite*>(this)->EffectRootOf(objectId) == effectPreviewRoot_; // solo leaves the rest of the scene alone
}

void EditorSuite::SetEffectLayerSolo(uint32_t layerId)
{
	effectSoloLayer_ = layerId;
}

bool EditorSuite::EffectLayerSilenced(uint32_t layerId) const
{
	return effectSoloLayer_ != 0 ? layerId != effectSoloLayer_ : effectMutedLayers_.count(layerId) > 0;
}

void EditorSuite::DrawEffectLayersPane()
{
#ifdef USE_IMGUI
	// Effect Studio, left: the effect, its transport, its layers on a time line and the chosen layer's timing

	// New effect asset: Blank (one plain emitter) or a template, written as a prefab and opened on its own
	ImGui::BeginDisabled(sceneState_ != EditorSceneState::Edit);
	if (ImGui::BeginCombo(TrId("New Effect"), Tr("Choose..."))) {
		for (const char* name : kEffectTemplates) {
			if (ImGui::Selectable(Tr(name))) CreateEffectAsset(name); // opens it and starts its preview
		}
		ImGui::EndCombo();
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("%s", Tr("Makes a new effect asset in Assets/Effects and opens it here. Place it in a scene with an Effect Player, or from a script with PlayEffect."));
	// After the combo: a new effect is the selection now
	const GameObject* selected = SelectedObject();
	const uint32_t rootId = selected ? EffectRootOf(selected->id) : 0;
	const uint32_t layerId = selected ? selected->id : 0; // the edited layer is the selection (Hierarchy, Scene view or a lane)
	if (rootId == 0) {
		// The project's effect assets (prefabs with Effect Timing, from the background scan)
		UpdateStudioPrefabScan();
		ImGui::SeparatorText(Tr("Effects in this project"));
		std::vector<std::string> effects;
		for (const auto& [key, prefab] : studioPrefabs_) {
			if (prefab.text.find(std::string("\"") + kEffectTimingComponent + "\"") != std::string::npos) effects.push_back(prefab.name);
		}
		std::sort(effects.begin(), effects.end());
		ImGui::BeginDisabled(sceneState_ != EditorSceneState::Edit);
		for (const std::string& name : effects) {
			if (ImGui::Selectable(std::format("{}##FxAsset", name).c_str()) && OpenEffectAsset(name)) {
				ImGui::EndDisabled();
				return; // Prefab Mode replaced the object list: `selected` is gone
			}
		}
		ImGui::EndDisabled();
		if (effects.empty()) ImGui::TextDisabled("%s", studioPrefabsScanned_ ? Tr("No effect assets yet: make one with New Effect.") : Tr("Counting..."));
		ImGui::Spacing();
		ImGui::TextWrapped("%s", Tr("Or select an effect in the scene (an object with Effect Timing, or one of its layers)."));
		if (selected && ImGui::Button(TrId("Make Selected an Effect"))) {
			if (GameObject* obj = FindGameObjectById(selected->id, false)) AddComponentByName(*obj, kEffectTimingComponent);
		}
		if (effectPreviewRoot_ != 0) StopEffectPreview();
		return;
	}
	GameObject* root = FindGameObjectById(rootId, false);
	auto* rootTiming = root ? root->components.Get<EffectTimingComponent>(kEffectTimingComponent) : nullptr;
	if (!rootTiming) {
		return;
	}
	if (effectPreviewRoot_ != 0 && effectPreviewRoot_ != rootId) {
		StopEffectPreview(); // another effect got selected: its layers all show again
		effectMutedLayers_.clear();
		effectSoloLayer_ = 0;
	}
	ImGui::TextUnformatted(std::format("{}: {}", Tr("Effect"), root->name).c_str());

	bool changed = false;
	// Nodes with a time window of their own (their show / solo and lanes)
	std::unordered_set<uint32_t> laneIds;
	for (const EffectLayer& entry : CollectEffectLayers(*this, rootId)) laneIds.insert(entry.id);
	const float laneHeight = ImGui::GetFrameHeight();
	const float nameWidth = ImGui::GetContentRegionAvail().x;
	// Node Tree: every object of the effect, indented under its parent (their lanes are in the timeline below)
	const std::vector<EffectTreeNode> treeNodes = EffectTreeNodes();
	const std::vector<EffectTreeRow> rows = BuildEffectTreeRows(treeNodes, rootId, effectTreeFolded_);
	// What a node draws (Effekseer's render types), shown as a coloured letter before its name
	struct NodeKind { const char* name; ImU32 color; };
	const auto kindOf = [](const GameObject& obj) -> NodeKind {
		if (const auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent)) {
			return p->DrawsModels() ? NodeKind{ "Model", IM_COL32(255, 220, 90, 255) } : NodeKind{ "Sprite", IM_COL32(255, 170, 60, 255) };
		}
		if (obj.components.Has(kTrailComponent)) return { "Ribbon", IM_COL32(120, 200, 255, 255) };
		if (obj.components.Has(kMeshMaterialComponent) || obj.hasMesh) return { "Mesh", IM_COL32(150, 230, 130, 255) };
		if (obj.components.Has(kDecalComponent)) return { "Decal", IM_COL32(220, 150, 230, 255) };
		if (obj.components.Has(kScreenEffectComponent)) return { "Screen", IM_COL32(110, 230, 220, 255) };
		return { "Empty", IM_COL32(150, 150, 160, 255) };
	};
	constexpr const char* kNodePayload = "RIZE_FX_NODE";
	uint32_t moveId = 0;
	int moveDirection = 0;
	uint32_t deleteId = 0;
	uint32_t duplicateId = 0;
	uint32_t reparentId = 0, reparentTo = 0;
	uint32_t addParent = 0;
	EffectLayerKind addKind = EffectLayerKind::Particles;
	const auto addMenu = [&](uint32_t parent) { // the render types a new node can have
		struct Entry { const char* label; EffectLayerKind kind; const char* tip; };
		static constexpr Entry kEntries[] = {
			{ "Sprite", EffectLayerKind::Particles, "GPU particles: sparks, smoke, dust, magic. Pick their shape under Sprite." },
			{ "Ribbon", EffectLayerKind::Trail, "A ribbon behind a moving node. Pick a Preview Motion to see it in Edit mode." },
			{ "Model", EffectLayerKind::Model, "Particles that each draw a lit 3D mesh and tumble: rocks, shards, leaves. Pick the mesh under Render." },
			{ "Mesh", EffectLayerKind::Mesh, "One 3D shape shown only during the node (a tornado funnel, a shockwave ring): pick its model and mesh graph." },
			{ "Decal", EffectLayerKind::Decal, "A mark projected on the ground during the node (a scorch, a magic circle) that can fade out." },
			{ "Screen", EffectLayerKind::Screen, "A full-screen effect during the node (a flash, a shockwave, a colour shift): pick a screen graph under Render. Shows in the Game view." },
			{ "Empty", EffectLayerKind::Empty, "Draws nothing: a point that moves, turns and scales the nodes under it." } };
		for (const Entry& entry : kEntries) {
			if (ImGui::MenuItem(TrId(entry.label))) {
				addParent = parent;
				addKind = entry.kind;
			}
			ImGui::SetItemTooltip("%s", Tr(entry.tip));
		}
	};
	const float soloWidth = ImGui::CalcTextSize(Tr("Solo")).x + ImGui::GetStyle().FramePadding.x * 2.0f;
	for (const EffectTreeRow& row : rows) {
		const GameObject* node = FindGameObjectById(row.id, false);
		if (!node) continue;
		const bool lane = laneIds.count(row.id) > 0;
		const bool isRoot = row.id == rootId; // the root is the effect itself: it stays
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const bool isSelected = layerId == row.id;
		const bool silenced = lane && EffectLayerSilenced(row.id);
		ImGui::PushID(static_cast<int>(row.id));
		// Preview-only show / solo, for nodes that draw something
		if (lane) {
			bool visible = effectMutedLayers_.count(row.id) == 0;
			if (ImGui::Checkbox("##Visible", &visible)) SetEffectLayerMuted(row.id, !visible);
			ImGui::SetItemTooltip("%s", Tr("Show this layer in the preview. Only the preview: the saved effect does not change."));
			ImGui::SameLine(0.0f, 2.0f);
			const bool solo = effectSoloLayer_ == row.id;
			if (solo) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.55f, 0.15f, 1.0f));
			if (ImGui::Button(TrId("Solo"), ImVec2(soloWidth, laneHeight))) SetEffectLayerSolo(solo ? 0 : row.id);
			if (solo) ImGui::PopStyleColor();
			ImGui::SetItemTooltip("%s", Tr("Preview only this layer. Click again to show every layer."));
		} else {
			ImGui::Dummy(ImVec2(ImGui::GetFrameHeight() + 2.0f + soloWidth, laneHeight));
		}
		ImGui::SameLine(0.0f, 4.0f + 12.0f * static_cast<float>(row.depth));
		// Fold arrow
		if (row.hasChildren) {
			const bool folded = effectTreeFolded_.count(row.id) > 0;
			if (ImGui::ArrowButton("##Fold", folded ? ImGuiDir_Right : ImGuiDir_Down)) {
				if (folded) effectTreeFolded_.erase(row.id);
				else effectTreeFolded_.insert(row.id);
			}
			ImGui::SetItemTooltip("%s", folded ? Tr("Show the nodes under this one") : Tr("Hide the nodes under this one"));
		} else {
			ImGui::Dummy(ImVec2(ImGui::GetFrameHeight(), laneHeight));
		}
		ImGui::SameLine(0.0f, 4.0f);
		// Render type: a coloured letter, the name in its tooltip
		const NodeKind kind = kindOf(*node);
		const char letter[2] = { isRoot ? '*' : kind.name[0], '\0' };
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(kind.color));
		ImGui::TextUnformatted(letter);
		ImGui::PopStyleColor();
		ImGui::SetItemTooltip("%s", isRoot ? Tr("The effect itself: its timing and loop") : Tr(kind.name));
		ImGui::SameLine(0.0f, 4.0f);
		const float nameRoom = (std::max)(nameWidth - (ImGui::GetCursorScreenPos().x - at.x) - 6.0f, 20.0f);
		if (effectRenamingNode_ == row.id) {
			// Typing a new name: Enter or clicking elsewhere keeps it, Esc drops it
			ImGui::SetNextItemWidth(nameRoom);
			if (effectRenameFocus_) {
				ImGui::SetKeyboardFocusHere();
				effectRenameFocus_ = false;
			}
			const bool done = ImGui::InputText("##Rename", effectRenameBuffer_, sizeof(effectRenameBuffer_), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
			if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
				effectRenamingNode_ = 0;
			} else if (done || ImGui::IsItemDeactivated()) {
				RenameEffectNode(row.id, effectRenameBuffer_);
				effectRenamingNode_ = 0;
			}
		} else {
			if (silenced) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			if (ImGui::Selectable(node->name.c_str(), isSelected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(nameRoom, laneHeight))) {
				selectedObjectIndex_ = FindGameObjectIndexById(row.id);
				extraSelection_.clear();
				if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
					effectRenamingNode_ = row.id;
					effectRenameFocus_ = true;
					strncpy_s(effectRenameBuffer_, node->name.c_str(), _TRUNCATE);
				}
			}
			if (silenced) ImGui::PopStyleColor();
			ImGui::SetItemTooltip("%s", Tr("Click to edit this node. Double-click to rename, drag onto another node to move it under that one, right-click for more."));
			// Drag onto another node: becomes its child (the root cannot move)
			if (!isRoot && ImGui::BeginDragDropSource()) {
				const uint32_t id = row.id;
				ImGui::SetDragDropPayload(kNodePayload, &id, sizeof(id));
				ImGui::TextUnformatted(node->name.c_str());
				ImGui::EndDragDropSource();
			}
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kNodePayload)) {
					reparentId = *static_cast<const uint32_t*>(payload->Data);
					reparentTo = row.id;
				}
				ImGui::EndDragDropTarget();
			}
		}
		if (ImGui::BeginPopupContextItem("##LayerMenu")) {
			if (ImGui::BeginMenu(TrId("Add Child"))) {
				addMenu(row.id);
				ImGui::EndMenu();
			}
			if (ImGui::MenuItem(TrId("Rename"))) {
				effectRenamingNode_ = row.id;
				effectRenameFocus_ = true;
				strncpy_s(effectRenameBuffer_, node->name.c_str(), _TRUNCATE);
			}
			if (ImGui::MenuItem(TrId("Duplicate"), nullptr, false, !isRoot)) duplicateId = row.id;
			if (ImGui::MenuItem(TrId("Move Up"), nullptr, false, !isRoot)) {
				moveId = row.id;
				moveDirection = -1;
			}
			if (ImGui::MenuItem(TrId("Move Down"), nullptr, false, !isRoot)) {
				moveId = row.id;
				moveDirection = 1;
			}
			if (ImGui::MenuItem(TrId("Move to Effect Root"), nullptr, false, !isRoot && node->parentId != static_cast<int>(rootId))) {
				reparentId = row.id;
				reparentTo = rootId;
			}
			ImGui::Separator();
			if (ImGui::MenuItem(TrId("Delete"), nullptr, false, !isRoot)) deleteId = row.id;
			ImGui::EndPopup();
		}
		ImGui::PopID();
	}
	if (rows.size() <= 1) ImGui::TextDisabled("%s", Tr("No layers yet: add one below."));
	if (ImGui::Button(TrId("Add Node"))) ImGui::OpenPopup("##AddLayer");
	ImGui::SetItemTooltip("%s", Tr("A new node under the selected one (or under the effect's root). Right-click a node for Add Child."));
	if (ImGui::BeginPopup("##AddLayer")) {
		addMenu(layerId != 0 && EffectRootOf(layerId) == rootId ? layerId : rootId);
		ImGui::EndPopup();
	}
	// After the loop: these change the object list the rows were read from
	if (addParent != 0) {
		effectTreeFolded_.erase(addParent); // show the new node
		AddEffectLayer(addParent, addKind);
	}
	if (reparentId != 0) ReparentEffectNode(reparentId, reparentTo);
	if (duplicateId != 0) DuplicateEffectLayer(duplicateId);
	if (moveId != 0) MoveGameObjectAmongSiblings(moveId, moveDirection);
	if (deleteId != 0) DeleteEffectLayer(deleteId);
	// The layer list may have changed the object list: look the effect up again
	root = FindGameObjectById(rootId, false);
	rootTiming = root ? root->components.Get<EffectTimingComponent>(kEffectTimingComponent) : nullptr;
	if (!rootTiming) {
		return;
	}

	// Preview motion: moves the picture only, so trails can be judged without Play
	ImGui::Spacing();
	int motion = static_cast<int>(effectPreviewMotion_);
	float radius = effectPreviewRadius_;
	float cycles = effectPreviewCycles_;
	bool motionChanged = false;
	if (ImGui::BeginCombo(TrId("Preview Motion"), Tr(kEffectPreviewMotionNames[motion]))) {
		for (int i = 0; i < static_cast<int>(EffectPreviewMotion::Count); ++i) {
			if (ImGui::Selectable(Tr(kEffectPreviewMotionNames[i]), i == motion)) {
				motion = i;
				motionChanged = true;
			}
		}
		ImGui::EndCombo();
	}
	ImGui::SetItemTooltip("%s", Tr("Moves the effect in the Scene view while previewing. The saved position does not change."));
	motionChanged |= ImGui::DragFloat(TrId("Motion Radius"), &radius, 0.05f, 0.0f, 20.0f);
	motionChanged |= ImGui::DragFloat(TrId("Rounds per Second"), &cycles, 0.01f, 0.0f, 5.0f);
	if (motionChanged) SetEffectPreviewMotion(static_cast<EffectPreviewMotion>(motion), radius, cycles);

	// The chosen layer: name, timing and its emitter, all here (the same fields as in the Inspector)
	const GameObject* selectedNow = SelectedObject();
	GameObject* layer = selectedNow && EffectRootOf(selectedNow->id) == rootId ? FindGameObjectById(selectedNow->id, false) : nullptr;
	if (!layer) layer = root;
	ImGui::SeparatorText(layer->name.c_str());
	char nameBuffer[128] = {};
	strncpy_s(nameBuffer, layer->name.c_str(), _TRUNCATE);
	if (ImGui::InputText(TrId("Name"), nameBuffer, sizeof(nameBuffer)) && nameBuffer[0] != '\0') {
		layer->name = nameBuffer;
		isSceneDirty_ = true;
	}
	if (ImGui::IsItemDeactivatedAfterEdit()) PushUndoSnapshot();
	if (auto* own = layer->components.Get<EffectTimingComponent>(kEffectTimingComponent)) {
		changed |= DragEffectSeconds(TrId("Start Delay"), own->startDelay, 60.0f);
		changed |= DragEffectSeconds(TrId("Duration"), own->duration, 600.0f);
		changed |= ImGui::DragFloat(TrId("Pulse Bloom"), &own->pulseBloom, 0.05f, 0.0f, 10.0f);
		changed |= ImGui::SliderFloat(TrId("Pulse Blur"), &own->pulseBlur, 0.0f, 1.0f);
		changed |= ImGui::DragFloat(TrId("Pulse Shake"), &own->pulseShake, 0.01f, 0.0f, 2.0f);
		changed |= ImGui::DragFloat(TrId("Pulse Seconds"), &own->pulseSeconds, 0.01f, 0.01f, 5.0f);
	} else if (ImGui::Button(TrId("Own Timing"))) {
		AddComponentByName(*layer, kEffectTimingComponent); // `layer` stays valid: adding a component moves no object
	}

	ImGui::Separator();
	if (ImGui::Button(TrId("Save as Prefab"))) {
		if (SavePrefab(rootId, root->name)) LogMessage("[Effect] Saved prefab " + root->name, 0);
	}
	ImGui::SetItemTooltip("%s", Tr("Scripts spawn it with InstantiatePrefab; every spawn plays the effect from the start."));
	if (changed) {
		isSceneDirty_ = true;
		PushUndoSnapshot();
	}
#endif
}
