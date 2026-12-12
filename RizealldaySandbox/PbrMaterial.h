#pragma once
#include "math/Vector3.h"

/// Data component "Bone Attachment": the object follows a bone of its parent instead of the parent itself
struct BoneAttachmentComponent {
	char bone[64] = "";
};

/// Data component "PBR Material": the object is lit with PBR (lightingType 6). `material` optionally points at a
/// .material.json holding the same values, so several objects can share them.
inline constexpr const char* kPbrMaterialComponent = "PBR Material";

struct PbrMaterialComponent {
	char material[260] = "";
	float metallic = 0.0f;
	float roughness = 0.5f;
	float normalStrength = 1.0f;
	Vector3 emissive = { 1.0f, 1.0f, 1.0f };
	float emissiveStrength = 0.0f;
	float subsurface = 0.0f; // Ticket 22: screen-space subsurface scattering strength (0 = off, 0..1)
	Vector3 subsurfaceColor = { 1.0f, 0.35f, 0.2f }; // per-channel scatter colour (red scatters farthest in skin)
	char albedoMap[260] = "";
	char normalMap[260] = "";
	char ormMap[260] = "";
	char emissiveMap[260] = "";
};

/// Data component "Fog Volume" (Ticket 24): a local box (unit cube [-0.5, 0.5]^3 transformed by the object's
/// world matrix) that injects extra fog density and colour into the Volumetric Fog froxel grid.
inline constexpr const char* kFogVolumeComponent = "Fog Volume";

struct FogVolumeComponent {
	Vector3 color = { 0.85f, 0.88f, 0.92f };
	float density = 0.25f;
	float edgeFade = 0.15f; // soft border fade inside the box (0..0.5)
};
