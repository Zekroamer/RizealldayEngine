#pragma once
#include "math/Vector3.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <format>
#include <string>
#include <string_view>
#include <vector>

// Layered effects are prefabs: a root object with an "Effect Timing" component and child objects with
// GPU Particles / Trail (the layers). This header is the pure timing logic; EditorSuite_Effects.cpp applies it.

inline constexpr const char* kEffectTimingComponent = "Effect Timing";
inline constexpr const char* kEffectPlayerComponent = "Effect Player";

/// Plays an effect asset (an effect prefab) at its object in Play: the instance becomes a child of the object
struct EffectPlayerComponent {
	char effect[260] = "";  // Assets/.../<Name>.prefab.json (root with Effect Timing)
	bool playOnStart = true;
	bool loop = false;      // start over instead of ending (overrides the asset's own Loop)
	bool despawnWhenDone = false; // remove the instance once it ended (else it stays, quiet, under the player)
	// Runtime, not saved
	bool played = false;
};

/// "Assets/Effects/Hit Spark.prefab.json" -> "Hit Spark" (prefabs are found by file name); "" when it is not a prefab
inline std::string EffectPrefabName(const std::string& path)
{
	constexpr std::string_view kSuffix = ".prefab.json";
	const size_t slash = path.find_last_of("/\\");
	std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
	if (file.size() <= kSuffix.size() || !file.ends_with(kSuffix)) return {};
	file.resize(file.size() - kSuffix.size());
	return file;
}

/// When an effect layer emits, and the impact pulse it fires when it starts
struct EffectTimingComponent {
	float startDelay = 0.0f;     // seconds after the effect starts
	float duration = 1.0f;       // how long this layer emits; 0 = until the effect is removed
	bool loop = false;           // root: start over when every layer stopped emitting
	bool despawnWhenDone = true; // root, in Play: the instance goes back to its pool when its last particles died
	float pulseBloom = 0.0f;     // impact pulse fired when this layer starts (all 0 = none)
	float pulseBlur = 0.0f;
	float pulseShake = 0.0f;
	float pulseSeconds = 0.3f;

	// Runtime, not saved (kept on the root)
	float time = 0.0f;
	bool finished = false;
	std::vector<uint32_t> started; // layers whose start (burst, pulse) already fired this round
};

/// Starting points of the Effect Editor and GameObject > Visual Effects
inline constexpr const char* kEffectTemplates[] = { "Blank", "Hit Spark", "Explosion", "Magic Aura", "Slash Trail", "Tornado", "Firework" };

enum class EffectPhase { Waiting, Emitting, Done };

inline EffectPhase EffectLayerPhase(float startDelay, float duration, float time)
{
	if (time < startDelay) return EffectPhase::Waiting;
	if (duration <= 0.0f || time < startDelay + duration) return EffectPhase::Emitting;
	return EffectPhase::Done;
}

struct EffectLayerWindow {
	float startDelay = 0.0f;
	float duration = 0.0f;
	float tail = 0.0f; // how long its last particles / trail points live after it stops
};

/// When the last layer is finished; with `includeTail` the particles it emitted last have died too.
/// Infinite when a layer emits until the effect is removed.
inline float EffectLength(const std::vector<EffectLayerWindow>& layers, bool includeTail = true)
{
	float length = 0.0f;
	for (const EffectLayerWindow& layer : layers) {
		if (layer.duration <= 0.0f) return std::numeric_limits<float>::infinity();
		length = (std::max)(length, layer.startDelay + layer.duration + (includeTail ? (std::max)(layer.tail, 0.0f) : 0.0f));
	}
	return length;
}

/// A looping effect starts over only when every layer stopped: one layer with Duration 0 keeps it from ever restarting
inline bool EffectLoopNeverRestarts(const std::vector<EffectLayerWindow>& layers, bool loop)
{
	return loop && std::isinf(EffectLength(layers, false));
}

struct EffectClock {
	float time = 0.0f;
	bool restarted = false; // a loop started over this step
	bool finished = false;  // a one-shot effect reached its end this step
};

/// One step of an effect's clock. `length` is the loop period or the full length of a one-shot effect.
inline EffectClock AdvanceEffect(float time, float deltaTime, float length, bool loop)
{
	EffectClock clock{ time };
	if (!std::isfinite(deltaTime) || deltaTime < 0.0f) return clock;
	clock.time = time + deltaTime;
	if (!std::isfinite(length) || clock.time < length) return clock;
	if (loop && length > 0.0f) {
		clock.time = std::fmod(clock.time, length);
		clock.restarted = true;
	} else {
		clock.time = length;
		clock.finished = true;
	}
	return clock;
}

/// Which part of a lane in the Effect Editor the mouse holds
enum class EffectLaneGrab { Body, Start, End };

struct EffectLaneTiming {
	float start = 0.0f;
	float duration = 0.0f; // 0 = emits until the effect is removed
};

/// A lane dragged by `deltaSeconds` since the mouse went down (always from the lane as it was then, so snapping does
/// not stick). Body moves it, Start / End move one edge. Times snap to 0.05 s; a lane is at least 0.05 s long.
/// An open-ended lane (duration 0) is drawn `shownDuration` long: moving it keeps it open, an edge gives it a length.
/// Effect time: stored in seconds, shown as seconds or frames (60 per second)
inline constexpr float kEffectFps = 60.0f;
inline constexpr float kEffectFrameSeconds = 1.0f / kEffectFps;
inline int EffectSecondsToFrames(float seconds) { return static_cast<int>(std::lround(seconds * kEffectFps)); }
inline float EffectFramesToSeconds(int frames) { return static_cast<float>(frames) / kEffectFps; }
/// The nearest multiple of step (step <= 0: unchanged)
inline float SnapEffectTime(float seconds, float step) { return step > 0.0f ? std::round(seconds / step) * step : seconds; }
/// "1.50 s" or "90 f"
inline std::string FormatEffectTime(float seconds, bool frames)
{
	return frames ? std::format("{} f", EffectSecondsToFrames(seconds)) : std::format("{:.2f} s", seconds);
}

inline EffectLaneTiming DragEffectLane(EffectLaneTiming lane, EffectLaneGrab grab, float deltaSeconds, float shownDuration, float snapSeconds = 0.05f)
{
	const float kShortest = (std::max)(snapSeconds, kEffectFrameSeconds);
	const auto snap = [&](float t) { return SnapEffectTime(t, snapSeconds); };
	if (!std::isfinite(deltaSeconds)) deltaSeconds = 0.0f;
	float start = (std::max)(lane.start, 0.0f);
	float end = start + (lane.duration > 0.0f ? lane.duration : (std::max)(shownDuration, kShortest));
	switch (grab) {
	case EffectLaneGrab::Body:
		start = (std::max)(snap(start + deltaSeconds), 0.0f);
		return { start, lane.duration > 0.0f ? lane.duration : 0.0f };
	case EffectLaneGrab::Start:
		start = std::clamp(snap(start + deltaSeconds), 0.0f, end - kShortest);
		break;
	case EffectLaneGrab::End:
		end = (std::max)(snap(end + deltaSeconds), start + kShortest);
		break;
	}
	return { start, end - start };
}

/// Edit-mode test movement of the previewed effect (the saved position does not change)
enum class EffectPreviewMotion { None, Circle, FigureEight, Line, Count };
inline constexpr const char* kEffectPreviewMotionNames[] = { "None", "Circle", "Figure Eight", "Line" };

/// Offset from the effect's position at `time`: `radius` world units, `cyclesPerSecond` rounds per second
inline Vector3 EffectPreviewOffset(EffectPreviewMotion motion, float radius, float cyclesPerSecond, float time)
{
	const float angle = 6.2831853f * cyclesPerSecond * time;
	switch (motion) {
	case EffectPreviewMotion::Circle: return { radius * std::cos(angle), 0.0f, radius * std::sin(angle) };
	case EffectPreviewMotion::FigureEight: return { radius * std::sin(angle), 0.5f * radius * std::sin(2.0f * angle), 0.0f }; // a sword swing
	case EffectPreviewMotion::Line: return { radius * std::sin(angle), 0.0f, 0.0f };
	default: return { 0.0f, 0.0f, 0.0f };
	}
}
