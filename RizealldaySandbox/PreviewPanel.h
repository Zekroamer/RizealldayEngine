#pragma once
#include "math/Vector3.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

// The editor's small preview picture (pure rules). One render target serves three windows: the Project panel's
// 3D model preview, the graph window and the Effect Editor. Only one of them can show a picture at a time.

enum class PreviewClaimant : uint8_t { None, ModelPreview, GraphWindow, EffectEditor };

struct PreviewWants {
	bool model = false;  // a 3D model is open in the Project panel's preview
	bool graph = false;  // the graph window has a graph open
	bool effect = false; // the Effect Editor previews an effect (Edit mode)
};

/// Who shows the picture: a model preview always wins (it is opened on purpose and closes quickly); between the
/// graph window and the Effect Editor the one the user worked in last wins, so neither takes it from the other.
inline PreviewClaimant PickPreviewOwner(const PreviewWants& wants, PreviewClaimant lastUsed)
{
	if (wants.model) return PreviewClaimant::ModelPreview;
	if (wants.graph && wants.effect) return lastUsed == PreviewClaimant::EffectEditor ? PreviewClaimant::EffectEditor : PreviewClaimant::GraphWindow;
	if (wants.graph) return PreviewClaimant::GraphWindow;
	if (wants.effect) return PreviewClaimant::EffectEditor;
	return PreviewClaimant::None;
}

/// What a window that wants the picture says while `owner` has it (English key for Tr)
inline const char* PreviewPausedReason(PreviewClaimant owner)
{
	switch (owner) {
	case PreviewClaimant::ModelPreview: return "Preview is paused while a 3D model preview is open in the Project panel.";
	case PreviewClaimant::GraphWindow: return "The graph window shows its preview now. Click in this window to see it here.";
	case PreviewClaimant::EffectEditor: return "The Effect Editor shows its effect now. Click in this window to see it here.";
	case PreviewClaimant::None: break;
	}
	return "";
}

/// A camera circling a point: drag turns (yaw, pitch), the wheel moves closer or farther
struct OrbitView {
	float yaw = 0.0f;
	float pitch = 0.0f;
	float distance = 4.0f;
};

struct OrbitPose {
	Vector3 translation{ 0.0f, 0.0f, 0.0f };
	Vector3 rotation{ 0.0f, 0.0f, 0.0f }; // Camera::rotation (pitch, yaw, roll)
};

inline constexpr float kOrbitMaxPitch = 1.4f;
inline constexpr float kOrbitMinDistance = 0.5f;
inline constexpr float kOrbitMaxDistance = 200.0f;

/// Where the camera stands to look at `target`: rotation (pitch, yaw) looks along +Z turned by yaw and tilted
/// down by pitch, so it steps back along that line
inline OrbitPose OrbitAround(const Vector3& target, const OrbitView& view)
{
	const float pitch = std::clamp(view.pitch, -kOrbitMaxPitch, kOrbitMaxPitch);
	const float distance = std::clamp(view.distance, kOrbitMinDistance, kOrbitMaxDistance);
	const Vector3 forward{ std::sin(view.yaw) * std::cos(pitch), -std::sin(pitch), std::cos(view.yaw) * std::cos(pitch) };
	OrbitPose pose;
	pose.translation = { target.x - forward.x * distance, target.y - forward.y * distance, target.z - forward.z * distance };
	pose.rotation = { pitch, view.yaw, 0.0f };
	return pose;
}

/// A mouse drag (pixels) and wheel steps applied to the view
inline void OrbitInput(OrbitView& view, float dragX, float dragY, float wheel)
{
	view.yaw += dragX * 0.01f;
	view.pitch = std::clamp(view.pitch + dragY * 0.01f, -kOrbitMaxPitch, kOrbitMaxPitch);
	if (wheel != 0.0f) view.distance = std::clamp(view.distance * std::pow(0.85f, wheel), kOrbitMinDistance, kOrbitMaxDistance);
}
