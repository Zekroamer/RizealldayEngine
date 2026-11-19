#pragma once
#include "NodeGraph.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <string>
#include <vector>

// Values that follow an effect layer's time (pure). A layer is a child of an effect root (EffectTiming.h); its curves
// run from 0 (the layer starts) to 1 (it stops), so a mesh can grow and fade, a decal can fade out, a dissolve can run.

inline constexpr const char* kEffectCurvesComponent = "Effect Curves";

/// Data component "Effect Curves". Keys are saved as text "t:x[ y z w];..." (empty = the curve is not used).
struct EffectCurvesComponent {
	char scale[256] = "";         // multiplies the object's scale
	char opacity[256] = "";       // Decal: multiplies its opacity
	char parameter[64] = "";      // a Graph parameter of the object's Mesh Material or GPU Particles graph
	char parameterKeys[512] = ""; // its value: x for a number, x y z w for a vector or a colour
};

/// Keys sorted by time, at most kMaxGraphKeys; text that is not a key is skipped
inline std::vector<GraphKey> ParseCurveKeys(const char* text)
{
	std::vector<GraphKey> keys;
	const char* p = text ? text : "";
	while (*p != '\0' && keys.size() < kMaxGraphKeys) {
		char* end = nullptr;
		const float time = std::strtof(p, &end);
		if (end == p || *end != ':') { // not "t:..."; go to the next key
			while (*p != '\0' && *p != ';') ++p;
			if (*p == ';') ++p;
			continue;
		}
		p = end + 1;
		float v[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		int count = 0;
		while (count < 4) {
			const float value = std::strtof(p, &end);
			if (end == p) break;
			v[count++] = value;
			p = end;
		}
		if (count == 1) v[1] = v[2] = v[3] = v[0]; // a number fills every channel
		if (count > 0 && std::isfinite(time)) keys.push_back({ std::clamp(time, 0.0f, 1.0f), { v[0], v[1], v[2], v[3] } });
		while (*p != '\0' && *p != ';') ++p;
		if (*p == ';') ++p;
	}
	std::stable_sort(keys.begin(), keys.end(), [](const GraphKey& a, const GraphKey& b) { return a.time < b.time; });
	return keys;
}

/// `channels` = 1 writes only x (numbers), 4 writes x y z w
inline std::string FormatCurveKeys(const std::vector<GraphKey>& keys, int channels = 1)
{
	std::string text;
	for (const GraphKey& k : keys) {
		if (!text.empty()) text += ';';
		text += channels == 1 ? std::format("{:g}:{:g}", k.time, k.value.x)
			: std::format("{:g}:{:g} {:g} {:g} {:g}", k.time, k.value.x, k.value.y, k.value.z, k.value.w);
	}
	return text;
}

/// Straight lines between the keys, flat before the first and after the last
inline Vector4 SampleCurveKeys(const std::vector<GraphKey>& keys, float t)
{
	if (keys.empty()) return { 0.0f, 0.0f, 0.0f, 0.0f };
	if (!(t > keys.front().time)) return keys.front().value; // also NaN
	if (t >= keys.back().time) return keys.back().value;
	for (size_t i = 1; i < keys.size(); ++i) {
		if (t > keys[i].time) continue;
		const GraphKey& a = keys[i - 1];
		const GraphKey& b = keys[i];
		const float w = b.time > a.time ? (t - a.time) / (b.time - a.time) : 1.0f;
		return { a.value.x + (b.value.x - a.value.x) * w, a.value.y + (b.value.y - a.value.y) * w,
			a.value.z + (b.value.z - a.value.z) * w, a.value.w + (b.value.w - a.value.w) * w };
	}
	return keys.back().value;
}

/// Where a layer is in its own time: 0 at its start, 1 at its end (a layer without a Duration stays at 0)
inline float EffectLayerProgress(float startDelay, float duration, float time)
{
	if (!(duration > 0.0f) || !std::isfinite(time)) return 0.0f;
	return std::clamp((time - startDelay) / duration, 0.0f, 1.0f);
}
