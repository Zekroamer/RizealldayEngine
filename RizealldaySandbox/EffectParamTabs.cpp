#include "EffectParamTabs.h"

namespace {
	using enum EffectParamTab;
	constexpr const char* kParticles = "GPU Particles";
	constexpr const char* kTrail = "Trail";

	constexpr EffectParamEntry kEntries[] = {
		// GPU Particles (size and colour keys are drawn as a curve / gradient in their tab)
		{ kParticles, "emitting", Common },
		{ kParticles, "lifeMin", Common, "lifeMax" },
		{ kParticles, "capacity", Common },
		{ kParticles, "emitRate", Spawn },
		{ kParticles, "burst", Spawn },
		{ kParticles, "spawnBurst", Spawn },
		{ kParticles, "shape", Spawn },
		{ kParticles, "shapeRadius", Spawn },
		{ kParticles, "boxExtents", Spawn },
		{ kParticles, "spawnFromParent", Spawn },
		{ kParticles, "parentAgeMin", Spawn },
		{ kParticles, "inheritVelocity", Spawn },
		{ kParticles, "inheritSize", Spawn },
		{ kParticles, "inheritRotation", Spawn },
		{ kParticles, "followParent", Spawn },
		{ kParticles, "velocityMode", Position },
		{ kParticles, "speedMin", Position, "speedMax" },
		{ kParticles, "direction", Position },
		{ kParticles, "spreadDegrees", Position },
		{ kParticles, "gravity", Position },
		{ kParticles, "drag", Position },
		{ kParticles, "collideWithFloor", Position },
		{ kParticles, "floorHeight", Position },
		{ kParticles, "bounce", Position },
		{ kParticles, "uprightBillboard", Rotation },
		{ kParticles, "sizeStart", Scale },
		{ kParticles, "sizeMiddle", Scale },
		{ kParticles, "sizeEnd", Scale },
		{ kParticles, "useMiddleKey", Scale },
		{ kParticles, "middleTime", Scale },
		{ kParticles, "stretchFactor", Scale },
		{ kParticles, "colorStart", Color },
		{ kParticles, "colorMiddle", Color },
		{ kParticles, "colorEnd", Color },
		{ kParticles, "intensity", Color },
		{ kParticles, "renderMode", Render },
		{ kParticles, "model", Render },
		{ kParticles, "texture", Render },
		{ kParticles, "sprite", Render },
		{ kParticles, "additive", Render },
		{ kParticles, "material", Advanced },
		{ kParticles, "graph", Advanced },
		{ kParticles, "parameters", Advanced },
		// Trail
		{ kTrail, "emitting", Common },
		{ kTrail, "lifetime", Common },
		{ kTrail, "minDistance", Spawn },
		{ kTrail, "widthStart", Scale },
		{ kTrail, "widthEnd", Scale },
		{ kTrail, "colorStart", Color },
		{ kTrail, "colorEnd", Color },
		{ kTrail, "intensity", Color },
		{ kTrail, "texture", Render },
		{ kTrail, "additive", Render },
		{ kTrail, "material", Advanced },
	};
}

std::span<const EffectParamEntry> EffectParamEntries()
{
	return kEntries;
}

const EffectParamEntry* FindEffectParam(std::string_view component, std::string_view field)
{
	for (const EffectParamEntry& entry : kEntries) {
		if (component == entry.component && field == entry.field) return &entry;
	}
	return nullptr;
}
