#include "EditorSuiteInternal.h"
#include "render/GpuParticles.h"
#include "render/DecalRenderer.h"
#include "base/TextureManager.h"
#include "ParticleSprites.h"
#include <chrono>
#include <map>

// Visual effect components (Fase 7). The effects themselves live in RizealldayEngine/render.

namespace {
	/// White with a round alpha falloff: what particles and decals use without a texture of their own
	uint32_t SoftCircleTexture()
	{
		static uint32_t handle = 0; // asked for every frame: build the pixels once
		if (handle != 0) return handle;
		constexpr uint32_t kSize = 64;
		std::vector<uint8_t> rgba(kSize * kSize * 4, 255);
		for (uint32_t y = 0; y < kSize; ++y) {
			for (uint32_t x = 0; x < kSize; ++x) {
				const float dx = (x + 0.5f) / kSize * 2.0f - 1.0f;
				const float dy = (y + 0.5f) / kSize * 2.0f - 1.0f;
				const float t = std::clamp(1.0f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f);
				rgba[(static_cast<size_t>(y) * kSize + x) * 4 + 3] = static_cast<uint8_t>(t * t * (3.0f - 2.0f * t) * 255.0f);
			}
		}
		handle = TextureManager::GetInstance()->CreateTextureFromRGBA("__SoftCircle", rgba.data(), kSize, kSize);
		return handle;
	}

	/// A GPU Particles emitter's built-in shape (used while its Texture is empty)
	uint32_t ParticleSpriteTexture(int sprite)
	{
		if (sprite <= 0 || sprite >= static_cast<int>(ParticleSprite::Count)) return SoftCircleTexture();
		static uint32_t handles[static_cast<size_t>(ParticleSprite::Count)] = {}; // built once each
		uint32_t& handle = handles[static_cast<size_t>(sprite)];
		if (handle == 0) {
			constexpr uint32_t kSize = 64;
			const std::vector<uint8_t> rgba = ParticleSprites::Pixels(static_cast<ParticleSprite>(sprite), kSize);
			handle = TextureManager::GetInstance()->CreateTextureFromRGBA("__ParticleSprite" + std::to_string(sprite), rgba.data(), kSize, kSize);
		}
		return handle;
	}

	constexpr const char* kEmitterShapeNames[] = { "Point", "Sphere", "Box", "Cone", "Ring" };
	constexpr const char* kVelocityModeNames[] = { "Direction", "Radial" };

	TrailStyle StyleOf(const TrailComponent& trail)
	{
		TrailStyle style;
		style.lifetime = trail.lifetime;
		style.minDistance = trail.minDistance;
		style.widthStart = trail.widthStart;
		style.widthEnd = trail.widthEnd;
		const auto bright = [&](const Vector4& c) { return Vector4{ c.x * trail.intensity, c.y * trail.intensity, c.z * trail.intensity, c.w }; };
		style.colorStart = bright(trail.colorStart);
		style.colorEnd = bright(trail.colorEnd);
		style.softEdges = trail.texture[0] == '\0';
		return style;
	}
}

void EditorSuite::RegisterVfxComponents()
{
	ComponentInfo& trail = RegisterDataComponent<TrailComponent>(kTrailComponent, "Rendering", {
		RIZE_FIELD(TrailComponent, lifetime, ComponentFieldType::Float, 0.01f, 30.0f),
		RIZE_FIELD(TrailComponent, minDistance, ComponentFieldType::Float, 0.001f, 10.0f),
		RIZE_FIELD(TrailComponent, widthStart, ComponentFieldType::Float, 0.0f, 100.0f),
		RIZE_FIELD(TrailComponent, widthEnd, ComponentFieldType::Float, 0.0f, 100.0f),
		RIZE_FIELD(TrailComponent, colorStart, ComponentFieldType::Color, 0.0f, 0.0f),
		RIZE_FIELD(TrailComponent, colorEnd, ComponentFieldType::Color, 0.0f, 0.0f),
		RIZE_FIELD(TrailComponent, intensity, ComponentFieldType::Float, 0.0f, 100.0f),
		RIZE_FIELD(TrailComponent, additive, ComponentFieldType::Bool, 0.0f, 0.0f),
		RIZE_FIELD(TrailComponent, emitting, ComponentFieldType::Bool, 0.0f, 0.0f),
		RIZE_FIELD(TrailComponent, texture, ComponentFieldType::Asset, 0.0f, 0.0f),
		RIZE_FIELD(TrailComponent, material, ComponentFieldType::Asset, 0.0f, 0.0f) });
#ifdef USE_IMGUI
	trail.drawExtra = [](EditorSuite& suite, GameObject& obj, ComponentData& data) {
		auto* t = static_cast<TrailComponent*>(data.Data());
		suite.DrawMaterialRow(obj, t->material, sizeof(t->material));
	};
#else
	(void)trail;
#endif

	RegisterDataComponent<DecalComponent>(kDecalComponent, "Rendering", {
		RIZE_FIELD(DecalComponent, texture, ComponentFieldType::Asset, 0.0f, 0.0f),
		RIZE_FIELD(DecalComponent, normalMap, ComponentFieldType::Asset, 0.0f, 0.0f),
		RIZE_FIELD(DecalComponent, color, ComponentFieldType::Color, 0.0f, 0.0f),
		RIZE_FIELD(DecalComponent, intensity, ComponentFieldType::Float, 0.0f, 100.0f),
		RIZE_FIELD(DecalComponent, edgeFade, ComponentFieldType::Float, 0.0f, 1.0f),
		RIZE_FIELD(DecalComponent, angleFade, ComponentFieldType::Float, 0.0f, 90.0f),
		RIZE_FIELD(DecalComponent, roughness, ComponentFieldType::Float, 0.05f, 1.0f),
		RIZE_FIELD(DecalComponent, decalLit, ComponentFieldType::Bool, 0.0f, 0.0f),
		RIZE_FIELD(DecalComponent, additive, ComponentFieldType::Bool, 0.0f, 0.0f) });

	ComponentInfo& particles = RegisterDataComponent<GpuParticlesComponent>(kGpuParticlesComponent, "Rendering", {
		RIZE_FIELD(GpuParticlesComponent, capacity, ComponentFieldType::Int, 1.0f, 1000000.0f),
		RIZE_FIELD(GpuParticlesComponent, emitRate, ComponentFieldType::Float, 0.0f, 100000.0f),
		RIZE_FIELD(GpuParticlesComponent, burst, ComponentFieldType::Int, 0.0f, 1000000.0f),
		RIZE_FIELD(GpuParticlesComponent, emitting, ComponentFieldType::Bool, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, lifeMin, ComponentFieldType::Float, 0.001f, 60.0f),
		RIZE_FIELD(GpuParticlesComponent, lifeMax, ComponentFieldType::Float, 0.001f, 60.0f),
		RIZE_FIELD(GpuParticlesComponent, speedMin, ComponentFieldType::Float, 0.0f, 1000.0f),
		RIZE_FIELD(GpuParticlesComponent, speedMax, ComponentFieldType::Float, 0.0f, 1000.0f),
		RIZE_FIELD(GpuParticlesComponent, spreadDegrees, ComponentFieldType::Float, 0.0f, 180.0f),
		RIZE_FIELD(GpuParticlesComponent, direction, ComponentFieldType::Vector3, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, gravity, ComponentFieldType::Vector3, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, drag, ComponentFieldType::Float, 0.0f, 100.0f),
		RIZE_FIELD(GpuParticlesComponent, sizeStart, ComponentFieldType::Float, 0.0f, 1000.0f),
		RIZE_FIELD(GpuParticlesComponent, sizeEnd, ComponentFieldType::Float, 0.0f, 1000.0f),
		RIZE_FIELD(GpuParticlesComponent, colorStart, ComponentFieldType::Color, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, colorEnd, ComponentFieldType::Color, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, useMiddleKey, ComponentFieldType::Bool, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, middleTime, ComponentFieldType::Float, 0.001f, 0.999f),
		RIZE_FIELD(GpuParticlesComponent, sizeMiddle, ComponentFieldType::Float, 0.0f, 1000.0f),
		RIZE_FIELD(GpuParticlesComponent, colorMiddle, ComponentFieldType::Color, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, collideWithFloor, ComponentFieldType::Bool, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, floorHeight, ComponentFieldType::Float, -100000.0f, 100000.0f),
		RIZE_FIELD(GpuParticlesComponent, bounce, ComponentFieldType::Float, 0.0f, 1.0f),
		RIZE_FIELD(GpuParticlesComponent, intensity, ComponentFieldType::Float, 0.0f, 100.0f),
		RIZE_FIELD(GpuParticlesComponent, additive, ComponentFieldType::Bool, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, texture, ComponentFieldType::Asset, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, sprite, ComponentFieldType::Int, 0.0f, static_cast<float>(static_cast<int>(ParticleSprite::Count) - 1)),
		RIZE_FIELD(GpuParticlesComponent, shape, ComponentFieldType::Int, 0.0f, 4.0f),
		RIZE_FIELD(GpuParticlesComponent, velocityMode, ComponentFieldType::Int, 0.0f, 1.0f),
		RIZE_FIELD(GpuParticlesComponent, shapeRadius, ComponentFieldType::Float, 0.0f, 1000.0f),
		RIZE_FIELD(GpuParticlesComponent, boxExtents, ComponentFieldType::Vector3, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, stretchFactor, ComponentFieldType::Float, 0.0f, 10.0f),
		RIZE_FIELD(GpuParticlesComponent, uprightBillboard, ComponentFieldType::Bool, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, spawnBurst, ComponentFieldType::Int, 0.0f, 1000000.0f),
		RIZE_FIELD(GpuParticlesComponent, material, ComponentFieldType::Asset, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, graph, ComponentFieldType::Asset, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, parameters, ComponentFieldType::Text, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, renderMode, ComponentFieldType::Int, 0.0f, 1.0f),
		RIZE_FIELD(GpuParticlesComponent, model, ComponentFieldType::Asset, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, spawnFromParent, ComponentFieldType::Bool, 0.0f, 0.0f),
		RIZE_FIELD(GpuParticlesComponent, parentAgeMin, ComponentFieldType::Float, 0.0f, 1.0f),
		RIZE_FIELD(GpuParticlesComponent, inheritVelocity, ComponentFieldType::Float, 0.0f, 1.0f),
		RIZE_FIELD(GpuParticlesComponent, inheritSize, ComponentFieldType::Float, 0.0f, 1.0f),
		RIZE_FIELD(GpuParticlesComponent, inheritRotation, ComponentFieldType::Float, 0.0f, 1.0f),
		RIZE_FIELD(GpuParticlesComponent, followParent, ComponentFieldType::Float, 0.0f, 1.0f) });
	for (ComponentField& field : particles.fields) {
		const std::string_view name = field.name;
		const auto choose = [&](const char* const* names, size_t count) {
			field.choices = names;
			field.choiceCount = static_cast<int>(count);
		};
		if (name == "shape") {
			field.tooltip = "Where particles are born. Cone = its base disc. Turns and scales with the object.";
			choose(kEmitterShapeNames, std::size(kEmitterShapeNames));
		} else if (name == "velocityMode") {
			field.tooltip = "Direction: a cone around Direction. Radial: away from the centre of the shape.";
			choose(kVelocityModeNames, std::size(kVelocityModeNames));
		} else if (name == "sprite") {
			field.tooltip = "The shape of each particle while Texture is empty.";
			choose(kParticleSpriteNames, std::size(kParticleSpriteNames));
		}
		else if (name == "stretchFactor") field.tooltip = "0 = round. Above 0 particles stretch along their velocity (sparks, rain).";
		else if (name == "uprightBillboard") field.tooltip = "Quads stand on the world Y axis and only turn around it (flames, grass).";
		else if (name == "material") field.tooltip = "A material graph (.vfxmat.json) that decides the colour of every pixel. Empty = Texture x Color.";
		else if (name == "graph") field.tooltip = "A particle graph (.vfxparticle.json) that decides how particles start and move.\nWhile it is set, the settings the graph replaces are hidden.";
		else if (name == "intensity") field.tooltip = "Above 1 the particles glow through the bloom";
		else if (name == "parameters") field.hidden = true; // drawn as one row per parameter below
		else if (name == "spawnBurst") field.tooltip = "Prefab instances fire this many particles when spawned or reused.\nScripts: EmitParticles() / SetParticlesEmitting().";
		else if (name == "renderMode") {
			field.tooltip = "Sprite: a flat picture facing the camera. Model: a lit 3D mesh per particle that tumbles (rocks, shards, leaves).";
			choose(kParticleRenderModeNames, std::size(kParticleRenderModeNames));
		}
		else if (name == "model") field.tooltip = "Model: the mesh each particle draws (drop one from the Project panel). Empty = a cube.";
		else if (name == "spawnFromParent") field.tooltip = "New particles start where the particles of the parent node are (trails behind sparks, firework bursts).\nThe parent node needs GPU Particles. Not with a particle graph on this node.";
		else if (name == "parentAgeMin") field.tooltip = "Only parent particles at least this far through their life: 0 = all along their way (a trail), 0.9 = at their end (a burst).";
		else if (name == "inheritVelocity") field.tooltip = "How much of the parent particle's speed and direction a new particle keeps (0 = none, 1 = all).";
		else if (name == "inheritSize") field.tooltip = "1 = a new particle's size is multiplied by its parent particle's size (big rockets, big sparks). 0 = its own size only.";
		else if (name == "inheritRotation") field.tooltip = "How much of the parent particle's rotation a new particle starts with (0..1).";
		else if (name == "followParent") field.tooltip = "1 = a particle keeps moving with its parent particle while that one lives (sparks riding a comet). 0 = it stays where it was born.";
	}
	particles.fieldShown = [](const void* data, const ComponentField& field) {
		const auto* p = static_cast<const GpuParticlesComponent*>(data);
		const std::string_view name = field.name;
		const auto any = [&](std::initializer_list<std::string_view> names) { return std::find(names.begin(), names.end(), name) != names.end(); };
		// Size and colour keys are edited as a curve and a gradient below the fields
		if (any({ "sizeStart", "sizeMiddle", "sizeEnd", "colorStart", "colorMiddle", "colorEnd", "middleTime", "useMiddleKey" })) return false;
		if (name == "sprite" && (p->texture[0] != '\0' || p->DrawsModels())) return false; // a texture or a model decides the shape
		if (name == "model") return p->DrawsModels();
		if (name == "parentAgeMin" || name == "inheritVelocity" || name == "inheritSize" || name == "inheritRotation" || name == "followParent") return p->spawnFromParent;
		if ((name == "stretchFactor" || name == "material") && p->DrawsModels()) return false; // models keep their own shape and look
		if (p->graph[0] == '\0') return true;
		// A graph decides start, motion, size and colour: only emission and the look stay
		return any({ "capacity", "emitRate", "burst", "emitting", "spawnBurst", "additive", "texture", "sprite", "material", "stretchFactor",
			"uprightBillboard", "graph", "direction", "renderMode", "model" });
	};
#ifdef USE_IMGUI
	particles.drawExtra = [](EditorSuite& suite, GameObject& obj, ComponentData& data) {
		auto* p = static_cast<GpuParticlesComponent*>(data.Data());
		if (p->graph[0] == '\0') {
			if (suite.DrawParticleLifetimeCurves(*p)) {
				suite.isSceneDirty_ = true;
				suite.PushUndoSnapshot(); // edits of the same object within 0.6 s merge into one step
			}
		}
		if (!p->DrawsModels()) suite.DrawMaterialRow(obj, p->material, sizeof(p->material)); // models are lit, not shaded by a material
		suite.DrawParticleGraphRows(obj, *p);
		if (ImGui::BeginCombo(TrId("Preset"), Tr("Choose..."))) {
			for (const char* preset : kGpuParticlePresets) {
				if (ImGui::Selectable(Tr(preset))) {
					ApplyGpuParticlePreset(*p, preset);
					suite.isSceneDirty_ = true;
					suite.PushUndoSnapshot();
				}
			}
			ImGui::EndCombo();
		}
		if (ImGui::Button(TrId("Burst 100"))) p->burst += 100; // preview only: consumed on the next frame
	};
#else
	(void)particles;
#endif
}

bool EditorSuite::DrawParticleLifetimeCurves(GpuParticlesComponent& p, bool size, bool color)
{
#ifdef USE_IMGUI
	bool changed = false;
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const float middleTime = std::clamp(p.middleTime, 0.01f, 0.99f);
	if (size) {
		// Size over lifetime: drag the keys up and down (the middle one also left and right)
		ImGui::TextDisabled("%s", Tr("Size over Lifetime"));
		const ImVec2 box = ImGui::GetCursorScreenPos();
		const ImVec2 area(ImGui::GetContentRegionAvail().x, 90.0f);
		const float top = (std::max)({ p.sizeStart, p.sizeEnd, p.useMiddleKey ? p.sizeMiddle : 0.0f, 0.1f }) * 1.25f;
		draw->AddRectFilled(box, ImVec2(box.x + area.x, box.y + area.y), IM_COL32(30, 30, 36, 255));
		const auto point = [&](float t, float value) { return ImVec2(box.x + area.x * t, box.y + area.y * (1.0f - value / top)); };
		if (p.useMiddleKey) {
			draw->AddLine(point(0.0f, p.sizeStart), point(middleTime, p.sizeMiddle), IM_COL32(255, 170, 60, 255), 2.0f);
			draw->AddLine(point(middleTime, p.sizeMiddle), point(1.0f, p.sizeEnd), IM_COL32(255, 170, 60, 255), 2.0f);
		} else {
			draw->AddLine(point(0.0f, p.sizeStart), point(1.0f, p.sizeEnd), IM_COL32(255, 170, 60, 255), 2.0f);
		}
		const auto key = [&](const char* id, float t, float& value, float* time) {
			const ImVec2 at = point(t, value);
			ImGui::SetCursorScreenPos(ImVec2(at.x - 6.0f, at.y - 6.0f));
			ImGui::InvisibleButton(id, ImVec2(12.0f, 12.0f));
			const bool active = ImGui::IsItemActive();
			draw->AddCircleFilled(at, 5.0f, active || ImGui::IsItemHovered() ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 200, 120, 255));
			if (active) {
				const ImVec2 delta = ImGui::GetIO().MouseDelta;
				value = (std::max)(0.0f, value - delta.y / area.y * top);
				if (time) *time = std::clamp(*time + delta.x / area.x, 0.01f, 0.99f);
				return true;
			}
			return false;
		};
		changed |= key("##SizeStart", 0.0f, p.sizeStart, nullptr);
		changed |= key("##SizeEnd", 1.0f, p.sizeEnd, nullptr);
		if (p.useMiddleKey) changed |= key("##SizeMiddle", middleTime, p.sizeMiddle, &p.middleTime);
		ImGui::SetCursorScreenPos(ImVec2(box.x, box.y + area.y + 4.0f));
		changed |= ImGui::Checkbox(TrId("Use Middle Key"), &p.useMiddleKey);
	}
	if (!color) return changed;

	// Colour over lifetime: the gradient the particles go through, alpha drawn as darkness
	ImGui::TextDisabled("%s", Tr("Color over Lifetime"));
	const ImVec2 bar = ImGui::GetCursorScreenPos();
	const float barWidth = ImGui::GetContentRegionAvail().x;
	const auto toU32 = [](const Vector4& c) {
		const auto u8 = [](float v) { return static_cast<int>(std::clamp(v, 0.0f, 1.0f) * 255.0f); };
		return IM_COL32(u8(c.x * c.w), u8(c.y * c.w), u8(c.z * c.w), 255);
	};
	const float split = p.useMiddleKey ? middleTime : 0.5f;
	const ImU32 mid = toU32(p.useMiddleKey ? p.colorMiddle : Vector4{ (p.colorStart.x + p.colorEnd.x) * 0.5f, (p.colorStart.y + p.colorEnd.y) * 0.5f,
		(p.colorStart.z + p.colorEnd.z) * 0.5f, (p.colorStart.w + p.colorEnd.w) * 0.5f });
	draw->AddRectFilledMultiColor(bar, ImVec2(bar.x + barWidth * split, bar.y + 18.0f), toU32(p.colorStart), mid, mid, toU32(p.colorStart));
	draw->AddRectFilledMultiColor(ImVec2(bar.x + barWidth * split, bar.y), ImVec2(bar.x + barWidth, bar.y + 18.0f), mid, toU32(p.colorEnd), toU32(p.colorEnd), mid);
	ImGui::Dummy(ImVec2(barWidth, 20.0f));
	changed |= ImGui::ColorEdit4(TrId("Start##FxColor"), &p.colorStart.x, ImGuiColorEditFlags_NoInputs);
	ImGui::SameLine();
	if (p.useMiddleKey) {
		changed |= ImGui::ColorEdit4(TrId("Middle##FxColor"), &p.colorMiddle.x, ImGuiColorEditFlags_NoInputs);
		ImGui::SameLine();
	}
	changed |= ImGui::ColorEdit4(TrId("End##FxColor"), &p.colorEnd.x, ImGuiColorEditFlags_NoInputs);
	return changed;
#else
	(void)p;
	(void)size;
	(void)color;
	return false;
#endif
}

void EditorSuite::UpdateGpuParticles(ID3D12GraphicsCommandList* cmdList)
{
	const bool inPlay = sceneState_ != EditorSceneState::Edit || IsStandaloneMode();
	const double wallClock = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	const double now = inPlay ? gameTime_ : wallClock;
	graphShaderTime_ = static_cast<float>(std::fmod(now, 3600.0)); // materials that move (an hour keeps float precision)
	GpuParticles::GetInstance()->SetTime(graphShaderTime_);
	for (const GameObject& light : gameObjects_) { // model particles: lit from the first directional light
		if (!light.isActive || !light.hasLight || !light.lightEnabled || light.lightType != GameObject::LightType::Directional) continue;
		GpuParticles::GetInstance()->SetLightDirection({ -light.lightDirection.x, -light.lightDirection.y, -light.lightDirection.z });
		break;
	}
	TrailRenderer::GetInstance()->SetTime(static_cast<float>(std::fmod(now, 3600.0)));
	// Emitters that spawn from their parent's particles come after it (at any depth): they read this frame's particles.
	// Indices into gameObjects_, not pointers (nothing is added or removed in this loop, but addresses are not stable)
	std::vector<size_t> emitters;
	std::unordered_map<uint32_t, int> emitterOf; // object id -> index in `emitters`
	for (size_t i = 0; i < gameObjects_.size(); ++i) {
		if (!gameObjects_[i].components.Has(kGpuParticlesComponent)) continue;
		emitterOf[gameObjects_[i].id] = static_cast<int>(emitters.size());
		emitters.push_back(i);
	}
	std::vector<int> spawnParent(emitters.size(), -1);
	for (size_t k = 0; k < emitters.size(); ++k) {
		const GameObject& obj = gameObjects_[emitters[k]];
		const auto* q = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
		const auto parent = q && q->spawnFromParent && obj.parentId >= 0 ? emitterOf.find(static_cast<uint32_t>(obj.parentId)) : emitterOf.end();
		if (parent != emitterOf.end()) spawnParent[k] = parent->second;
	}
	for (const size_t k : ParticleSpawnOrder(spawnParent)) {
		GameObject& obj = gameObjects_[emitters[k]];
		auto* p = obj.isActive ? obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent) : nullptr;
		if (!p || EffectPreviewSilenced(obj.id)) continue; // not simulated this frame = not drawn (GpuParticles::EndFrame)
		// Going back in time (a new Play) or a long gap (loading) must not produce a jump
		float deltaTime = (p->lastTime < 0.0) ? 0.0f : std::clamp(static_cast<float>(now - p->lastTime), 0.0f, 0.1f);
		p->lastTime = now;
		// In Edit an effect plays only in the Effect Editor's preview (slower, faster or paused); the others stay quiet
		const uint32_t effectRoot = inPlay ? 0 : EffectRootOf(obj.id);
		if (effectRoot != 0 && effectRoot == effectPreviewRoot_) {
			deltaTime = std::clamp(effectPreviewStep_, 0.0f, 0.1f); // the same step as the effect's clock (speed, pause, seek)
		}
		uint32_t emit = static_cast<uint32_t>((std::max)(p->burst, 0));
		p->burst = 0;
		bool emitting = EffectiveEmitting(p->effectGate, p->emitting);
		if (effectRoot != 0 && effectRoot != effectPreviewRoot_) emitting = false;
		if (emitting) emit += GpuParticleEmitCount(p->emitRate, deltaTime, p->emitCarry);

		GpuParticleSettings settings;
		settings.capacity = static_cast<uint32_t>((std::max)(p->capacity, 1));
		settings.lifeMin = p->lifeMin;
		settings.lifeMax = p->lifeMax;
		settings.speedMin = p->speedMin;
		settings.speedMax = p->speedMax;
		settings.spreadDegrees = p->spreadDegrees;
		settings.direction = TransformUtil::TransformDirection(p->direction, obj.worldMatrix); // turns with the object
		settings.gravity = p->gravity;
		settings.drag = p->drag;
		settings.sizeStart = p->sizeStart;
		settings.sizeEnd = p->sizeEnd;
		const auto bright = [&](const Vector4& c) { return Vector4{ c.x * p->intensity, c.y * p->intensity, c.z * p->intensity, c.w }; };
		settings.colorStart = bright(p->colorStart);
		settings.colorEnd = bright(p->colorEnd);
		settings.useMiddleKey = p->useMiddleKey;
		settings.middleTime = p->middleTime;
		settings.sizeMiddle = p->sizeMiddle;
		settings.colorMiddle = bright(p->colorMiddle);
		settings.collideWithFloor = p->collideWithFloor;
		settings.floorHeight = p->floorHeight;
		settings.bounce = p->bounce;
		settings.additive = p->additive;
		ApplyGpuParticleShape(*p, obj.worldMatrix, settings);
		settings.textureHandle = p->texture[0] != '\0' ? TextureManager::GetInstance()->LoadTexture(ResolveAssetPath(p->texture)) : ParticleSpriteTexture(p->sprite);
		if (p->material[0] != '\0') {
			if (const EffectMaterialEntry* material = GetEffectMaterial(p->material); material && material->ok) {
				settings.material = material->key;
				for (size_t slot = 0; slot < material->textureHandles.size() && slot < GpuParticles::kMaterialTextures; ++slot) {
					settings.materialTextures[slot] = material->textureHandles[slot];
				}
			}
		}
		if (p->graph[0] != '\0') {
			if (const EffectMaterialEntry* graph = GetParticleGraph(p->graph); graph && graph->ok) {
				settings.graph = graph->key;
				const auto values = ResolveGraphParameterValues(graph->parameters, p->parsedParameters.Get(p->parameters),
					GraphParameterOverrides(obj.id, kGpuParticlesComponent));
				for (size_t i = 0; i < GpuParticles::kGraphParameters && i < values.size(); ++i) settings.graphParams[i] = values[i];
			}
		}

		if (p->DrawsModels()) {
			Model* model = Model::CreateCube();
			if (p->model[0] != '\0') {
				const std::filesystem::path file(ResolveAssetPath(p->model));
				if (Model* own = Model::CreateFromFile(file.parent_path().string(), file.filename().string())) model = own;
			}
			if (model && !model->GetMeshes().empty()) {
				const MeshData& mesh = model->GetMeshes().front(); // shortcut: the first mesh of a model with several
				settings.mesh.vertices = mesh.vbView;
				settings.mesh.indices = mesh.ibView;
				settings.mesh.indexCount = static_cast<uint32_t>(mesh.indices.size());
				float extent = 1.0f; // the largest full size of the mesh
				model->GetBounds(settings.mesh.center, extent);
				settings.mesh.halfExtent = extent * 0.5f;
				if (p->texture[0] == '\0') settings.textureHandle = mesh.textureHandle != 0 ? mesh.textureHandle : TextureManager::GetInstance()->GetDefaultWhiteTexture();
			}
		}
		if (p->spawnFromParent && obj.parentId >= 0) {
			const GameObject* parent = FindGameObjectById(static_cast<uint32_t>(obj.parentId), false);
			if (parent && parent->isActive && parent->components.Has(kGpuParticlesComponent)) {
				settings.parentEmitter = parent->id;
				settings.parentAgeMin = p->parentAgeMin;
				settings.inheritVelocity = p->inheritVelocity;
				settings.inheritSize = p->inheritSize;
				settings.inheritRotation = p->inheritRotation;
				settings.followParent = p->followParent;
			}
		}
		const Vector3 origin{ obj.worldMatrix.m[3][0], obj.worldMatrix.m[3][1], obj.worldMatrix.m[3][2] };
		GpuParticles::GetInstance()->Simulate(cmdList, obj.id, origin, deltaTime, emit, settings);
	}
	if (MaterialPreviewActive() && materialEditor_.graph.kind != GraphKind::Mesh) SimulateMaterialPreview(cmdList, wallClock); // mesh graphs draw a model instead
	GpuParticles::GetInstance()->EndFrame();
}

namespace {
	// Far below the scene: the preview emitter is never drawn in the views, but it should not even be near them
	const Vector3 kMaterialPreviewOrigin{ 0.0f, -10000.0f, 0.0f };
}

PreviewClaimant EditorSuite::PreviewOwner() const
{
#ifdef USE_IMGUI
	if (!modelPreviewRT_.IsInitialized()) return PreviewClaimant::None;
	PreviewWants wants;
	wants.model = previewModel_ && previewObject3d_;
	// One Effect Studio: the effect's preview while it shows an effect, else the open graph's
	// Screen graphs have no preview of their own yet (they will show in the Game view)
	wants.graph = EffectStudioOpen() && !materialEditorPath_.empty() && !studioGraphHidden_ && materialEditor_.graph.kind != GraphKind::Screen;
	wants.effect = EffectStudioOpen() && effectPreviewRoot_ != 0 && sceneState_ == EditorSceneState::Edit;
	return PickPreviewOwner(wants, previewLastUsed_);
#else
	return PreviewClaimant::None;
#endif
}

bool EditorSuite::MaterialPreviewActive() const
{
	return PreviewOwner() == PreviewClaimant::GraphWindow;
}

void EditorSuite::DrawOrbitPreviewImage(const char* id, float side, OrbitView& view, const char* tooltip)
{
#ifdef USE_IMGUI
	// A button under the picture owns the mouse: dragging turns the camera instead of moving the window
	const ImVec2 at = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton(id, ImVec2(side, side));
	ImGui::GetWindowDrawList()->AddImage(ImTextureRef((ImTextureID)modelPreviewRT_.GetSrvGPUHandle().ptr), at, ImVec2(at.x + side, at.y + side));
	const ImVec2 drag = ImGui::IsItemActive() ? ImGui::GetIO().MouseDelta : ImVec2(0.0f, 0.0f);
	float wheel = 0.0f;
	if (ImGui::IsItemHovered()) {
		ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY); // the wheel zooms instead of scrolling the window
		wheel = ImGui::GetIO().MouseWheel;
	}
	OrbitInput(view, drag.x, drag.y, wheel);
	ImGui::SetItemTooltip("%s", tooltip);
#else
	(void)id;
	(void)side;
	(void)view;
	(void)tooltip;
#endif
}

void EditorSuite::SimulateMaterialPreview(ID3D12GraphicsCommandList* cmdList, double wallClock)
{
	GpuParticleSettings settings;
	settings.capacity = 160;
	settings.lifeMin = 1.2f;
	settings.lifeMax = 2.0f;
	settings.speedMin = 0.2f;
	settings.speedMax = 0.6f;
	settings.spreadDegrees = 180.0f;
	settings.sizeStart = 0.9f;
	settings.sizeEnd = 0.6f;
	settings.colorStart = { 1.0f, 1.0f, 1.0f, 1.0f };
	settings.colorEnd = { 1.0f, 1.0f, 1.0f, 0.0f };
	settings.additive = false;
	settings.shape = static_cast<uint32_t>(GpuParticleShape::Sphere);
	settings.shapeRadius = 0.6f;
	settings.textureHandle = SoftCircleTexture();
	uint64_t key = 0;
	if (materialEditor_.graph.kind == GraphKind::Particle) {
		// A particle graph decides everything itself; its parameters at their defaults
		if (const EffectMaterialEntry* graph = GetParticleGraph(materialEditorPath_); graph && graph->ok) {
			key = graph->key;
			settings.graph = key;
			for (size_t i = 0; i < graph->parameters.size() && i < GpuParticles::kGraphParameters; ++i) settings.graphParams[i] = graph->parameters[i].value;
		}
	} else if (const EffectMaterialEntry* material = GetEffectMaterial(materialEditorPath_); material && material->ok) {
		key = material->key;
		settings.material = key;
		for (size_t slot = 0; slot < material->textureHandles.size() && slot < GpuParticles::kMaterialTextures; ++slot) {
			settings.materialTextures[slot] = material->textureHandles[slot];
		}
	}
	// A new material starts a fresh cloud with a burst: a different capacity makes GpuParticles drop the old particles
	uint32_t emit = 0;
	if (!materialPreviewStarted_ || key != materialPreviewKey_) {
		materialPreviewKey_ = key;
		materialPreviewStarted_ = true;
		materialPreviewLast_ = wallClock;
		materialPreviewCapacity_ = materialPreviewCapacity_ == 160u ? 161u : 160u;
		emit = 60;
	}
	settings.capacity = materialPreviewCapacity_;
	const float dt = std::clamp(static_cast<float>(wallClock - materialPreviewLast_), 0.0f, 0.1f);
	materialPreviewLast_ = wallClock;
	emit += GpuParticleEmitCount(40.0f, dt, materialPreviewCarry_);
	GpuParticles::GetInstance()->Simulate(cmdList, GpuParticles::kPreviewEmitterId, kMaterialPreviewOrigin, dt, emit, settings);
}

void EditorSuite::UpdateTrails()
{
	const bool inPlay = sceneState_ != EditorSceneState::Edit || IsStandaloneMode();
	for (GameObject& obj : gameObjects_) {
		TrailComponent* trail = obj.components.Get<TrailComponent>(kTrailComponent);
		if (!trail) continue;
		// In Edit only the effect the Effect Editor previews draws its trails, on the preview clock
		const bool previewed = !inPlay && effectPreviewRoot_ != 0 && EffectRootOf(obj.id) == effectPreviewRoot_;
		if (!inPlay && !previewed) {
			trail->ribbon.Clear();
			continue;
		}
		const Vector3 head{ obj.worldMatrix.m[3][0], obj.worldMatrix.m[3][1], obj.worldMatrix.m[3][2] };
		const bool emitting = EffectiveEmitting(trail->effectGate, trail->emitting);
		trail->ribbon.Update(head, previewed ? effectPreviewClock_ : gameTime_, StyleOf(*trail), emitting && obj.isActive);
	}
}

void EditorSuite::DrawDecals(ID3D12GraphicsCommandList* cmdList, const Camera& camera, RenderTexture& target, uint32_t viewIndex)
{
	DrawDecalMarks(cmdList, camera, target, 0);
	// Not in the depth the decals read: drawn over the marks like anything else in front of the floor
	for (Object3d* held : decalExcluded_) held->Draw(cmdList);
	decalExcluded_.clear();
	// Opaque pass (including decal-excluded characters/rigidbodies) is done: unbind normal/ambient MRT,
	// copy opaque color/depth ONLY when a visible translucent mesh graph reads the scene, and publish view textures.
	target.EndOpaqueMrt(cmdList);
	if (GraphicPipeline* pipeline = RizeEngine::GetGraphicPipeline()) {
		pipeline->SetMrtActive(false);
	}
	const bool needOpaqueCopy = std::any_of(translucent_.begin(), translucent_.end(), [](const TranslucentDraw& d) { return d.readsScene; });
	const bool copied = needOpaqueCopy && target.CopyOpaqueScene(cmdList);
	Object3d::StaticSetViewTextures(BindViewTextures(viewIndex, target, copied));
	// See-through mesh graphs last, before particles: Alpha Blend far to near, then Additive (order does not matter)
	std::stable_sort(translucent_.begin(), translucent_.end(), [](const TranslucentDraw& a, const TranslucentDraw& b) {
		if (a.sorted != b.sorted) return a.sorted;
		return a.sorted && a.distance > b.distance;
	});
	for (const TranslucentDraw& draw : translucent_) draw.object->Draw(cmdList);
	translucent_.clear();
}

void EditorSuite::DrawDecalMarks(ID3D12GraphicsCommandList* cmdList, const Camera& camera, RenderTexture& target, uint32_t onlyEffectRoot)
{
	std::vector<DecalDraw> decals;
	for (GameObject& obj : gameObjects_) {
		const DecalComponent* decal = obj.isActive ? obj.components.Get<DecalComponent>(kDecalComponent) : nullptr;
		if (!decal || EffectLayerHidden(obj.id)) continue;
		if (onlyEffectRoot != 0 && EffectRootOf(obj.id) != onlyEffectRoot) continue; // the Effect Studio Viewer: its effect only
		DecalDraw draw;
		draw.world = obj.worldMatrix;
		draw.color = { decal->color.x * decal->intensity, decal->color.y * decal->intensity, decal->color.z * decal->intensity, decal->color.w * EffectLayerOpacity(obj.id) };
		draw.edgeFade = decal->edgeFade;
		draw.angleFadeDegrees = decal->angleFade;
		draw.roughness = decal->roughness;
		draw.lit = decal->decalLit && !decal->additive;
		draw.additive = decal->additive;
		draw.textureHandle = decal->texture[0] != '\0' ? TextureManager::GetInstance()->LoadTexture(ResolveAssetPath(decal->texture)) : SoftCircleTexture();
		draw.normalMapHandle = decal->normalMap[0] != '\0' ? TextureManager::GetInstance()->LoadTexture(ResolveAssetPath(decal->normalMap), true) : 0u;
		decals.push_back(draw);
	}
	if (!decals.empty() && target.IsDepthReadable()) {
		target.BeginColorOnlyWithDepthRead(cmdList);
		LightGroup* activeLights = (onlyEffectRoot != 0) ? previewLights_.get() : lights_;
		const D3D12_GPU_DESCRIPTOR_HANDLE normalSrv = target.HasSceneGbuffer() ? target.GetNormalSrvGPUHandle() : D3D12_GPU_DESCRIPTOR_HANDLE{};
		DecalRenderer::GetInstance()->Draw(
			cmdList, camera, target.GetDepthSrvGPUHandle(), normalSrv, activeLights,
			shadowMap_.GetSrvGPUHandle(), shadowMap_.GetLocalShadowsSrvGPUHandle(), environmentProbe_.GetSrv(),
			target.GetWidth(), target.GetHeight(), decals);
		target.EndColorOnlyWithDepthRead(cmdList);
	}
}

bool EditorSuite::EffectPanelPreviewActive() const
{
	return PreviewOwner() == PreviewClaimant::EffectEditor;
}

void EditorSuite::DrawMeshGraphPreview(ID3D12GraphicsCommandList* cmdList, Camera& camera)
{
#ifdef USE_IMGUI
	// The open mesh graph on a sphere, a cube or the selected object's model, at the preview origin, PBR-lit by the preview light
	const GameObject* selected = (selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size())) ? &gameObjects_[selectedObjectIndex_] : nullptr;
	Model* model = meshPreviewShape_ == 1 ? Model::CreateCube() : Model::CreateSphere();
	if (meshPreviewShape_ == 2 && selected && selected->hasMesh) {
		if (Model* own = ResolveMeshModel(*selected)) model = own;
	}
	if (!model) return;
	if (!meshPreviewObject_) {
		meshPreviewObject_ = std::make_unique<Object3d>();
		meshPreviewObject_->Initialize();
	}
	Object3d& preview = *meshPreviewObject_;
	if (preview.GetModel() != model) preview.SetModel(model);
	Vector3 center{};
	float extent = 1.0f;
	model->GetBounds(center, extent);
	const float scale = 1.6f / (std::max)(extent, 0.001f); // every model about as big as the sphere
	preview.worldTransform.scale = { scale, scale, scale };
	preview.worldTransform.rotation = { 0.0f, 0.0f, 0.0f };
	preview.worldTransform.rotationQuat = Quaternion::Identity();
	preview.worldTransform.translation = { kMaterialPreviewOrigin.x - center.x * scale, kMaterialPreviewOrigin.y - center.y * scale, kMaterialPreviewOrigin.z - center.z * scale };
	if (Material* mat = preview.GetMaterial()) {
		*mat = Material{};
		mat->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		mat->enableLighting = 1;
		mat->lightingType = 6; // PBR: roughness and metallic show
		mat->roughness = 0.5f;
		mat->uvTiling = { 1.0f, 1.0f };
	}
	uint32_t albedo = meshPreviewShape_ == 2 && selected ? selected->textureHandle : 0;
	MaterialMaps maps;
	uint64_t key = 0;
	uint32_t previewInstances = 1;
	if (const EffectMaterialEntry* entry = GetMeshMaterial(materialEditorPath_); entry && entry->ok) {
		key = entry->key;
		MeshGraphConstants constants; // the graph's own defaults
		for (size_t i = 0; i < entry->parameters.size() && i < std::size(constants.params); ++i) constants.params[i] = entry->parameters[i].value;
		constants.shell = { static_cast<float>(entry->shellLayers), entry->shellLength, 0.0f, 0.0f };
		preview.SetGraphConstants(constants);
		if (entry->shellLayers > 1) previewInstances = static_cast<uint32_t>(entry->shellLayers);
		const std::vector<uint32_t>& slots = entry->textureHandles;
		if (!slots.empty() && slots[0] != 0) albedo = slots[0];
		maps.normal = slots.size() > 1 ? slots[1] : 0;
		maps.orm = slots.size() > 2 ? slots[2] : 0;
		maps.emissive = slots.size() > 3 ? slots[3] : 0;
	}
	preview.SetMeshGraph(key);
	preview.SetMeshGraphInstanceCount(previewInstances);
	preview.SetTextureHandle(albedo);
	preview.SetMaterialMaps(maps);
	camera.shaderTime = graphShaderTime_;
	camera.Update();
	preview.SetCamera(&camera);
	preview.Update(0.0f);
	if (previewLights_) {
		previewLights_->SetCameraPosition(camera.translation);
		previewLights_->SetView(camera, previewSceneRT_.GetWidth(), previewSceneRT_.GetHeight());
		Object3d::StaticSetLightGroup(previewLights_.get());
	}
	preview.Draw(cmdList);
	if (lights_) Object3d::StaticSetLightGroup(lights_);
#else
	(void)cmdList;
	(void)camera;
#endif
}

void EditorSuite::RenderPreviewPanel(ID3D12GraphicsCommandList* cmdList)
{
#ifdef USE_IMGUI
	// The graph window's preview emitter or the Effect Editor's effect, each on its own orbit camera
	const bool graph = MaterialPreviewActive();
	const GameObject* root = graph ? nullptr : FindGameObjectById(effectPreviewRoot_, false);
	if (!graph && !root) return;
	Camera& camera = graph ? materialPreviewCamera_ : effectPanelCamera_;
	camera.aspectRatio = 1.0f;
	camera.nearClip = 0.05f;
	camera.orthographic = false;
	// The effect's root moves with its preview motion: orbiting it keeps the effect in view wherever it is
	// The Viewer aims a little above the effect's feet (most effects rise from where they stand); the grid stays at the feet
	const Vector3 feet = graph ? kMaterialPreviewOrigin : Vector3{ root->worldMatrix.m[3][0], root->worldMatrix.m[3][1], root->worldMatrix.m[3][2] };
	const Vector3 target = graph ? feet : Vector3{ feet.x, feet.y + 1.0f, feet.z };
	const OrbitPose pose = OrbitAround(target, graph ? materialPreviewView_ : effectPanelView_);
	camera.fovY = graph ? 0.6f : 0.7f;
	camera.farClip = graph ? 100.0f : 1000.0f;
	camera.translation = pose.translation;
	camera.rotation = pose.rotation;
	camera.Update();
	static constexpr float kGraphBackground[4] = { 0.14f, 0.15f, 0.18f, 1.0f };
	previewSceneRT_.SetClearColor(graph ? kGraphBackground : &effectViewerBackground_.x);
	previewSceneRT_.BeginRender();
	if (graph && materialEditor_.graph.kind == GraphKind::Mesh) DrawMeshGraphPreview(cmdList, camera);
	else if (graph) GpuParticles::GetInstance()->DrawEmitter(cmdList, camera, GpuParticles::kPreviewEmitterId);
	else {
		if (effectViewerGrid_) {
			// A ground grid at the effect's feet: size and height read at a glance
			PrimitiveDrawer::GetInstance()->DrawEditorGrid(feet, 6, { 0.45f, 0.45f, 0.5f, 0.6f }, { 0.8f, 0.35f, 0.35f, 0.8f }, { 0.35f, 0.45f, 0.85f, 0.8f });
			PrimitiveDrawer::GetInstance()->Render(cmdList, camera);
		}
		DrawEffectMeshLayers(cmdList, camera, effectPreviewRoot_);
		DrawDecalMarks(cmdList, camera, previewSceneRT_, effectPreviewRoot_); // on the effect's meshes and the grid
		DrawEffects(cmdList, camera, previewSceneRT_, effectPreviewRoot_);
	}
	previewSceneRT_.EndRender();
	modelPreviewRT_.BeginRender(false);
	postProcess_.Resolve(cmdList, previewSceneRT_);
	modelPreviewRT_.EndRender();
#else
	(void)cmdList;
#endif
}

void EditorSuite::DrawEffectMeshLayers(ID3D12GraphicsCommandList* cmdList, Camera& camera, uint32_t rootId)
{
	// The Scene view prepared these objects this frame (model, mesh graph, constants): draw them again with this camera,
	// then give them their own camera back. Hidden layers (outside their time window) stay hidden.
	if (previewLights_) {
		previewLights_->SetCameraPosition(camera.translation);
		previewLights_->SetView(camera, previewSceneRT_.GetWidth(), previewSceneRT_.GetHeight());
		Object3d::StaticSetLightGroup(previewLights_.get());
	}
	for (GameObject& obj : gameObjects_) {
		if (!obj.isActive || !obj.hasMesh || !obj.meshEnabled || !obj.editObject3d || EffectLayerHidden(obj.id)) continue;
		if (EffectRootOf(obj.id) != rootId) continue;
		Object3d& look = *obj.editObject3d;
		look.SetCamera(&camera);
		look.Update(0.0f);
		look.Draw(cmdList);
		look.SetCamera(&editorCamera_);
		look.Update(0.0f);
	}
	if (lights_) Object3d::StaticSetLightGroup(lights_);
}

void EditorSuite::DrawEffects(ID3D12GraphicsCommandList* cmdList, const Camera& camera, RenderTexture& target, uint32_t onlyEffectRoot)
{
	(void)target;

	// One draw per blend mode, texture and material; blended ones first
	struct TrailBatch { std::vector<TrailVertex> vertices; std::vector<uint32_t> textures; };
	std::map<std::tuple<bool, uint32_t, uint64_t>, TrailBatch> trails;
	// Ribbons store the clock they were made on: the Effect Editor's preview has its own in Edit
	const bool editPreview = sceneState_ == EditorSceneState::Edit && !IsStandaloneMode() && effectPreviewRoot_ != 0;
	const double now = editPreview ? effectPreviewClock_ : gameTime_;
	std::vector<uint64_t> effectEmitters;
	for (GameObject& obj : gameObjects_) {
		if (onlyEffectRoot != 0) {
			if (EffectRootOf(obj.id) != onlyEffectRoot) continue;
			if (obj.components.Has(kGpuParticlesComponent)) effectEmitters.push_back(obj.id);
		}
		const TrailComponent* trail = obj.components.Get<TrailComponent>(kTrailComponent);
		if (!trail || trail->ribbon.PointCount() < 2 || EffectPreviewSilenced(obj.id)) continue;
		const uint32_t texture = trail->texture[0] != '\0' ? TextureManager::GetInstance()->LoadTexture(ResolveAssetPath(trail->texture)) : 0u;
		uint64_t material = 0;
		std::vector<uint32_t> materialTextures;
		if (trail->material[0] != '\0') {
			const EffectMaterialEntry* entry = GetEffectMaterial(trail->material);
			if (entry && entry->ok && TrailRenderer::GetInstance()->BuildMaterial(entry->key, entry->body, nullptr)) {
				material = entry->key;
				materialTextures = entry->textureHandles;
			}
		}
		TrailBatch& batch = trails[{ trail->additive, texture, material }];
		batch.textures = materialTextures;
		trail->ribbon.BuildMesh(camera.translation, now, StyleOf(*trail), batch.vertices);
	}
	for (auto& [key, batch] : trails) {
		batch.textures.resize(TrailRenderer::kMaterialTextures, 0u);
		TrailRenderer::GetInstance()->Draw(cmdList, camera, batch.vertices, std::get<0>(key), std::get<1>(key), std::get<2>(key), batch.textures.data());
	}
	if (onlyEffectRoot != 0) GpuParticles::GetInstance()->DrawEmitters(cmdList, camera, effectEmitters);
	else GpuParticles::GetInstance()->Draw(cmdList, camera);
}
