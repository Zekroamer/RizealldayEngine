#include "EditorSuiteInternal.h"

// Layered effects (Effect Editor plan, Fase C): an effect is a prefab whose root has an "Effect Timing" component.
// Every object of the root's hierarchy with GPU Particles or a Trail is a layer. A layer uses its own Effect Timing
// when it has one (start delay, duration, pulse), else the root's. The pure timing rules are in EffectTiming.h.

void EditorSuite::RegisterEffectComponents()
{
	ComponentInfo& timing = RegisterDataComponent<EffectTimingComponent>(kEffectTimingComponent, "Rendering", {
		RIZE_FIELD(EffectTimingComponent, startDelay, ComponentFieldType::Float, 0.0f, 60.0f),
		RIZE_FIELD(EffectTimingComponent, duration, ComponentFieldType::Float, 0.0f, 600.0f),
		RIZE_FIELD(EffectTimingComponent, loop, ComponentFieldType::Bool, 0.0f, 0.0f),
		RIZE_FIELD(EffectTimingComponent, despawnWhenDone, ComponentFieldType::Bool, 0.0f, 0.0f),
		RIZE_FIELD(EffectTimingComponent, pulseBloom, ComponentFieldType::Float, 0.0f, 10.0f),
		RIZE_FIELD(EffectTimingComponent, pulseBlur, ComponentFieldType::Float, 0.0f, 1.0f),
		RIZE_FIELD(EffectTimingComponent, pulseShake, ComponentFieldType::Float, 0.0f, 2.0f),
		RIZE_FIELD(EffectTimingComponent, pulseSeconds, ComponentFieldType::Float, 0.01f, 5.0f) });
	for (ComponentField& field : timing.fields) {
		const std::string_view name = field.name;
		if (name == "duration") field.tooltip = "How long this layer emits. 0 = until the effect is removed.";
		else if (name == "loop") field.tooltip = "On the effect's root: start over when every layer stopped emitting.";
		else if (name == "despawnWhenDone") field.tooltip = "On the effect's root, in Play: remove the instance when its last particles died.";
		else if (name == "pulseBloom") field.tooltip = "Impact pulse fired when this layer starts: extra bloom, radial blur and camera shake.";
	}
#ifdef USE_IMGUI
	timing.drawExtra = [](EditorSuite& suite, GameObject&, ComponentData&) {
		if (ImGui::Button(TrId("Open Effect Editor"))) suite.showEffectEditor_ = true;
	};
#endif
}

uint32_t EditorSuite::EffectRootOf(uint32_t id)
{
	uint32_t root = 0;
	// A broken file can make a parent cycle: never take more steps than there are objects
	size_t steps = gameObjects_.size();
	for (const GameObject* obj = FindGameObjectById(id, false); obj && steps-- > 0; ) {
		if (obj->components.Has(kEffectTimingComponent)) root = obj->id;
		obj = obj->parentId >= 0 ? FindGameObjectById(static_cast<uint32_t>(obj->parentId), false) : nullptr;
	}
	return root;
}

namespace {
	struct EffectLayer {
		uint32_t id = 0;
		EffectLayerWindow window;
		const EffectTimingComponent* timing = nullptr; // the layer's own, or the root's
		GpuParticlesComponent* particles = nullptr;
		TrailComponent* trail = nullptr;
	};

	/// The layers of an effect: the root and its descendants that emit something or carry their own timing.
	/// The one place that decides what a layer is and how long it lasts (runtime and the Effect Editor lanes).
	std::vector<EffectLayer> CollectEffectLayers(EditorSuite& suite, uint32_t rootId)
	{
		std::vector<EffectLayer> layers;
		GameObject* root = suite.FindGameObjectById(rootId, false);
		const auto* rootTiming = root ? root->components.Get<EffectTimingComponent>(kEffectTimingComponent) : nullptr;
		if (!rootTiming) return layers;
		std::vector<uint32_t> ids = { rootId };
		std::unordered_set<uint32_t> seen = { rootId }; // a parent cycle must not grow the list forever
		for (size_t i = 0; i < ids.size(); ++i) {
			GameObject* obj = suite.FindGameObjectById(ids[i], false);
			if (!obj) continue;
			for (uint32_t child : obj->childrenIds) {
				if (seen.insert(child).second) ids.push_back(child);
			}
			EffectLayer layer{ obj->id };
			layer.particles = obj->components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
			layer.trail = obj->components.Get<TrailComponent>(kTrailComponent);
			const auto* own = obj->components.Get<EffectTimingComponent>(kEffectTimingComponent);
			if (!own && !layer.particles && !layer.trail) continue;
			layer.timing = own ? own : rootTiming;
			layer.window.startDelay = (std::max)(layer.timing->startDelay, 0.0f);
			layer.window.duration = (std::max)(layer.timing->duration, 0.0f);
			if (layer.particles) layer.window.tail = (std::max)(layer.particles->lifeMax, 0.0f);
			if (layer.trail) layer.window.tail = (std::max)(layer.window.tail, layer.trail->lifetime);
			layers.push_back(layer);
		}
		return layers;
	}
}

void EditorSuite::AdvanceEffectRoot(GameObject& root, float deltaTime, bool inPlay)
{
	auto* rootTiming = root.components.Get<EffectTimingComponent>(kEffectTimingComponent);
	if (!rootTiming || rootTiming->finished) return;
	const uint32_t rootId = root.id;

	const std::vector<EffectLayer> layers = CollectEffectLayers(*this, rootId);
	std::vector<EffectLayerWindow> windows;
	for (const EffectLayer& layer : layers) windows.push_back(layer.window);
	const float period = EffectLength(windows, !rootTiming->loop);

	const EffectClock clock = AdvanceEffect(rootTiming->time, deltaTime, period, rootTiming->loop);
	rootTiming->time = clock.time;
	if (clock.restarted) rootTiming->started.clear();

	for (const EffectLayer& layer : layers) {
		const EffectPhase phase = clock.finished ? EffectPhase::Done
			: EffectLayerPhase(layer.window.startDelay, layer.window.duration, rootTiming->time);
		const bool silenced = !inPlay && EffectLayerSilenced(layer.id); // Effect Editor mute / solo: preview only
		const int gate = (phase == EffectPhase::Emitting && !silenced) ? kEffectGateOn : kEffectGateOff;
		if (layer.particles) layer.particles->effectGate = gate;
		if (layer.trail) layer.trail->effectGate = gate;
		if (silenced) continue;
		const bool alreadyStarted = std::find(rootTiming->started.begin(), rootTiming->started.end(), layer.id) != rootTiming->started.end();
		if (phase == EffectPhase::Waiting || alreadyStarted || clock.finished) continue;
		rootTiming->started.push_back(layer.id);
		if (layer.particles && layer.particles->spawnBurst > 0) {
			layer.particles->burst = std::clamp(layer.particles->burst + layer.particles->spawnBurst, 0, (std::max)(layer.particles->capacity, 1));
		}
		const EffectTimingComponent& t = *layer.timing;
		const bool ownTiming = layer.timing != rootTiming || layer.id == rootId; // a layer without its own timing does not repeat the root's pulse
		if (ownTiming && (t.pulseBloom > 0.0f || t.pulseBlur > 0.0f || t.pulseShake > 0.0f)) {
			ImpactPulse pulse;
			pulse.bloomBoost = t.pulseBloom;
			pulse.radialBlur = t.pulseBlur;
			pulse.shake = t.pulseShake;
			pulse.seconds = t.pulseSeconds;
			TriggerImpactPulse(pulse);
		}
	}

	if (clock.finished) {
		rootTiming->finished = true;
		if (inPlay && rootTiming->despawnWhenDone) QueueDespawn(rootId);
	}
}

void EditorSuite::UpdateEffects(float deltaTime)
{
	const bool inPlay = sceneState_ != EditorSceneState::Edit || IsStandaloneMode();
	// Ids first: QueueDespawn and the timing never add objects, but a root found later may sit inside an earlier one
	std::vector<uint32_t> roots;
	for (const GameObject& obj : gameObjects_) {
		if (obj.isActive && obj.components.Has(kEffectTimingComponent) && EffectRootOf(obj.id) == obj.id) roots.push_back(obj.id);
	}
	for (uint32_t id : roots) {
		if (GameObject* root = FindGameObjectById(id, false)) AdvanceEffectRoot(*root, deltaTime, inPlay);
	}
}

void EditorSuite::ResetEffects()
{
	effectPreviewRoot_ = 0;
	effectPreviewPlaying_ = false;
	effectPreviewClock_ = 0.0;
	for (GameObject& obj : gameObjects_) {
		if (auto* t = obj.components.Get<EffectTimingComponent>(kEffectTimingComponent)) {
			t->time = 0.0f;
			t->finished = false;
			t->started.clear();
		}
		if (auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent)) p->effectGate = kEffectGateNone;
		if (auto* trail = obj.components.Get<TrailComponent>(kTrailComponent)) trail->effectGate = kEffectGateNone;
	}
}

void EditorSuite::StartEffectPreview(uint32_t rootId)
{
	ResetEffects();
	if (!FindGameObjectById(rootId, false) || EffectRootOf(rootId) != rootId) return;
	effectPreviewRoot_ = rootId;
	effectPreviewPlaying_ = true;
}

void EditorSuite::StopEffectPreview()
{
	ResetEffects();
}

void EditorSuite::UpdateEffectPreview(float realDeltaTime)
{
	if (effectPreviewRoot_ == 0) return;
	GameObject* root = FindGameObjectById(effectPreviewRoot_, false);
	if (!root || sceneState_ != EditorSceneState::Edit) {
		StopEffectPreview();
		return;
	}
	if (!effectPreviewPlaying_ || !std::isfinite(realDeltaTime) || realDeltaTime <= 0.0f) return;
	const float dt = realDeltaTime * std::clamp(effectPreviewSpeed_, 0.05f, 4.0f);
	effectPreviewClock_ += dt;
	AdvanceEffectRoot(*root, dt, false);
}

void EditorSuite::SetEffectPreviewMotion(EffectPreviewMotion motion, float radius, float cyclesPerSecond)
{
	effectPreviewMotion_ = (static_cast<int>(motion) >= 0 && motion < EffectPreviewMotion::Count) ? motion : EffectPreviewMotion::None;
	effectPreviewRadius_ = std::isfinite(radius) ? std::clamp(radius, 0.0f, 100.0f) : 0.0f;
	effectPreviewCycles_ = std::isfinite(cyclesPerSecond) ? std::clamp(cyclesPerSecond, 0.0f, 10.0f) : 0.0f;
}

uint32_t EditorSuite::CreateEffectFromTemplate(const std::string& name, const Vector3& position)
{
	if (std::find_if(std::begin(kEffectTemplates), std::end(kEffectTemplates), [&](const char* t) { return name == t; }) == std::end(kEffectTemplates)) return 0;

	const auto make = [&](const std::string& objectName, uint32_t parent) {
		GameObject& obj = CreateGameObject(objectName, GameObjectType::Empty);
		const uint32_t id = obj.id;
		if (parent != 0) ReparentGameObject(id, static_cast<int>(parent), false);
		if (GameObject* o = FindGameObjectById(id, false)) o->translation = parent != 0 ? Vector3{ 0.0f, 0.0f, 0.0f } : position;
		return id;
	};
	const auto timing = [&](uint32_t id) -> EffectTimingComponent* {
		GameObject* obj = FindGameObjectById(id, false);
		if (!obj || !AddComponentByName(*obj, kEffectTimingComponent)) return nullptr;
		return FindGameObjectById(id, false)->components.Get<EffectTimingComponent>(kEffectTimingComponent);
	};
	const auto particles = [&](uint32_t id, const char* preset) -> GpuParticlesComponent* {
		GameObject* obj = FindGameObjectById(id, false);
		if (!obj || !AddComponentByName(*obj, kGpuParticlesComponent)) return nullptr;
		auto* p = FindGameObjectById(id, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
		if (p) ApplyGpuParticlePreset(*p, preset);
		return p;
	};
	const auto burstOnly = [](GpuParticlesComponent* p, int count, int capacity) {
		if (!p) return;
		p->emitRate = 0.0f;
		p->spawnBurst = count;
		p->capacity = capacity;
	};

	const uint32_t root = make(name, 0);
	EffectTimingComponent* t = timing(root);
	if (!t) return 0;
	if (name == "Blank") {
		// One plain emitter to start from; more layers come from the Effect Editor's Add Layer
		if (GameObject* layer = FindGameObjectById(make("Particles", root), false)) AddComponentByName(*layer, kGpuParticlesComponent);
	} else if (name == "Hit Spark") {
		t->duration = 0.1f;
		t->pulseBloom = 0.4f;
		t->pulseShake = 0.03f;
		t->pulseSeconds = 0.15f;
		burstOnly(particles(make("Sparks", root), "Sparks"), 40, 200);
		if (GpuParticlesComponent* flash = particles(make("Flash", root), "Explosion")) {
			burstOnly(flash, 3, 16);
			flash->speedMin = flash->speedMax = 0.0f;
			flash->lifeMin = 0.08f;
			flash->lifeMax = 0.15f;
			flash->sizeStart = 1.2f;
			flash->sizeEnd = 0.0f;
		}
	} else if (name == "Explosion") {
		t->duration = 0.2f;
		t->pulseBloom = 1.5f;
		t->pulseBlur = 0.25f;
		t->pulseShake = 0.3f;
		t->pulseSeconds = 0.35f;
		burstOnly(particles(make("Fireball", root), "Explosion"), 150, 400);
		const uint32_t smoke = make("Smoke", root);
		particles(smoke, "Smoke");
		if (EffectTimingComponent* st = timing(smoke)) {
			st->startDelay = 0.1f;
			st->duration = 0.6f;
		}
		if (auto* p = FindGameObjectById(smoke, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent)) p->emitRate = 40.0f;
		burstOnly(particles(make("Shockwave", root), "Shockwave Ring"), 200, 400);
	} else if (name == "Magic Aura") {
		t->loop = true;
		t->despawnWhenDone = false;
		t->duration = 1.5f;
		particles(make("Aura", root), "Magic");
		burstOnly(particles(make("Pulse Ring", root), "Shockwave Ring"), 80, 200);
	} else if (name == "Slash Trail") {
		t->loop = true;
		t->despawnWhenDone = false;
		t->duration = 0.6f;
		GameObject* rootObj = FindGameObjectById(root, false);
		if (rootObj && AddComponentByName(*rootObj, kTrailComponent)) {
			if (auto* trail = FindGameObjectById(root, false)->components.Get<TrailComponent>(kTrailComponent)) {
				trail->lifetime = 0.35f;
				trail->widthStart = 0.4f;
				trail->widthEnd = 0.0f;
				trail->colorStart = { 0.5f, 0.9f, 1.0f, 1.0f };
				trail->colorEnd = { 0.2f, 0.4f, 1.0f, 0.0f };
				trail->intensity = 3.0f;
			}
		}
		if (GpuParticlesComponent* sparks = particles(make("Sparks", root), "Sparks")) sparks->emitRate = 60.0f;
	}

	RebuildHierarchyLinks();
	UpdateWorldMatrices();
	selectedObjectIndex_ = FindGameObjectIndexById(root);
	extraSelection_.clear();
	isSceneDirty_ = true;
	PushUndoSnapshot();
	return root;
}

Vector3 EditorSuite::NewEffectPosition() const
{
	const Matrix4x4 camWorld = Mathematics::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, editorCamera_.rotation, { 0.0f, 0.0f, 0.0f });
	const Vector3 forward = { camWorld.m[2][0], camWorld.m[2][1], camWorld.m[2][2] };
	constexpr float kDistance = 8.0f;
	return editorCamera_.translation + forward * kDistance;
}

uint32_t EditorSuite::AddEffectLayer(uint32_t rootId, EffectLayerKind kind)
{
	GameObject* root = FindGameObjectById(rootId, false);
	if (!root || EffectRootOf(rootId) != rootId) return 0;
	const std::string base = kind == EffectLayerKind::Trail ? "Trail" : "Particles";
	const auto taken = [&](const std::string& name) {
		for (uint32_t child : FindGameObjectById(rootId, false)->childrenIds) {
			if (const GameObject* c = FindGameObjectById(child, false); c && c->name == name) return true;
		}
		return false;
	};
	std::string name = base;
	for (int n = 2; taken(name); ++n) name = std::format("{} {}", base, n);

	const uint32_t id = CreateGameObject(name, GameObjectType::Empty).id;
	ReparentGameObject(id, static_cast<int>(rootId), false);
	GameObject* layer = FindGameObjectById(id, false);
	if (!layer) return 0;
	layer->translation = { 0.0f, 0.0f, 0.0f };
	AddComponentByName(*layer, kind == EffectLayerKind::Trail ? kTrailComponent : kGpuParticlesComponent);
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
	if (!layer || root == 0 || root == layerId) return 0;
	const Vector3 place = layer->translation;
	const std::vector<uint32_t> copies = DuplicateObjects({ layerId });
	if (copies.empty()) return 0;
	if (GameObject* copy = FindGameObjectById(copies.front(), false)) {
		copy->translation = place; // a layer copy sits where the original does (DuplicateObjects moves it aside)
		PushUndoSnapshot(); // merges with the duplicate's own step
	}
	return copies.front();
}

bool EditorSuite::DeleteEffectLayer(uint32_t layerId)
{
	const uint32_t root = FindGameObjectById(layerId, false) ? EffectRootOf(layerId) : 0;
	if (root == 0 || root == layerId) return false;
	effectMutedLayers_.erase(layerId);
	if (effectSoloLayer_ == layerId) effectSoloLayer_ = 0;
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

void EditorSuite::SetEffectLayerSolo(uint32_t layerId)
{
	effectSoloLayer_ = layerId;
}

bool EditorSuite::EffectLayerSilenced(uint32_t layerId) const
{
	return effectSoloLayer_ != 0 ? layerId != effectSoloLayer_ : effectMutedLayers_.count(layerId) > 0;
}

void EditorSuite::DrawEffectEditorWindow()
{
#ifdef USE_IMGUI
	ImGui::SetNextWindowSize(ImVec2(520.0f, 760.0f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin(TrId("Effect Editor"), &showEffectEditor_)) {
		ImGui::End();
		return;
	}
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) previewLastUsed_ = PreviewClaimant::EffectEditor;

	// New effect in front of the Scene camera: Blank (one plain emitter) or a template
	if (ImGui::BeginCombo(TrId("New Effect"), Tr("Choose..."))) {
		for (const char* name : kEffectTemplates) {
			if (ImGui::Selectable(Tr(name))) {
				if (const uint32_t id = CreateEffectFromTemplate(name, NewEffectPosition()); id != 0) StartEffectPreview(id);
			}
		}
		ImGui::EndCombo();
	}
	// After the combo: a new effect is the selection now
	const GameObject* selected = (selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size())) ? &gameObjects_[selectedObjectIndex_] : nullptr;
	const uint32_t rootId = selected ? EffectRootOf(selected->id) : 0;
	const uint32_t layerId = selected ? selected->id : 0; // the edited layer is the selection (Hierarchy, Scene view or a lane)
	if (rootId == 0) {
		ImGui::TextWrapped("%s", Tr("Select an effect (an object with Effect Timing, or one of its layers), or create one above: Blank starts with one plain emitter."));
		if (selected && ImGui::Button(TrId("Make Selected an Effect"))) {
			if (GameObject* obj = FindGameObjectById(selected->id, false)) AddComponentByName(*obj, kEffectTimingComponent);
		}
		if (effectPreviewRoot_ != 0) StopEffectPreview();
		ImGui::End();
		return;
	}
	GameObject* root = FindGameObjectById(rootId, false);
	auto* rootTiming = root ? root->components.Get<EffectTimingComponent>(kEffectTimingComponent) : nullptr;
	if (!rootTiming) {
		ImGui::End();
		return;
	}
	if (effectPreviewRoot_ != 0 && effectPreviewRoot_ != rootId) {
		StopEffectPreview(); // another effect got selected: its layers all show again
		effectMutedLayers_.clear();
		effectSoloLayer_ = 0;
	}
	const bool inEdit = sceneState_ == EditorSceneState::Edit;
	ImGui::TextUnformatted(std::format("{}: {}", Tr("Effect"), root->name).c_str());

	// Transport
	ImGui::BeginDisabled(!inEdit);
	const bool previewing = effectPreviewRoot_ == rootId;
	if (ImGui::Button(TrId(previewing && effectPreviewPlaying_ ? "Pause##FxPlay" : "Play##FxPlay"))) {
		if (!previewing) StartEffectPreview(rootId);
		else effectPreviewPlaying_ = !effectPreviewPlaying_;
	}
	ImGui::SameLine();
	if (ImGui::Button(TrId("Restart"))) StartEffectPreview(rootId);
	ImGui::SetItemTooltip("%s", Tr("From 0 s again: bursts and the impact pulse fire again"));
	ImGui::SameLine();
	if (ImGui::Button(TrId("Stop"))) StopEffectPreview();
	ImGui::EndDisabled();
	if (!inEdit) ImGui::TextDisabled("%s", Tr("The preview runs in Edit mode. In Play the effect runs on game time."));

	// Preview panel: only this effect, on a camera that orbits it
	if (EffectPanelPreviewActive()) {
		DrawOrbitPreviewImage("##EffectPreviewPanel", (std::min)(ImGui::GetContentRegionAvail().x, 260.0f), effectPanelView_,
			Tr("Only this effect. Drag to turn around it, mouse wheel to move closer."));
	} else if (inEdit && effectPreviewRoot_ == rootId) {
		ImGui::TextDisabled("%s", Tr(PreviewPausedReason(PreviewOwner())));
	} else if (inEdit && effectPreviewRoot_ != rootId) {
		ImGui::TextDisabled("%s", Tr("Press Play above to see the effect here."));
	}
	ImGui::SliderFloat(TrId("Speed"), &effectPreviewSpeed_, 0.1f, 2.0f, "%.2fx");
	bool changed = ImGui::Checkbox(TrId("Loop"), &rootTiming->loop);

	// Layers on a time line
	struct Lane { uint32_t id; std::string name; float start, end, tail; bool emitting; };
	std::vector<Lane> lanes;
	float timeline = 0.0f;
	std::vector<EffectLayerWindow> windows;
	std::string openEnded; // names of layers without a Duration
	for (const EffectLayer& layer : CollectEffectLayers(*this, rootId)) {
		const GameObject* obj = FindGameObjectById(layer.id, false);
		windows.push_back(layer.window);
		if (layer.window.duration <= 0.0f && obj) openEnded += (openEnded.empty() ? "" : ", ") + obj->name;
		const float duration = layer.window.duration > 0.0f ? layer.window.duration : 5.0f; // open-ended layers draw 5 s
		const int gate = layer.particles ? layer.particles->effectGate : (layer.trail ? layer.trail->effectGate : kEffectGateNone);
		const float start = layer.window.startDelay;
		lanes.push_back({ layer.id, obj ? obj->name : std::string(), start, start + duration, layer.window.tail, gate == kEffectGateOn });
		timeline = (std::max)(timeline, start + duration + layer.window.tail);
	}
	timeline = (std::max)(timeline, 0.1f);
	if (EffectLoopNeverRestarts(windows, rootTiming->loop)) {
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.75f, 0.3f, 1.0f));
		ImGui::TextWrapped("%s", std::format("{} {}", Tr("Loop never starts over: these layers have Duration 0 (they emit until the effect is removed). Give them a Duration:"), openEnded).c_str());
		ImGui::PopStyleColor();
	}
	ImGui::Spacing();
	ImGui::TextDisabled("%s", std::format("{}  {:.2f} / {:.2f} s", Tr("Layers"), rootTiming->time, timeline).c_str());
	const float laneHeight = ImGui::GetFrameHeight();
	const float nameWidth = 190.0f;
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const float width = (std::max)(ImGui::GetContentRegionAvail().x - nameWidth, 50.0f);
	uint32_t moveId = 0;
	int moveDirection = 0;
	uint32_t deleteId = 0;
	uint32_t duplicateId = 0;
	for (const Lane& lane : lanes) {
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const bool isSelected = layerId == lane.id;
		const bool silenced = EffectLayerSilenced(lane.id);
		ImGui::PushID(static_cast<int>(lane.id));
		bool visible = effectMutedLayers_.count(lane.id) == 0;
		if (ImGui::Checkbox("##Visible", &visible)) SetEffectLayerMuted(lane.id, !visible);
		ImGui::SetItemTooltip("%s", Tr("Show this layer in the preview. Only the preview: the saved effect does not change."));
		ImGui::SameLine(0.0f, 2.0f);
		const bool solo = effectSoloLayer_ == lane.id;
		if (solo) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.55f, 0.15f, 1.0f));
		if (ImGui::Button(TrId("Solo"), ImVec2(0.0f, laneHeight))) SetEffectLayerSolo(solo ? 0 : lane.id);
		if (solo) ImGui::PopStyleColor();
		ImGui::SetItemTooltip("%s", Tr("Preview only this layer. Click again to show every layer."));
		ImGui::SameLine(0.0f, 4.0f);
		const float nameRoom = (std::max)(nameWidth - (ImGui::GetCursorScreenPos().x - at.x) - 6.0f, 20.0f);
		if (silenced) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
		if (ImGui::Selectable(lane.name.c_str(), isSelected, 0, ImVec2(nameRoom, laneHeight))) {
			selectedObjectIndex_ = FindGameObjectIndexById(lane.id);
			extraSelection_.clear();
		}
		if (silenced) ImGui::PopStyleColor();
		ImGui::SetItemTooltip("%s", Tr("Click to edit this layer below. Right-click for Duplicate, Move and Delete."));
		if (ImGui::BeginPopupContextItem("##LayerMenu")) {
			const bool isRoot = lane.id == rootId; // the root is the effect itself: it stays
			if (ImGui::MenuItem(TrId("Duplicate"), nullptr, false, !isRoot)) duplicateId = lane.id;
			if (ImGui::MenuItem(TrId("Move Up"), nullptr, false, !isRoot)) { moveId = lane.id; moveDirection = -1; }
			if (ImGui::MenuItem(TrId("Move Down"), nullptr, false, !isRoot)) { moveId = lane.id; moveDirection = 1; }
			ImGui::Separator();
			if (ImGui::MenuItem(TrId("Delete"), nullptr, false, !isRoot)) deleteId = lane.id;
			ImGui::EndPopup();
		}
		ImGui::PopID();
		const float x0 = at.x + nameWidth;
		const auto x = [&](float seconds) { return x0 + width * std::clamp(seconds / timeline, 0.0f, 1.0f); };
		draw->AddRectFilled(ImVec2(x0, at.y + 2.0f), ImVec2(x0 + width, at.y + laneHeight - 2.0f), IM_COL32(40, 40, 46, 255));
		if (!silenced) {
			draw->AddRectFilled(ImVec2(x(lane.end), at.y + 6.0f), ImVec2(x(lane.end + lane.tail), at.y + laneHeight - 6.0f), IM_COL32(255, 150, 40, 70));
		}
		draw->AddRectFilled(ImVec2(x(lane.start), at.y + 3.0f), ImVec2((std::max)(x(lane.end), x(lane.start) + 2.0f), at.y + laneHeight - 3.0f),
			silenced ? IM_COL32(90, 90, 96, 200) : (lane.emitting ? IM_COL32(255, 170, 60, 255) : IM_COL32(200, 120, 40, 170)));
		const float cursor = x(rootTiming->time);
		draw->AddLine(ImVec2(cursor, at.y), ImVec2(cursor, at.y + laneHeight), IM_COL32(255, 255, 255, 220), 1.5f);
	}
	if (lanes.empty()) ImGui::TextDisabled("%s", Tr("No layers yet: add one below."));
	if (ImGui::Button(TrId("Add Layer"))) ImGui::OpenPopup("##AddLayer");
	ImGui::SetItemTooltip("%s", Tr("A new child of the effect that emits particles or draws a trail"));
	if (ImGui::BeginPopup("##AddLayer")) {
		if (ImGui::MenuItem(TrId("Particles"))) AddEffectLayer(rootId, EffectLayerKind::Particles);
		ImGui::SetItemTooltip("%s", Tr("GPU Particles: sparks, smoke, dust, magic. Pick their shape under Sprite."));
		if (ImGui::MenuItem(TrId("Trail"))) AddEffectLayer(rootId, EffectLayerKind::Trail);
		ImGui::SetItemTooltip("%s", Tr("A ribbon behind a moving object. Pick a Preview Motion to see it in Edit mode."));
		ImGui::EndPopup();
	}
	// After the loop: these change the object list the lanes were read from
	if (duplicateId != 0) DuplicateEffectLayer(duplicateId);
	if (moveId != 0) MoveGameObjectAmongSiblings(moveId, moveDirection);
	if (deleteId != 0) DeleteEffectLayer(deleteId);
	// The layer list may have changed the object list: look the effect up again
	root = FindGameObjectById(rootId, false);
	rootTiming = root ? root->components.Get<EffectTimingComponent>(kEffectTimingComponent) : nullptr;
	if (!rootTiming) {
		ImGui::End();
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
	const GameObject* selectedNow = (selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size())) ? &gameObjects_[selectedObjectIndex_] : nullptr;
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
		changed |= ImGui::DragFloat(TrId("Start Delay"), &own->startDelay, 0.01f, 0.0f, 60.0f, "%.2f s");
		changed |= ImGui::DragFloat(TrId("Duration"), &own->duration, 0.01f, 0.0f, 600.0f, "%.2f s");
		changed |= ImGui::DragFloat(TrId("Pulse Bloom"), &own->pulseBloom, 0.05f, 0.0f, 10.0f);
		changed |= ImGui::SliderFloat(TrId("Pulse Blur"), &own->pulseBlur, 0.0f, 1.0f);
		changed |= ImGui::DragFloat(TrId("Pulse Shake"), &own->pulseShake, 0.01f, 0.0f, 2.0f);
		changed |= ImGui::DragFloat(TrId("Pulse Seconds"), &own->pulseSeconds, 0.01f, 0.01f, 5.0f);
	} else if (ImGui::Button(TrId("Own Timing"))) {
		AddComponentByName(*layer, kEffectTimingComponent); // `layer` stays valid: adding a component moves no object
	}
	bool hasEmitter = false;
	for (const char* componentName : { kGpuParticlesComponent, kTrailComponent }) {
		if (!layer->components.Has(componentName)) continue;
		hasEmitter = true;
		if (const ComponentInfo* info = ComponentRegistry::Get().Find(componentName)) DrawDataComponentInspector(*layer, *info);
	}
	if (!pendingDataComponentRemoval_.empty()) { // the header's x / Remove Component, applied after drawing
		RemoveComponentByName(*layer, pendingDataComponentRemoval_);
		pendingDataComponentRemoval_.clear();
	}
	if (!hasEmitter && layer != root) {
		ImGui::TextDisabled("%s", Tr("This layer emits nothing yet."));
		if (ImGui::Button(TrId("Add Particles"))) AddComponentByName(*layer, kGpuParticlesComponent);
		ImGui::SameLine();
		if (ImGui::Button(TrId("Add Trail"))) AddComponentByName(*layer, kTrailComponent);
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
	ImGui::End();
#endif
}
