#include "EditorSuiteInternal.h"
#include "EffectLayerList.h"
#include "Terrain.h"

// The effect templates of New Effect (Blank, Hit Spark, ..., Tornado, Firework)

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
			rocks->renderMode = static_cast<int>(ParticleRenderMode::Model);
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
