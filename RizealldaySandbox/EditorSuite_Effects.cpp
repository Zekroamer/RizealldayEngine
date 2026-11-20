#include "EditorSuiteInternal.h"
#include "CurveKeyEditor.h"
#include "EffectTree.h"
#include "Terrain.h"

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
	ComponentInfo& curves = RegisterDataComponent<EffectCurvesComponent>(kEffectCurvesComponent, "Rendering", {
		RIZE_FIELD(EffectCurvesComponent, scale, ComponentFieldType::Text, 0.0f, 0.0f),
		RIZE_FIELD(EffectCurvesComponent, opacity, ComponentFieldType::Text, 0.0f, 0.0f),
		RIZE_FIELD(EffectCurvesComponent, parameter, ComponentFieldType::Text, 0.0f, 0.0f),
		RIZE_FIELD(EffectCurvesComponent, parameterKeys, ComponentFieldType::Text, 0.0f, 0.0f) });
	for (ComponentField& field : curves.fields) field.hidden = true; // drawn as curves below
#ifdef USE_IMGUI
	curves.drawExtra = [](EditorSuite& suite, GameObject& obj, ComponentData& data) {
		auto& c = *static_cast<EffectCurvesComponent*>(data.Data());
		ImGui::TextDisabled("%s", Tr("Over the layer's time: 0 = it starts, 1 = it stops (its Effect Timing)."));
		const auto curve = [&](const char* title, char* text, size_t capacity, int channels, bool gradient) {
			ImGui::PushID(title);
			bool used = text[0] != '\0';
			if (ImGui::Checkbox(Tr(title), &used)) {
				strncpy_s(text, capacity, used ? (channels == 1 ? "0:1;1:1" : "0:1 1 1 1;1:1 1 1 1") : "", _TRUNCATE);
				suite.isSceneDirty_ = true;
				suite.PushUndoSnapshot();
			}
			if (used) {
				std::vector<GraphKey> keys = ParseCurveKeys(text);
				bool finished = false;
				if (DrawCurveKeys(keys, gradient, finished, Tr("Time: 0 = the layer starts, 1 = it stops"))) {
					strncpy_s(text, capacity, FormatCurveKeys(keys, channels).c_str(), _TRUNCATE);
					suite.isSceneDirty_ = true;
				}
				if (finished) suite.PushUndoSnapshot();
			}
			ImGui::PopID();
		};
		curve("Scale", c.scale, sizeof(c.scale), 1, false);
		if (obj.components.Has(kDecalComponent)) curve("Opacity", c.opacity, sizeof(c.opacity), 1, false);
		// A Graph parameter of the object's own graph
		std::vector<GraphParameter> parameters;
		if (const auto* m = obj.components.Get<MeshMaterialComponent>(kMeshMaterialComponent); m && m->graph[0] != '\0') {
			if (const EffectMaterialEntry* e = suite.GetMeshMaterial(m->graph); e && e->ok) parameters = e->parameters;
		}
		if (const auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent); p && p->graph[0] != '\0') {
			if (const EffectMaterialEntry* e = suite.GetParticleGraph(p->graph); e && e->ok) parameters.insert(parameters.end(), e->parameters.begin(), e->parameters.end());
		}
		if (!parameters.empty()) {
			if (ImGui::BeginCombo(TrId("Graph Parameter"), c.parameter[0] != '\0' ? c.parameter : Tr("(none)"))) {
				if (ImGui::Selectable(Tr("(none)"), c.parameter[0] == '\0')) {
					c.parameter[0] = c.parameterKeys[0] = '\0';
					suite.PushUndoSnapshot();
				}
				for (const GraphParameter& gp : parameters) {
					if (!ImGui::Selectable(gp.name.c_str(), gp.name == c.parameter)) continue;
					strncpy_s(c.parameter, gp.name.c_str(), _TRUNCATE);
					strncpy_s(c.parameterKeys, FormatCurveKeys({ { 0.0f, gp.value }, { 1.0f, gp.value } }, gp.type == PinType::Float ? 1 : 4).c_str(), _TRUNCATE);
					suite.isSceneDirty_ = true;
					suite.PushUndoSnapshot();
				}
				ImGui::EndCombo();
			}
			ImGui::SetItemTooltip("%s", Tr("A parameter of this object's graph that follows the curve below (dissolve amount, glow, colour)."));
			if (c.parameter[0] != '\0') {
				const auto known = std::find_if(parameters.begin(), parameters.end(), [&](const GraphParameter& gp) { return gp.name == c.parameter; });
				const bool colour = known != parameters.end() && known->type == PinType::Float4;
				std::vector<GraphKey> keys = ParseCurveKeys(c.parameterKeys);
				if (keys.empty()) keys.push_back({ 0.0f, { 0.0f, 0.0f, 0.0f, 0.0f } });
				bool finished = false;
				if (DrawCurveKeys(keys, colour, finished, Tr("Time: 0 = the layer starts, 1 = it stops"))) {
					const int channels = known != parameters.end() && known->type == PinType::Float ? 1 : 4;
					strncpy_s(c.parameterKeys, FormatCurveKeys(keys, channels).c_str(), _TRUNCATE);
					suite.isSceneDirty_ = true;
				}
				if (finished) suite.PushUndoSnapshot();
			}
		} else {
			ImGui::TextDisabled("%s", Tr("Give this object a Mesh Material or GPU Particles graph with parameters to drive one here."));
		}
	};
#endif
	for (ComponentField& field : timing.fields) {
		const std::string_view name = field.name;
		if (name == "duration") field.tooltip = "How long this layer emits. 0 = until the effect is removed.";
		else if (name == "loop") field.tooltip = "On the effect's root: start over when every layer stopped emitting.";
		else if (name == "despawnWhenDone") field.tooltip = "On the effect's root, in Play: remove the instance when its last particles died.";
		else if (name == "pulseBloom") field.tooltip = "Impact pulse fired when this layer starts: extra bloom, radial blur and camera shake.";
	}
#ifdef USE_IMGUI
	timing.drawExtra = [](EditorSuite& suite, GameObject&, ComponentData&) {
		if (ImGui::Button(TrId("Open Effect Studio"))) suite.showEffectEditor_ = true;
	};
#endif

	ComponentInfo& player = RegisterDataComponent<EffectPlayerComponent>(kEffectPlayerComponent, "Rendering", {
		ComponentField{ "effect", ComponentFieldType::Asset, offsetof(EffectPlayerComponent, effect), sizeof(EffectPlayerComponent::effect), 0.0f, 0.0f,
			"Effect asset (an effect prefab, .prefab.json). Drop one from the Project panel." },
		ComponentField{ "playOnStart", ComponentFieldType::Bool, offsetof(EffectPlayerComponent, playOnStart), sizeof(bool), 0.0f, 0.0f,
			"In Play: the effect starts when this object does" },
		ComponentField{ "loop", ComponentFieldType::Bool, offsetof(EffectPlayerComponent, loop), sizeof(bool), 0.0f, 0.0f,
			"Starts over instead of ending" },
		ComponentField{ "despawnWhenDone", ComponentFieldType::Bool, offsetof(EffectPlayerComponent, despawnWhenDone), sizeof(bool), 0.0f, 0.0f,
			"Removes the effect's instance once it ended (not while it loops)" } });
#ifdef USE_IMGUI
	player.drawExtra = [](EditorSuite& suite, GameObject&, ComponentData& data) {
		const auto& p = *static_cast<const EffectPlayerComponent*>(data.Data());
		const std::string name = EffectPrefabName(p.effect);
		ImGui::BeginDisabled(name.empty() || suite.sceneState_ != EditorSceneState::Edit);
		if (ImGui::Button(TrId("Edit Effect"))) suite.OpenEffectAsset(name);
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("%s", Tr("Opens the effect asset in the Effect Studio (Prefab Mode)"));
	};
#endif
}

void EditorSuite::UpdateEffectPlayers()
{
	if (sceneState_ == EditorSceneState::Edit && !IsStandaloneMode()) return;
	// Players that start now (ids first: spawning moves gameObjects_)
	struct Start { uint32_t player; std::string effect; bool loop; bool despawn; };
	std::vector<Start> starts;
	for (GameObject& obj : gameObjects_) {
		auto* p = obj.isActive ? obj.components.Get<EffectPlayerComponent>(kEffectPlayerComponent) : nullptr;
		if (!p || p->played || !p->playOnStart) continue;
		p->played = true;
		if (std::string name = EffectPrefabName(p->effect); !name.empty()) starts.push_back({ obj.id, std::move(name), p->loop, p->despawnWhenDone });
	}
	for (const Start& s : starts) {
		// A pooled player that comes back still has its old instance: restart that one
		uint32_t instance = 0;
		for (const GameObject& obj : gameObjects_) {
			if (obj.parentId == static_cast<int>(s.player) && obj.prefabSource == s.effect && obj.components.Has(kEffectTimingComponent)) instance = obj.id;
		}
		if (instance == 0) {
			const GameObject* player = FindGameObjectById(s.player, false);
			if (!player) continue;
			Vector3 at;
			Quaternion q;
			Vector3 scale;
			GetWorldTRS(*player, at, q, scale);
			instance = InstantiatePrefabNow(s.effect, at);
			if (instance == 0) {
				LogMessage("[Effect Player] Effect asset not found: " + s.effect, 1);
				continue;
			}
			ReparentGameObject(instance, static_cast<int>(s.player), false);
			if (GameObject* inst = FindGameObjectById(instance, false)) inst->translation = { 0.0f, 0.0f, 0.0f };
		}
		GameObject* inst = FindGameObjectById(instance, false);
		if (auto* t = inst ? inst->components.Get<EffectTimingComponent>(kEffectTimingComponent) : nullptr) {
			t->loop = s.loop;
			t->despawnWhenDone = s.despawn; // off: the player keeps it (it goes with the player)
			t->time = 0.0f;
			t->finished = false;
			t->started.clear();
		}
	}
}

std::string EditorSuite::CreateEffectAsset(const std::string& templateName)
{
	if (sceneState_ != EditorSceneState::Edit) return {};
	if (prefabMode_.active) {
		if (isSceneDirty_) SavePrefabMode(); // the prefab open until now keeps its edits
		ClosePrefabMode();
	}
	std::string name = templateName == "Blank" ? std::string("New Effect") : templateName;
	for (int i = 2; HasPrefab(name); ++i) name = std::format("{} {}", templateName == "Blank" ? "New Effect" : templateName, i);
	// Built in the scene, saved as a prefab, then every step undone: the scene and its undo history stay as they were
	const size_t undoBefore = undoCommands_.size();
	std::vector<UndoCommand> redoBefore = redoCommands_;
	const bool dirtyBefore = isSceneDirty_;
	const uint32_t root = CreateEffectFromTemplate(templateName, { 0.0f, 0.0f, 0.0f });
	if (GameObject* obj = root != 0 ? FindGameObjectById(root, false) : nullptr) obj->name = name;
	const bool saved = root != 0 && SavePrefab(root, name);
	while (undoCommands_.size() > undoBefore) Undo();
	redoCommands_ = std::move(redoBefore);
	isSceneDirty_ = dirtyBefore;
	if (!saved) return {};
	// Effect assets live next to their graphs in Assets/Effects (prefabs are found by file name wherever they are)
	if (!currentProjectRoot_.empty()) {
		const std::filesystem::path from = ResolvePrefabFile(name);
		MoveAssetAndUpdateReferences(from.string(), (currentProjectRoot_ / "Assets" / "Effects" / from.filename()).string());
	}
	OpenEffectAsset(name);
	return name;
}

bool EditorSuite::OpenEffectAsset(const std::string& prefabName)
{
	if (!OpenPrefabMode(prefabName)) return false;
	// Select the first layer that emits (its settings and graph tabs show at once), else the root:
	// the root's timing is already on the left, so a selected root leaves the middle empty
	selectedObjectIndex_ = -1;
	for (size_t i = 0; i < gameObjects_.size(); ++i) {
		const GameObject& obj = gameObjects_[i];
		const bool emits = obj.components.Has(kGpuParticlesComponent) || obj.components.Has(kTrailComponent) || obj.components.Has(kMeshMaterialComponent);
		const bool isRoot = obj.components.Has(kEffectTimingComponent) && EffectRootOf(obj.id) == obj.id;
		if (emits && EffectRootOf(obj.id) != 0) {
			selectedObjectIndex_ = static_cast<int>(i);
			break;
		}
		if (isRoot && selectedObjectIndex_ < 0) selectedObjectIndex_ = static_cast<int>(i);
	}
	extraSelection_.clear();
	showEffectEditor_ = true;
	if (selectedObjectIndex_ >= 0) StartEffectPreview(EffectRootOf(gameObjects_[selectedObjectIndex_].id));
	return true;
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
		MeshMaterialComponent* mesh = nullptr;
		EffectCurvesComponent* curves = nullptr;
		bool shown = false; // a mesh or decal the layer's window shows and hides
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
			layer.mesh = obj->components.Get<MeshMaterialComponent>(kMeshMaterialComponent);
			layer.curves = obj->components.Get<EffectCurvesComponent>(kEffectCurvesComponent);
			const bool decal = obj->components.Has(kDecalComponent);
			layer.shown = obj->id != rootId && (decal || (obj->hasMesh && (layer.mesh || layer.curves)));
			const auto* own = obj->components.Get<EffectTimingComponent>(kEffectTimingComponent);
			if (!own && !layer.particles && !layer.trail && !layer.shown && !layer.curves) continue;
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
		if (layer.shown) {
			if (gate == kEffectGateOn) effectHiddenLayers_.erase(layer.id);
			else effectHiddenLayers_.insert(layer.id);
		}
		// Values over the layer's own time (0 = it starts, 1 = it stops)
		const float progress = EffectLayerProgress(layer.window.startDelay, layer.window.duration, rootTiming->time);
		if (layer.curves) {
			if (const auto keys = ParseCurveKeys(layer.curves->scale); !keys.empty()) effectLayerScale_[layer.id] = SampleCurveKeys(keys, progress).x;
			if (const auto keys = ParseCurveKeys(layer.curves->opacity); !keys.empty()) effectLayerOpacity_[layer.id] = SampleCurveKeys(keys, progress).x;
			if (layer.curves->parameter[0] != '\0') {
				if (const auto keys = ParseCurveKeys(layer.curves->parameterKeys); !keys.empty() && SetEffectParameter(layer.id, layer.curves->parameter, SampleCurveKeys(keys, progress))) {
					effectCurveOverrides_.insert(layer.id);
				}
			}
		}
		// A VAT on a mesh layer plays on the effect's clock, from the layer's start
		if (layer.mesh) {
			layer.mesh->vatStarted = true;
			layer.mesh->vatPlaying = false;
			layer.mesh->vatTime = (std::max)(rootTiming->time - layer.window.startDelay, 0.0f);
		}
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
	// Layers look as saved again: shown, unscaled, their graph parameters back to the object's values
	effectHiddenLayers_.clear();
	effectLayerScale_.clear();
	effectLayerOpacity_.clear();
	for (uint32_t id : effectCurveOverrides_) effectParameterOverrides_.erase(id);
	effectCurveOverrides_.clear();
}

void EditorSuite::StartEffectPreview(uint32_t rootId)
{
	ResetEffects();
	effectPreviewTarget_ = -1.0f;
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
	effectPreviewStep_ = 0.0f;
	if (effectPreviewRoot_ == 0) return;
	GameObject* root = FindGameObjectById(effectPreviewRoot_, false);
	if (!root || sceneState_ != EditorSceneState::Edit) {
		StopEffectPreview();
		return;
	}
	if (!effectPreviewPlaying_ || !std::isfinite(realDeltaTime) || realDeltaTime <= 0.0f) return;
	float dt = realDeltaTime * std::clamp(effectPreviewSpeed_, 0.05f, 4.0f);
	if (effectPreviewTarget_ >= 0.0f) {
		// Seeking: steps as large as the particles can take (0.1 s), up to the playhead, then pause there
		const auto* timing = root->components.Get<EffectTimingComponent>(kEffectTimingComponent);
		const float left = timing ? effectPreviewTarget_ - timing->time : 0.0f;
		dt = std::clamp(left, 0.0f, 0.1f);
		if (left <= 1e-4f) {
			effectPreviewTarget_ = -1.0f;
			effectPreviewPlaying_ = false;
			return;
		}
	}
	effectPreviewStep_ = dt;
	effectPreviewClock_ += dt;
	AdvanceEffectRoot(*root, dt, false);
}

void EditorSuite::SeekEffectPreview(uint32_t rootId, float time)
{
	GameObject* root = FindGameObjectById(rootId, false);
	const auto* timing = root ? root->components.Get<EffectTimingComponent>(kEffectTimingComponent) : nullptr;
	if (!timing || !std::isfinite(time) || EffectRootOf(rootId) != rootId) return;
	// Particles cannot run backwards: an earlier time plays the effect again from 0
	if (effectPreviewRoot_ != rootId || time < timing->time) StartEffectPreview(rootId);
	effectPreviewTarget_ = (std::max)(time, 0.0f);
	effectPreviewPlaying_ = true;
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
	} else if (name == "Firework") {
		// Rockets fly up; a trail follows each one and a burst of sparks comes out of each at the end of its flight
		t->loop = true;
		t->despawnWhenDone = false;
		t->duration = 2.0f;
		const uint32_t rocketsId = make("Rockets", root);
		if (GpuParticlesComponent* rockets = particles(rocketsId, "Sparks")) {
			rockets->emitRate = 2.0f;
			rockets->capacity = 16;
			rockets->speedMin = 8.0f;
			rockets->speedMax = 10.0f;
			rockets->spreadDegrees = 12.0f;
			rockets->direction = { 0.0f, 1.0f, 0.0f };
			rockets->gravity = { 0.0f, -4.0f, 0.0f };
			rockets->drag = 0.0f;
			rockets->lifeMin = 1.3f;
			rockets->lifeMax = 1.5f;
			rockets->sizeStart = 0.18f;
			rockets->sizeEnd = 0.12f;
			rockets->colorStart = { 1.0f, 0.9f, 0.7f, 1.0f };
			rockets->colorEnd = { 1.0f, 0.7f, 0.4f, 1.0f };
			rockets->intensity = 3.0f;
			rockets->stretchFactor = 0.15f;
		}
		const auto child = [&](const char* childName, uint32_t parentId) -> GpuParticlesComponent* {
			GpuParticlesComponent* c = particles(make(childName, parentId), "Sparks");
			if (c) c->spawnFromParent = true;
			return c;
		};
		if (GpuParticlesComponent* trail = child("Trail", rocketsId)) {
			trail->emitRate = 90.0f;
			trail->capacity = 200;
			trail->speedMin = 0.0f;
			trail->speedMax = 0.3f;
			trail->spreadDegrees = 180.0f;
			trail->gravity = { 0.0f, -1.0f, 0.0f };
			trail->lifeMin = 0.3f;
			trail->lifeMax = 0.5f;
			trail->sizeStart = 0.08f;
			trail->sizeEnd = 0.0f;
			trail->colorStart = { 1.0f, 0.6f, 0.2f, 1.0f };
			trail->colorEnd = { 0.8f, 0.2f, 0.05f, 0.0f };
			trail->intensity = 2.0f;
			trail->parentAgeMin = 0.0f; // all along the way
		}
		if (GpuParticlesComponent* burst = child("Burst", rocketsId)) {
			burst->emitRate = 1500.0f;
			burst->capacity = 3000;
			burst->speedMin = 2.5f;
			burst->speedMax = 4.0f;
			burst->spreadDegrees = 180.0f;
			burst->gravity = { 0.0f, -2.5f, 0.0f };
			burst->drag = 0.6f;
			burst->lifeMin = 0.9f;
			burst->lifeMax = 1.5f;
			burst->sizeStart = 0.12f;
			burst->sizeEnd = 0.0f;
			burst->colorStart = { 1.0f, 0.45f, 0.95f, 1.0f };
			burst->colorEnd = { 0.4f, 0.6f, 1.0f, 0.0f };
			burst->intensity = 3.0f;
			burst->stretchFactor = 0.2f;
			burst->parentAgeMin = 0.93f; // the end of the flight: one burst per rocket
			burst->inheritVelocity = 0.2f;
		}
	} else if (name == "Tornado") {
		// A wind funnel (a model with the Tornado Wind mesh graph), a smaller one inside turned and faster,
		// debris that spins up (Tornado Debris particle graph) and dust on the ground. Without a project: empty funnels.
		t->loop = true;
		t->despawnWhenDone = false;
		t->duration = 4.0f;
		std::string model;
		if (!currentProjectRoot_.empty()) {
			model = "Assets/Models/TornadoFunnel.obj";
			const std::filesystem::path file = currentProjectRoot_ / std::filesystem::path(model);
			std::error_code ec;
			std::filesystem::create_directories(file.parent_path(), ec);
			if (!std::filesystem::exists(file, ec) && !WriteProjectFile(file, BuildFunnelObj(48, 24, 4.0f, 0.25f, 1.6f))) model.clear();
			if (!model.empty()) AssetDb().Refresh();
		}
		const std::string wind = model.empty() ? std::string() : CreateGraphFile(GraphKind::Mesh, "Tornado Wind", "Tornado Wind");
		struct Funnel { const char* name; Vector3 scale; float yaw; const char* parameters; };
		for (const Funnel& funnel : { Funnel{ "Funnel", { 1.0f, 1.0f, 1.0f }, 0.0f, "" }, Funnel{ "Inner Wind", { 0.65f, 0.9f, 0.65f }, 1.3f, "Speed=1.7 0 0 0" } }) {
			const uint32_t id = make(funnel.name, root);
			GameObject* obj = FindGameObjectById(id, false);
			if (!obj) continue;
			obj->scale = funnel.scale;
			obj->rotation = { 0.0f, funnel.yaw, 0.0f };
			obj->rotationQuat = Quaternion::FromEuler(obj->rotation);
			if (model.empty()) continue;
			obj->hasMesh = true;
			obj->meshEnabled = true;
			obj->meshType = GameObject::MeshType::CustomModel;
			obj->modelPath = model;
			if (wind.empty() || !AssignMeshGraph(id, wind)) continue;
			if (auto* mesh = FindGameObjectById(id, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent)) {
				strncpy_s(mesh->parameters, funnel.parameters, _TRUNCATE);
			}
		}
		const std::string debrisGraph = model.empty() ? std::string() : CreateParticleGraph("Tornado Debris", "Tornado Debris");
		if (GpuParticlesComponent* debris = particles(make("Debris", root), "Sparks")) {
			strncpy_s(debris->graph, debrisGraph.c_str(), _TRUNCATE);
			debris->emitRate = 90.0f;
			debris->capacity = 800;
			debris->additive = true;
			debris->direction = { 0.0f, 1.0f, 0.0f }; // the ring lies flat around it
			debris->stretchFactor = 0.6f;            // streaks along their flight
		}
		// Model particles: stones thrown up and out of the funnel's foot, tumbling, falling back
		if (GpuParticlesComponent* rocks = particles(make("Rocks", root), "Sparks")) {
			rocks->renderMode = 1;
			rocks->additive = false;
			rocks->emitRate = 8.0f;
			rocks->capacity = 64;
			rocks->shape = 4; // Ring
			rocks->shapeRadius = 0.5f;
			rocks->direction = { 0.0f, 1.0f, 0.0f };
			rocks->velocityMode = 0;
			rocks->spreadDegrees = 35.0f;
			rocks->speedMin = 3.0f;
			rocks->speedMax = 5.0f;
			rocks->gravity = { 0.0f, -6.0f, 0.0f };
			rocks->lifeMin = 1.2f;
			rocks->lifeMax = 1.8f;
			rocks->sizeStart = 0.22f;
			rocks->sizeEnd = 0.12f;
			rocks->colorStart = { 0.42f, 0.4f, 0.36f, 1.0f };
			rocks->colorEnd = { 0.3f, 0.29f, 0.26f, 1.0f };
			rocks->intensity = 1.0f;
			rocks->stretchFactor = 0.0f;
		}
		if (GpuParticlesComponent* dust = particles(make("Dust", root), "Smoke")) {
			dust->emitRate = 14.0f;
			dust->shapeRadius = 0.9f;
			dust->speedMin = 0.1f;
			dust->speedMax = 0.4f;
			dust->spreadDegrees = 80.0f;
			dust->lifeMin = 1.5f;
			dust->lifeMax = 2.5f;
			dust->sizeStart = 0.5f;
			dust->sizeEnd = 1.8f;
			dust->colorStart = { 0.35f, 0.45f, 0.38f, 0.35f };
			dust->colorEnd = { 0.25f, 0.3f, 0.27f, 0.0f };
		}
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

uint32_t EditorSuite::AddEffectLayer(uint32_t parentId, EffectLayerKind kind)
{
	if (!FindGameObjectById(parentId, false) || EffectRootOf(parentId) == 0) return 0;
	const char* const kBaseNames[] = { "Particles", "Trail", "Mesh", "Decal", "Empty", "Model" };
	const std::string base = kBaseNames[static_cast<int>(kind)];
	const auto taken = [&](const std::string& name) {
		for (uint32_t child : FindGameObjectById(parentId, false)->childrenIds) {
			if (const GameObject* c = FindGameObjectById(child, false); c && c->name == name) return true;
		}
		return false;
	};
	std::string name = base;
	for (int n = 2; taken(name); ++n) name = std::format("{} {}", base, n);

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
	case EffectLayerKind::Model: // particles that each draw a lit mesh (a cube until a model is chosen)
		if (AddComponentByName(*layer, kGpuParticlesComponent)) {
			if (auto* p = FindGameObjectById(id, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent)) {
				p->renderMode = 1;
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

bool EditorSuite::ReparentEffectNode(uint32_t nodeId, uint32_t newParentId)
{
	const uint32_t root = FindGameObjectById(nodeId, false) ? EffectRootOf(nodeId) : 0;
	if (root == 0) return false;
	std::vector<EffectTreeNode> nodes;
	nodes.reserve(gameObjects_.size());
	for (const GameObject& obj : gameObjects_) nodes.push_back({ obj.id, obj.childrenIds });
	if (!CanReparentEffectNode(nodes, root, nodeId, newParentId)) return false;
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
	const GameObject* selected = (selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size())) ? &gameObjects_[selectedObjectIndex_] : nullptr;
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
	std::vector<EffectTreeNode> treeNodes;
	treeNodes.reserve(gameObjects_.size());
	for (const GameObject& obj : gameObjects_) treeNodes.push_back({ obj.id, obj.childrenIds });
	const std::vector<EffectTreeRow> rows = BuildEffectTreeRows(treeNodes, rootId, effectTreeFolded_);
	// What a node draws (Effekseer's render types), shown as a coloured letter before its name
	struct NodeKind { const char* name; ImU32 color; };
	const auto kindOf = [](const GameObject& obj) -> NodeKind {
		if (const auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent)) {
			return p->renderMode == 1 ? NodeKind{ "Model", IM_COL32(255, 220, 90, 255) } : NodeKind{ "Sprite", IM_COL32(255, 170, 60, 255) };
		}
		if (obj.components.Has(kTrailComponent)) return { "Ribbon", IM_COL32(120, 200, 255, 255) };
		if (obj.components.Has(kMeshMaterialComponent) || obj.hasMesh) return { "Mesh", IM_COL32(150, 230, 130, 255) };
		if (obj.components.Has(kDecalComponent)) return { "Decal", IM_COL32(220, 150, 230, 255) };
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

bool EditorSuite::DragEffectSeconds(const char* label, float& seconds, float maxSeconds)
{
#ifdef USE_IMGUI
	// Stored in seconds; shown as frames (60 per second) while the timeline shows frames
	if (!effectShowFrames_) return ImGui::DragFloat(label, &seconds, 0.01f, 0.0f, maxSeconds, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
	int frames = EffectSecondsToFrames(seconds);
	if (!ImGui::DragInt(label, &frames, 0.2f, 0, EffectSecondsToFrames(maxSeconds), "%d f", ImGuiSliderFlags_AlwaysClamp)) return false;
	seconds = EffectFramesToSeconds(frames);
	return true;
#else
	(void)label;
	(void)seconds;
	(void)maxSeconds;
	return false;
#endif
}

void EditorSuite::DrawEffectTimelinePane()
{
#ifdef USE_IMGUI
	// Effect Studio, bottom: transport, the time line and one lane per node (the tree's order and folds)
	const GameObject* selected = (selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size())) ? &gameObjects_[selectedObjectIndex_] : nullptr;
	const uint32_t rootId = selected ? EffectRootOf(selected->id) : 0;
	const uint32_t layerId = selected ? selected->id : 0;
	GameObject* root = rootId != 0 ? FindGameObjectById(rootId, false) : nullptr;
	auto* rootTiming = root ? root->components.Get<EffectTimingComponent>(kEffectTimingComponent) : nullptr;
	if (!rootTiming) return;
	const bool inEdit = sceneState_ == EditorSceneState::Edit;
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

	ImGui::SameLine();
	ImGui::SetNextItemWidth(120.0f);
	ImGui::SliderFloat(TrId("Speed"), &effectPreviewSpeed_, 0.1f, 2.0f, "%.2fx");
	ImGui::SameLine();
	bool changed = ImGui::Checkbox(TrId("Loop"), &rootTiming->loop);
	ImGui::SameLine();
	ImGui::Checkbox(TrId("Frames"), &effectShowFrames_);
	ImGui::SetItemTooltip("%s", Tr("Show times as frames (60 per second) and snap lanes to frames. Times are saved in seconds."));

	// Layers on a time line
	struct Lane { uint32_t id; std::string name; float start, end, tail; bool emitting; float duration; };
	std::vector<Lane> lanes;
	float timeline = 0.0f;
	std::vector<EffectLayerWindow> windows;
	std::string openEnded; // names of layers without a Duration
	for (const EffectLayer& layer : CollectEffectLayers(*this, rootId)) {
		const GameObject* obj = FindGameObjectById(layer.id, false);
		windows.push_back(layer.window);
		if (layer.window.duration <= 0.0f && obj) openEnded += (openEnded.empty() ? "" : ", ") + obj->name;
		const float duration = layer.window.duration > 0.0f ? layer.window.duration : 5.0f; // open-ended layers draw 5 s
		const int gate = layer.particles ? layer.particles->effectGate : (layer.trail ? layer.trail->effectGate
			: (layer.shown && effectPreviewRoot_ == rootId ? (EffectLayerHidden(layer.id) ? kEffectGateOff : kEffectGateOn) : kEffectGateNone));
		const float start = layer.window.startDelay;
		lanes.push_back({ layer.id, obj ? obj->name : std::string(), start, start + duration, layer.window.tail, gate == kEffectGateOn, layer.window.duration });
		timeline = (std::max)(timeline, start + duration + layer.window.tail);
	}
	timeline = (std::max)(timeline, 0.1f);
	if (EffectLoopNeverRestarts(windows, rootTiming->loop)) {
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.75f, 0.3f, 1.0f));
		ImGui::TextWrapped("%s", std::format("{} {}", Tr("Loop never starts over: these layers have Duration 0 (they emit until the effect is removed). Give them a Duration:"), openEnded).c_str());
		ImGui::PopStyleColor();
	}
	ImGui::TextDisabled("%s", std::format("{} / {}", FormatEffectTime(rootTiming->time, effectShowFrames_), FormatEffectTime(timeline, effectShowFrames_)).c_str());
	const float laneHeight = ImGui::GetFrameHeight();
	const float nameWidth = 190.0f;
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const float width = (std::max)(ImGui::GetContentRegionAvail().x - nameWidth, 50.0f);
	// While a lane is dragged the scale stays as it was, so the lane does not run away from the mouse
	if (effectLaneDrag_.layerId != 0 && effectLaneDrag_.secondsPerPixel > 0.0f) timeline = effectLaneDrag_.secondsPerPixel * width;

	// Ruler: click or drag to move the playhead (Edit mode)
	{
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const float x0 = at.x + nameWidth;
		ImGui::Dummy(ImVec2(nameWidth, laneHeight * 0.8f));
		ImGui::SameLine(0.0f, 0.0f);
		ImGui::SetCursorScreenPos(ImVec2(x0, at.y));
		ImGui::BeginDisabled(!inEdit);
		ImGui::InvisibleButton("##EffectRuler", ImVec2(width, laneHeight * 0.8f));
		if (ImGui::IsItemActive()) {
			const float t = std::clamp((ImGui::GetIO().MousePos.x - x0) / width, 0.0f, 1.0f) * timeline;
			if (std::abs(t - effectPreviewTarget_) > 1e-3f) SeekEffectPreview(rootId, t);
		}
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("%s", Tr("Click or drag to move the playhead: the effect runs to that time and pauses."));
		draw->AddRectFilled(ImVec2(x0, at.y), ImVec2(x0 + width, at.y + laneHeight * 0.8f), IM_COL32(30, 30, 36, 255));
		const float step = timeline > 4.0f ? 1.0f : (timeline > 1.5f ? 0.5f : 0.1f);
		for (float s = 0.0f; s <= timeline + 1e-4f; s += step) {
			const float px = x0 + width * (s / timeline);
			draw->AddLine(ImVec2(px, at.y + laneHeight * 0.45f), ImVec2(px, at.y + laneHeight * 0.8f), IM_COL32(140, 140, 150, 255));
			const std::string label = effectShowFrames_ ? std::to_string(EffectSecondsToFrames(s)) : std::format("{:.1f}", s);
			draw->AddText(ImVec2(px + 2.0f, at.y), IM_COL32(160, 160, 170, 255), label.c_str());
		}
		const float head = x0 + width * std::clamp(rootTiming->time / timeline, 0.0f, 1.0f);
		draw->AddTriangleFilled(ImVec2(head - 5.0f, at.y), ImVec2(head + 5.0f, at.y), ImVec2(head, at.y + 8.0f), IM_COL32(255, 255, 255, 230));
	}
	// One lane per node of the tree (same order and folds), the name on the left selects it
	std::vector<EffectTreeNode> treeNodes;
	treeNodes.reserve(gameObjects_.size());
	for (const GameObject& obj : gameObjects_) treeNodes.push_back({ obj.id, obj.childrenIds });
	ImGui::BeginChild("##TimelineLanes", ImVec2(0.0f, 0.0f), false);
	for (const EffectTreeRow& row : BuildEffectTreeRows(treeNodes, rootId, effectTreeFolded_)) {
		const GameObject* node = FindGameObjectById(row.id, false);
		if (!node) continue;
		const auto laneIt = std::find_if(lanes.begin(), lanes.end(), [&](const Lane& l) { return l.id == row.id; });
		const Lane* lane = laneIt != lanes.end() ? &*laneIt : nullptr;
		const bool isRoot = row.id == rootId;
		const bool silenced = lane && EffectLayerSilenced(row.id);
		const ImVec2 at = ImGui::GetCursorScreenPos();
		ImGui::PushID(static_cast<int>(row.id));
		ImGui::SetCursorScreenPos(ImVec2(at.x + 12.0f * static_cast<float>(row.depth), at.y));
		if (silenced) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
		if (ImGui::Selectable(node->name.c_str(), layerId == row.id, 0, ImVec2((std::max)(nameWidth - 12.0f * static_cast<float>(row.depth) - 6.0f, 20.0f), laneHeight))) {
			selectedObjectIndex_ = FindGameObjectIndexById(row.id);
			extraSelection_.clear();
		}
		if (silenced) ImGui::PopStyleColor();
		ImGui::PopID();
		const float x0 = at.x + nameWidth;
		draw->AddRectFilled(ImVec2(x0, at.y + 2.0f), ImVec2(x0 + width, at.y + laneHeight - 2.0f), IM_COL32(40, 40, 46, 255));
		if (!lane) continue; // an Empty node: no time window of its own
		const auto x = [&](float seconds) { return x0 + width * std::clamp(seconds / timeline, 0.0f, 1.0f); };
		if (!silenced) {
			draw->AddRectFilled(ImVec2(x(lane->end), at.y + 6.0f), ImVec2(x(lane->end + lane->tail), at.y + laneHeight - 6.0f), IM_COL32(255, 150, 40, 70));
		}
		draw->AddRectFilled(ImVec2(x(lane->start), at.y + 3.0f), ImVec2((std::max)(x(lane->end), x(lane->start) + 2.0f), at.y + laneHeight - 3.0f),
			silenced ? IM_COL32(90, 90, 96, 200) : (lane->emitting ? IM_COL32(255, 170, 60, 255) : IM_COL32(200, 120, 40, 170)));
		const float cursor = x(rootTiming->time);
		draw->AddLine(ImVec2(cursor, at.y), ImVec2(cursor, at.y + laneHeight), IM_COL32(255, 255, 255, 220), 1.5f);

		// Drag the bar to move the layer, its edges to change when it starts and stops
		if (!isRoot) {
			const ImVec2 next = ImGui::GetCursorScreenPos();
			const float left = x(lane->start), right = (std::max)(x(lane->end), left + 6.0f);
			ImGui::SetCursorScreenPos(ImVec2(left - 4.0f, at.y));
			ImGui::PushID(static_cast<int>(row.id));
			ImGui::InvisibleButton("##LaneBar", ImVec2(right - left + 8.0f, laneHeight));
			const bool hovered = ImGui::IsItemHovered();
			const float mouseX = ImGui::GetIO().MousePos.x;
			const EffectLaneGrab grab = mouseX < left + 5.0f ? EffectLaneGrab::Start : (mouseX > right - 5.0f ? EffectLaneGrab::End : EffectLaneGrab::Body);
			if (hovered || ImGui::IsItemActive()) {
				const EffectLaneGrab shown = ImGui::IsItemActive() && effectLaneDrag_.layerId == row.id ? effectLaneDrag_.grab : grab;
				ImGui::SetMouseCursor(shown == EffectLaneGrab::Body ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_ResizeEW);
			}
			if (ImGui::IsItemActivated()) {
				effectLaneDrag_ = { row.id, grab, { lane->start, lane->duration }, lane->end - lane->start, timeline / width };
			}
			if (ImGui::IsItemActive() && effectLaneDrag_.layerId == row.id) {
				GameObject* layerObj = FindGameObjectById(row.id, false);
				// A layer that follows the root's timing gets its own the first time it is dragged
				if (layerObj && !layerObj->components.Has(kEffectTimingComponent)) {
					AddComponentByName(*layerObj, kEffectTimingComponent);
					layerObj = FindGameObjectById(row.id, false);
				}
				auto* own = layerObj ? layerObj->components.Get<EffectTimingComponent>(kEffectTimingComponent) : nullptr;
				if (own) {
					const float delta = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f).x * effectLaneDrag_.secondsPerPixel;
					const EffectLaneTiming moved = DragEffectLane(effectLaneDrag_.from, effectLaneDrag_.grab, delta, effectLaneDrag_.shownDuration, effectShowFrames_ ? kEffectFrameSeconds : 0.05f);
					if (moved.start != own->startDelay || moved.duration != own->duration) {
						own->startDelay = moved.start;
						own->duration = moved.duration;
						isSceneDirty_ = true;
					}
				}
			}
			if (ImGui::IsItemDeactivated() && effectLaneDrag_.layerId == row.id) {
				effectLaneDrag_ = {};
				PushUndoSnapshot();
			}
			ImGui::SetItemTooltip("%s", Tr("Drag to move this layer in time; drag an edge to change when it starts or stops."));
			ImGui::PopID();
			ImGui::SetCursorScreenPos(next);
		}
		}
	ImGui::Dummy(ImVec2(0.0f, 0.0f)); // the last lane moved the cursor back: an item makes the child that tall
	ImGui::EndChild();
	if (changed) {
		isSceneDirty_ = true;
		PushUndoSnapshot();
	}
#endif
}

void EditorSuite::DrawLayerComponentsPane(GameObject* layer, GameObject* root, EffectParamTab tab)
{
#ifdef USE_IMGUI
	// Effect Studio, middle: one parameter tab of the node. Every field stays in its component (the Inspector shows the same values).
	if (!layer || !root) return;
	const bool hasEmitter = layer->components.Has(kGpuParticlesComponent) || layer->components.Has(kTrailComponent) ||
		layer->components.Has(kMeshMaterialComponent) || layer->components.Has(kDecalComponent) || layer->components.Has(kEffectCurvesComponent);
	if (!hasEmitter && layer == root) { // the root's timing is on the left: point at the layers that have a look to edit
		ImGui::TextWrapped("%s", Tr("This is the effect itself: its timing is on the left. Pick a layer to edit how it looks and its graphs:"));
		for (const EffectLayer& entry : CollectEffectLayers(*this, root->id)) {
			if (entry.id == root->id) continue;
			const GameObject* obj = FindGameObjectById(entry.id, false);
			if (obj && ImGui::Selectable(std::format("{}##StudioPickLayer{}", obj->name, obj->id).c_str())) {
				selectedObjectIndex_ = FindGameObjectIndexById(obj->id);
				extraSelection_.clear();
			}
		}
		return;
	}
	bool drewSomething = false;

	// The node's own transform: its children and its particles' birthplace follow it
	constexpr float kRadToDeg = 180.0f / 3.1415926535f;
	if (tab == EffectParamTab::Position) {
		DrawVec3Control(TrId("Node Position"), layer->translation, 0.0f, 85.0f, 1.0f, "translation");
		ImGui::SetItemTooltip("%s", Tr("Where this node sits, relative to its parent node"));
		drewSomething = true;
	} else if (tab == EffectParamTab::Rotation) {
		if (DrawVec3Control(TrId("Node Rotation"), layer->rotation, 0.0f, 85.0f, kRadToDeg, "rotation")) {
			layer->rotationQuat = Quaternion::FromEuler(layer->rotation);
		}
		ImGui::SetItemTooltip("%s", Tr("Turns this node and everything under it (degrees). Particles turn their Direction and shape with it."));
		drewSomething = true;
	} else if (tab == EffectParamTab::Scale) {
		DrawVec3Control(TrId("Node Scale"), layer->scale, 1.0f, 85.0f, 1.0f, "scale");
		ImGui::SetItemTooltip("%s", Tr("Scales this node and everything under it"));
		drewSomething = true;
	}

	// The emitter's fields of this tab, in the tab's order
	for (const char* componentName : { kGpuParticlesComponent, kTrailComponent }) {
		ComponentData* data = layer->components.Find(componentName);
		const ComponentInfo* info = data ? ComponentRegistry::Get().Find(componentName) : nullptr;
		if (!info) continue;
		auto* base = static_cast<unsigned char*>(data->Data());
		const auto fieldNamed = [&](const char* name) -> const ComponentField* {
			const auto it = std::find_if(info->fields.begin(), info->fields.end(), [&](const ComponentField& f) { return std::string_view(f.name) == name; });
			return it != info->fields.end() ? &*it : nullptr;
		};
		ImGui::PushID(componentName);
		for (const EffectParamEntry& entry : EffectParamEntries()) {
			if (entry.tab != tab || std::string_view(entry.component) != componentName) continue;
			const ComponentField* field = fieldNamed(entry.field);
			if (!field || field->hidden || (info->fieldShown && !info->fieldShown(base, *field))) continue;
			drewSomething = true;
			const ComponentField* maxField = entry.rangeMax ? fieldNamed(entry.rangeMax) : nullptr;
			if (!maxField) {
				DrawComponentFieldRow(*layer, *info, base, *field);
				continue;
			}
			// A min/max pair: one row, Fixed (one value) or Random (a range)
			float& lo = *reinterpret_cast<float*>(base + field->offset);
			float& hi = *reinterpret_cast<float*>(base + maxField->offset);
			std::string name = field->name;
			if (name.ends_with("Min")) name.resize(name.size() - 3);
			ImGui::PushID(field->name);
			const bool random = IsRandomRange(lo, hi);
			ImGui::SetNextItemWidth(90.0f);
			if (ImGui::BeginCombo("##Mode", random ? Tr("Random") : Tr("Fixed"))) {
				bool switched = false;
				if (ImGui::Selectable(Tr("Fixed"), !random) && random) {
					SetRangeFixed(lo, hi);
					switched = true;
				}
				if (ImGui::Selectable(Tr("Random"), random) && !random) {
					SetRangeRandom(lo, hi);
					if (maxField->minValue < maxField->maxValue) hi = (std::min)(hi, maxField->maxValue);
					switched = true;
				}
				if (switched) {
					isSceneDirty_ = true;
					PushUndoSnapshot();
				}
				ImGui::EndCombo();
			}
			ImGui::SetItemTooltip("%s", Tr("Fixed: every particle gets the same value. Random: each one gets its own value between the two."));
			ImGui::SameLine();
			const bool limited = field->minValue < field->maxValue;
			const std::string label = std::string(Tr(HumanizeFieldName(name.c_str()).c_str())) + "###Value";
			const ImGuiSliderFlags flags = limited ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None;
			bool changed = false;
			if (random) {
				changed = ImGui::DragFloatRange2(label.c_str(), &lo, &hi, 0.05f, limited ? field->minValue : 0.0f, limited ? field->maxValue : 0.0f, "%.3f", "%.3f", flags);
			} else if (ImGui::DragFloat(label.c_str(), &lo, 0.05f, limited ? field->minValue : 0.0f, limited ? field->maxValue : 0.0f, "%.3f", flags)) {
				hi = lo; // Fixed: both ends move together
				changed = true;
			}
			if (field->tooltip) ImGui::SetItemTooltip("%s", Tr(field->tooltip));
			if (changed) isSceneDirty_ = true;
			if (ImGui::IsItemDeactivatedAfterEdit()) PushUndoSnapshot();
			ImGui::PopID();
		}
		ImGui::PopID();
		// Size curve (Scale) and colour gradient (Color): the start / middle / end keys of the particles' life
		if (auto* p = componentName == kGpuParticlesComponent ? static_cast<GpuParticlesComponent*>(data->Data()) : nullptr) {
			if (p->graph[0] == '\0' && (tab == EffectParamTab::Scale || tab == EffectParamTab::Color)) {
				drewSomething = true;
				if (DrawParticleLifetimeCurves(*p, tab == EffectParamTab::Scale, tab == EffectParamTab::Color)) {
					isSceneDirty_ = true;
					PushUndoSnapshot(); // edits of the same object within 0.6 s merge into one step
				}
			}
			if (tab == EffectParamTab::Common) {
				if (ImGui::BeginCombo(TrId("Preset"), Tr("Choose..."))) {
					for (const char* preset : kGpuParticlePresets) {
						if (ImGui::Selectable(Tr(preset))) {
							ApplyGpuParticlePreset(*p, preset);
							isSceneDirty_ = true;
							PushUndoSnapshot();
						}
					}
					ImGui::EndCombo();
				}
				ImGui::SetItemTooltip("%s", Tr("Starts the particles from a ready look (fire, smoke, sparks...). Every value can be changed afterwards."));
				if (ImGui::Button(TrId("Burst 100"))) p->burst += 100; // preview only: consumed on the next frame
			}
			if (tab == EffectParamTab::Advanced) {
				ImGui::SeparatorText(Tr("Graphs"));
				DrawMaterialRow(*layer, p->material, sizeof(p->material));
				DrawParticleGraphRows(*layer, *p);
			}
		}
		if (auto* t = componentName == kTrailComponent ? static_cast<TrailComponent*>(data->Data()) : nullptr; t && tab == EffectParamTab::Advanced) {
			ImGui::SeparatorText(Tr("Graphs"));
			DrawMaterialRow(*layer, t->material, sizeof(t->material));
		}
	}

	// Components without their own tabs: a model's or a decal's look under Render, the curves under Advanced
	const auto whole = [&](const char* componentName) {
		if (!layer->components.Has(componentName)) return;
		if (const ComponentInfo* info = ComponentRegistry::Get().Find(componentName)) DrawDataComponentInspector(*layer, *info);
		drewSomething = true;
	};
	if (tab == EffectParamTab::Render) {
		whole(kMeshMaterialComponent);
		whole(kDecalComponent);
	}
	if (tab == EffectParamTab::Advanced) whole(kEffectCurvesComponent);
	if (!pendingDataComponentRemoval_.empty()) { // the header's x / Remove Component, applied after drawing
		RemoveComponentByName(*layer, pendingDataComponentRemoval_);
		pendingDataComponentRemoval_.clear();
	}

	if (tab == EffectParamTab::Common && !hasEmitter) {
		ImGui::TextDisabled("%s", Tr("This layer emits nothing yet."));
		if (ImGui::Button(TrId("Add Particles"))) AddComponentByName(*layer, kGpuParticlesComponent);
		ImGui::SameLine();
		if (ImGui::Button(TrId("Add Trail"))) AddComponentByName(*layer, kTrailComponent);
		drewSomething = true;
	}
	if (tab == EffectParamTab::Advanced && layer != root && !layer->components.Has(kEffectCurvesComponent)) {
		if (ImGui::Button(TrId("Add Curves"))) AddComponentByName(*layer, kEffectCurvesComponent);
		ImGui::SetItemTooltip("%s", Tr("Curves that change this node's scale, a decal's opacity or a graph parameter over the effect's time"));
		drewSomething = true;
	}
	if (!drewSomething) ImGui::TextDisabled("%s", Tr("Nothing to set here for this node."));
#else
	(void)layer;
	(void)root;
	(void)tab;
#endif
}

void EditorSuite::DrawEffectPreviewPane(uint32_t rootId)
{
#ifdef USE_IMGUI
	const bool inEdit = sceneState_ == EditorSceneState::Edit;
	// Viewer options: the ground grid, the background, the camera back where it started
	ImGui::Checkbox(TrId("Grid"), &effectViewerGrid_);
	ImGui::SetItemTooltip("%s", Tr("A ground grid under the effect (1 m squares)"));
	ImGui::SameLine();
	ImGui::ColorEdit3(TrId("Background"), &effectViewerBackground_.x, ImGuiColorEditFlags_NoInputs);
	ImGui::SetItemTooltip("%s", Tr("Only the Viewer: dark shows glows, light shows smoke"));
	ImGui::SameLine();
	if (ImGui::Button(TrId("Reset View"))) effectPanelView_ = OrbitView{ 0.5f, 0.25f, 8.0f }; // as it starts
	ImGui::SetItemTooltip("%s", Tr("The camera back to where it started"));
	// Only this effect, on a camera that orbits it, as large as the area allows
	if (EffectPanelPreviewActive()) {
		const ImVec2 room = ImGui::GetContentRegionAvail();
		const float side = (std::max)((std::min)(room.x, room.y), 64.0f);
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (std::max)((room.x - side) * 0.5f, 0.0f));
		DrawOrbitPreviewImage("##EffectPreviewPanel", side, effectPanelView_,
			Tr("Only this effect. Drag to turn around it, mouse wheel to move closer."));
	} else if (inEdit && effectPreviewRoot_ == rootId) {
		ImGui::TextDisabled("%s", Tr(PreviewPausedReason(PreviewOwner())));
	} else if (inEdit && effectPreviewRoot_ != rootId) {
		ImGui::TextDisabled("%s", Tr("Press Play above to see the effect here."));
	}
#else
	(void)rootId;
#endif
}
