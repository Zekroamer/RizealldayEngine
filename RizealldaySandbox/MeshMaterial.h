#pragma once
#include "VfxComponents.h"

inline constexpr const char* kMeshMaterialComponent = "Mesh Material";

/// Data component "Mesh Material": a Mesh-domain Material Graph (.vfxmesh.json) draws the object instead of the
/// Mesh Renderer / PBR Material look. Their values stay saved, so removing it brings the old look back. A graph
/// that does not compile leaves the old look too.
struct MeshMaterialComponent {
	char graph[260] = "";
	char parameters[512] = {}; // this object's values of the graph's parameters (FormatEffectParameterValues)
	// VAT playback (graphs with a VAT Sample node): Game time in Play, Wall clock in Edit
	float speed = 1.0f;
	bool loop = true;
	bool playOnAwake = true;
	bool randomStartOffset = false; // copies start at different points, so a field of flags does not move in step

	// Runtime (not saved)
	ParsedGraphParameters parsedParameters;
	double vatTime = 0.0;
	bool vatPlaying = false;
	bool vatStarted = false; // the start (playOnAwake, random offset) is applied on the first update of a session
};
