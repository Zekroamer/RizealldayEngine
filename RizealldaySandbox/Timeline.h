#pragma once
#include "math/Vector3.h"
#include "math/Quaternion.h"
#include <string>
#include <vector>

// A sequence for cutscenes and scripted moments: keyframes that move objects, named events for scripts.
// Pure data and math; the asset is a .timeline.json file.

/// GraphParameter: a Graph parameter of the object's Mesh Material / GPU Particles / Screen Effect graph (TimelineTrack::parameter);
/// a Float uses x, a Float3 x y z, a colour x y z with alpha 1
/// VatTime: the VAT playback time (seconds, x) of the object's Mesh Material; the Timeline holds it while it plays
/// ScreenIntensity: the Intensity (0..1, x) of the object's Screen Effect, in place of its own while the Timeline plays
/// FocusDistance: Depth of Field focus distance (world units, x); overrides postSettings_.focusDistance while playing
/// TimeOfDay: Procedural sky time of day (hours 0..24, x); updates skybox timeOfDay while playing
enum class TimelineProperty : int { Position, Rotation, Scale, GraphParameter, VatTime, ScreenIntensity, FocusDistance, TimeOfDay };

struct TimelineKey {
	float time = 0.0f;
	Vector3 value{ 0.0f, 0.0f, 0.0f };
	bool smooth = true; // ease in and out towards the next key; false = constant speed
};

struct TimelineTrack {
	std::string target; // object name (fallback when targetId == 0 or not found)
	uint32_t targetId = 0; // optional stable GameObject ID
	TimelineProperty property = TimelineProperty::Position;
	std::vector<TimelineKey> keys; // sorted by time
	std::string parameter;         // GraphParameter tracks: the parameter's name

	Vector3 Sample(float time) const;
	/// Rotation tracks: keys are Euler angles, played back along the shortest turn between them
	Quaternion SampleRotation(float time) const;
	/// Replaces a key at the same time (within 1 ms), otherwise inserts it in order. Returns its index.
	size_t SetKey(const TimelineKey& key);
};

struct TimelineEvent {
	float time = 0.0f;
	std::string name;
};

struct Timeline {
	float duration = 5.0f;
	std::vector<TimelineTrack> tracks;
	std::vector<TimelineEvent> events;

	TimelineTrack& FindOrAddTrack(const std::string& target, TimelineProperty property, uint32_t targetId = 0, const std::string& parameter = {});
	/// Events with from < time <= to; a loop that wraps (to < from) also collects the start of the next pass
	std::vector<const TimelineEvent*> EventsBetween(float from, float to) const;
	std::string ToJson() const;
	static bool FromJson(const std::string& text, Timeline& out);
};

/// Next playback time. finished = a timeline without loop reached its end.
float TimelineAdvance(float time, float deltaTime, float duration, bool loop, bool& finished);

inline constexpr const char* kTimelineComponent = "Timeline";

/// Plays a Timeline asset during Play. Scripts: SetComponentBool("Timeline", "playing", true), SetComponentFloat("Timeline", "time", 0).
struct TimelineComponent {
	char timeline[260] = {};
	bool playing = true; // a saved true = starts with Play
	bool loop = false;
	float speed = 1.0f;
	float time = 0.0f;
};
