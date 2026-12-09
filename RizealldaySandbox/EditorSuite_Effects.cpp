#include "EditorSuiteInternal.h"
#include "EffectLayerList.h"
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
		else if (obj.components.Has(kScreenEffectComponent)) curve("Intensity", c.opacity, sizeof(c.opacity), 1, false); // the same curve: x the Screen Effect's Intensity
		// A Graph parameter of the object's own graph
		std::vector<GraphParameter> parameters;
		if (const auto* m = obj.components.Get<MeshMaterialComponent>(kMeshMaterialComponent); m && m->graph[0] != '\0') {
			if (const EffectMaterialEntry* e = suite.GetMeshMaterial(m->graph); e && e->ok) parameters = e->parameters;
		}
		if (const auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent); p && p->graph[0] != '\0') {
			if (const EffectMaterialEntry* e = suite.GetParticleGraph(p->graph); e && e->ok) parameters.insert(parameters.end(), e->parameters.begin(), e->parameters.end());
		}
		if (const auto* s = obj.components.Get<ScreenEffectComponent>(kScreenEffectComponent); s && std::string_view(s->effect).ends_with(".vfxscreen.json")) {
			if (const EffectMaterialEntry* e = suite.GetScreenGraph(s->effect); e && e->ok) parameters.insert(parameters.end(), e->parameters.begin(), e->parameters.end());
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
		layer.screen = obj->components.Get<ScreenEffectComponent>(kScreenEffectComponent);
		const bool decal = obj->components.Has(kDecalComponent);
		layer.shown = obj->id != rootId && (decal || (obj->hasMesh && (layer.mesh || layer.curves)));
		const auto* own = obj->components.Get<EffectTimingComponent>(kEffectTimingComponent);
		if (!own && !layer.particles && !layer.trail && !layer.shown && !layer.curves && !layer.screen) continue;
		layer.timing = own ? own : rootTiming;
		layer.window.startDelay = (std::max)(layer.timing->startDelay, 0.0f);
		layer.window.duration = (std::max)(layer.timing->duration, 0.0f);
		if (layer.particles) layer.window.tail = (std::max)(layer.particles->lifeMax, 0.0f);
		if (layer.trail) layer.window.tail = (std::max)(layer.window.tail, layer.trail->lifetime);
		layers.push_back(layer);
	}
	return layers;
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
		if (layer.screen) layer.screen->effectGate = gate;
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
		if (auto* screen = obj.components.Get<ScreenEffectComponent>(kScreenEffectComponent)) screen->effectGate = kEffectGateNone;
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
