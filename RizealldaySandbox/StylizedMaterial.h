#pragma once
#include "math/Vector3.h"

inline constexpr const char* kStylizedMaterialComponent = "Stylized Material";

enum class StylizedPart : int {
	Body = 0,
	Face = 1,
	Hair = 2,
	Eye = 3
};

enum class StylizedKeyLightMode : int {
	SceneSun = 0,
	FollowCamera = 1
};

/// Data component "Stylized Material": anime cel shading (lightingType 7).
/// Part selects Body (cel ramp, warm terminator, rim), Face (SDF shadow, Ticket 07),
/// Hair (Kajiya-Kay angel ring, Ticket 08), or Eye (MatCap + parallax iris, Ticket 09).
struct StylizedMaterialComponent {
	// Part selection
	int part = 0; // 0 = Body, 1 = Face, 2 = Hair, 3 = Eye

	// Key light
	int keyLightMode = 0; // 0 = Scene Sun, 1 = Follow Camera
	float keyYaw = 25.0f;   // degrees (Follow Camera)
	float keyPitch = 20.0f; // degrees (Follow Camera)
	Vector3 keyColor = { 1.0f, 1.0f, 1.0f };
	float keyIntensity = 1.0f;

	// 3-tone ramp or optional ramp texture
	Vector3 shadowTint = { 0.45f, 0.40f, 0.55f };
	Vector3 midTint = { 0.85f, 0.82f, 0.86f };
	Vector3 litTint = { 1.0f, 1.0f, 1.0f };
	float shadowToMid = 0.0f;
	float midToLit = 0.45f;
	float softness = 0.05f;
	char rampTexture[260] = "";
	float rampRow = 0.5f;

	// Shadow, warm terminator, rim, ambient, highlight flattening
	bool receiveShadow = true;
	Vector3 terminatorColor = { 1.0f, 0.45f, 0.20f };
	float terminatorStrength = 0.35f;
	float terminatorWidth = 0.15f;
	Vector3 rimColor = { 1.0f, 0.95f, 0.85f };
	float rimStrength = 0.35f;
	float rimWidth = 0.25f;
	float rimPower = 2.0f;
	float rimLightAlign = 0.5f;
	float ambientStrength = 0.3f;
	float flattenHighlights = 0.0f;

	// Face SDF shadow (Ticket 07, shown when part == Face)
	char sdfTexture[260] = "";
	Vector3 faceRight = { 1.0f, 0.0f, 0.0f };
	Vector3 faceForward = { 0.0f, 0.0f, 1.0f };
	bool flipForward = false;
	float sdfBias = 0.0f;
	float sdfSoftness = 0.05f;
	char headBone[64] = "";

	// Hair Kajiya-Kay highlight (Ticket 08, shown when part == Hair)
	char shiftTexture[260] = "";
	int strandAxis = 1; // 0 = Tangent, 1 = Bitangent
	Vector3 highlightColor = { 1.0f, 0.95f, 0.90f };
	float primaryExponent = 64.0f;
	float primaryStrength = 0.6f;
	float secondaryExponent = 24.0f;
	float secondaryStrength = 0.25f;
	float strandShift = 0.0f;
	float secondaryShift = 0.15f;
	float highlightMaskByLight = 0.7f;

	// Eye MatCap + parallax iris (Ticket 09, shown when part == Eye)
	char matcapTexture[260] = "";
	int matcapBlend = 0; // 0 = Add, 1 = Multiply
	float matcapStrength = 0.5f;
	float irisDepth = 0.04f;
	Vector3 irisCenter = { 0.5f, 0.5f, 0.0f }; // xy = UV center
	float irisRadius = 0.25f;
	float eyeShadowDim = 0.25f;

	// Screen-space contact shadows against the character depth prepass (Ticket 11)
	bool contactShadow = false;
	bool contactShadowCaster = true;
	float contactLength = 0.25f;
	float contactThickness = 0.05f;

	// Screen-space ambient occlusion strength on stylized surfaces (Ticket 16; 0 = none)
	float aoStrength = 0.0f;

	// Screen-space subsurface scattering (Ticket 22; 0 = off)
	float subsurface = 0.0f;
	Vector3 subsurfaceColor = { 1.0f, 0.35f, 0.2f };
};
