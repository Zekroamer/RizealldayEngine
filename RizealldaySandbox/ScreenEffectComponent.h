#pragma once
#include "VfxComponents.h"
#include <algorithm>
#include <cstdint>
#include <format>
#include <vector>

inline constexpr const char* kScreenEffectComponent = "Screen Effect";

/// Data component "Screen Effect": a screen graph (.vfxscreen.json) or an engine ScreenEffect shader drawn over the picture
/// while the object is active. Drawn after the scene's own Screen Effects list and before the scripts' slots.
struct ScreenEffectComponent {
	char effect[260] = "";      // Assets/....vfxscreen.json, or a file in shaders/ (ScreenEffect.RadialBlur.PS.hlsl)
	char parameters[512] = {};  // this object's values: graph parameters by name, a shader file's as "gParams[i]"
	int priority = 0;           // among Screen Effect components: higher draws later, over lower ones
	float intensity = 1.0f;     // 0 = the scene unchanged, 1 = the full effect
	float innerRadius = 0.0f;   // full strength while the Game camera is this close
	float falloffRadius = 0.0f; // 0 = everywhere; else gone from this distance on

	// Runtime (not saved)
	ParsedGraphParameters parsedParameters;
	int effectGate = kEffectGateNone; // set by the effect it belongs to (Effect Timing), like an emitter's
};

/// How strong a Screen Effect is at `distance` from the camera: 1 inside the inner radius, 0 from the falloff radius on,
/// a straight fade between. A falloff radius of 0 (or less) = everywhere.
inline float ScreenEffectFalloff(float distance, float innerRadius, float falloffRadius)
{
	if (!(falloffRadius > 0.0f)) return 1.0f;
	if (!(distance >= 0.0f)) return 0.0f; // NaN
	const float inner = std::clamp(innerRadius, 0.0f, falloffRadius);
	if (distance <= inner) return 1.0f;
	if (distance >= falloffRadius) return 0.0f;
	return 1.0f - (distance - inner) / (falloffRadius - inner);
}

struct ScreenEffectCandidate {
	uint32_t id = 0;
	int priority = 0;
};

/// The order Screen Effect components draw in: lower Priority first (a later one draws over it), the older object first
/// within one Priority. Over `limit`, the lowest Priorities are left out.
inline std::vector<uint32_t> ScreenEffectDrawOrder(std::vector<ScreenEffectCandidate> candidates, size_t limit)
{
	std::sort(candidates.begin(), candidates.end(), [](const ScreenEffectCandidate& a, const ScreenEffectCandidate& b) {
		return a.priority != b.priority ? a.priority < b.priority : a.id < b.id;
	});
	const size_t skip = candidates.size() > limit ? candidates.size() - limit : 0;
	std::vector<uint32_t> order;
	for (size_t i = skip; i < candidates.size(); ++i) order.push_back(candidates[i].id);
	return order;
}

/// The name a shader file's gParams[i] goes by in the parameter text, SetEffectParameter and the Timeline
inline std::string ScreenShaderParameterName(size_t index) { return std::format("gParams[{}]", index); }

/// gParams of a Screen Effect. A graph (graphParameters != nullptr): ResolveGraphParameterValues. A shader file: each
/// gParams[i] from "gParams[i]" in the object's values, replaced by an override of that name; the rest stays 0.
inline std::array<Vector4, kMaxGraphParameters> ResolveScreenEffectParameters(const std::vector<GraphParameter>* graphParameters,
	const std::map<std::string, Vector4>& objectValues, const std::map<std::string, Vector4>* overrides)
{
	if (graphParameters) return ResolveGraphParameterValues(*graphParameters, objectValues, overrides);
	std::array<Vector4, kMaxGraphParameters> result{};
	for (size_t i = 0; i < result.size(); ++i) {
		const std::string name = ScreenShaderParameterName(i);
		if (const auto it = objectValues.find(name); it != objectValues.end()) result[i] = it->second;
		if (overrides) {
			if (const auto it = overrides->find(name); it != overrides->end()) result[i] = it->second;
		}
	}
	return result;
}
