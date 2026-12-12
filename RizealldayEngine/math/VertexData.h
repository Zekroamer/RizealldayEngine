#pragma once
#include "math/Vector2.h"
#include "math/Vector3.h"
#include "math/Vector4.h"
#include <string>
#include <vector>
#include <cstdint>

struct VertexData {
	Vector4 position;
	Vector2 texcoord;
	Vector3 normal;
	uint32_t boneIndices[4] = { 0, 0, 0, 0 };
	float boneWeights[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	Vector2 texcoord2{ 0.0f, 0.0f }; // second UV set (the importer's, else 0): the VAT index of Mesh-domain graphs is x
	Vector4 tangent{ 0.0f, 0.0f, 0.0f, 0.0f }; // xyz = unit tangent (+u), w = handedness (+1/-1 for cross(N, T) vs +v); zero = shader falls back to derivatives
};
static_assert(offsetof(VertexData, tangent) == 76, "Keep VertexData offsets in sync with input layouts");

struct Material {
	Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
	int32_t enableLighting = 1;
	int32_t lightingType = 4; // 0=Unlit, 1=Lambert, 2=HalfLambert, 3=Phong, 4=BlinnPhong, 5=Toon
	float shininess = 32.0f;
	int32_t receiveShadows = 1;
	Vector3 specularColor = { 1.0f, 1.0f, 1.0f };
	float explodeAmount = 0.0f;
	Vector2 uvOffset = { 0.0f, 0.0f };
	Vector2 uvTiling = { 1.0f, 1.0f };
	float uvRotation = 0.0f;
	float outlineWidth = 0.0f; // world units; > 0 draws an inverted-hull outline (Object3d.Outline.*.hlsl)
	float pad[2] = {};
	Vector4 outlineColor = { 0.0f, 0.0f, 0.0f, 1.0f };
	// PBR (lightingType 6); multiplied with the maps (see MaterialMaps)
	float metallic = 0.0f;
	float roughness = 0.5f;
	float normalStrength = 1.0f;
	float emissiveStrength = 0.0f;
	Vector3 emissiveColor = { 1.0f, 1.0f, 1.0f };
	float subsurface = 0.0f; // Ticket 22: screen-space subsurface scattering opt-in (> 0 sets kMaterialFlagSkinSss)
	// Stylized Material (lightingType 7, Tickets 06-09); keep Object3d.PS.hlsl in sync
	Vector4 stylizedKeyDirAndFlags{ 0.0f, 1.0f, 0.0f, 1.0f };           // xyz = unit toward key light, w = receiveShadow (0/1)
	Vector4 stylizedKeyColorAndPart{ 1.0f, 1.0f, 1.0f, 0.0f };          // xyz = key light color * intensity, w = part (0..3)
	Vector4 stylizedShadowTint{ 0.45f, 0.40f, 0.55f, 0.0f };            // xyz = shadowTint, w = shadowToMid
	Vector4 stylizedMidTint{ 0.85f, 0.82f, 0.86f, 0.45f };              // xyz = midTint, w = midToLit
	Vector4 stylizedLitTint{ 1.0f, 1.0f, 1.0f, 0.05f };                 // xyz = litTint, w = rampSoftness
	Vector4 stylizedTerminator{ 0.35f, 0.1575f, 0.07f, 0.15f };         // xyz = terminatorColor * strength, w = terminatorWidth
	Vector4 stylizedRimColorAndWidth{ 0.35f, 0.3325f, 0.2975f, 0.25f }; // xyz = rimColor * strength, w = rimWidth
	Vector4 stylizedRimParams{ 2.0f, 0.5f, 0.3f, 0.0f };                // x = rimPower, y = rimLightAlign, z = ambientStrength, w = flattenHighlights
	Vector4 stylizedRampFlags{ 0.0f, 0.5f, 0.0f, 0.0f };                // x = useRampTexture, y = rampRow, z = usePartTexture, w = pad
	Vector4 stylizedHeadRight{ 1.0f, 0.0f, 0.0f, 0.0f };                // Ticket 07 Face SDF: xyz = head right, w = sdfBias
	Vector4 stylizedHeadForward{ 0.0f, 0.0f, 1.0f, 0.05f };             // Ticket 07 Face SDF: xyz = head forward, w = sdfSoftness
	Vector4 stylizedPartColor{ 1.0f, 0.95f, 0.90f, 1.0f };              // Ticket 08 Hair highlightColor (w = strandAxis) / Ticket 09 Eye (w = matcapBlend)
	Vector4 stylizedPartParamsA{ 64.0f, 0.6f, 24.0f, 0.25f };           // Ticket 08 Hair / Ticket 09 Eye params
	Vector4 stylizedPartParamsB{ 0.0f, 0.15f, 0.7f, 0.0f };             // Ticket 08 Hair / Ticket 09 Eye params
	Vector4 stylizedContactShadow{ 0.0f, 0.25f, 0.05f, 0.0f };          // Ticket 11 Contact shadow: x = enabled, y = length, z = thickness; Ticket 16: w = aoStrength
};
static_assert(sizeof(Material) == 368, "Keep Material size in sync with Object3d.PS.hlsl");

// Texture handles of the PBR maps; 0 = what the mesh brought along, else the neutral default
/// Root parameter 15 (b4) of a Mesh-domain graph draw: Graph parameter values (slot = parameter index) and VAT playback.
/// Keep in sync with the cbuffer in GraphicPipeline::MeshGraphShaderSource.
struct MeshGraphConstants {
	Vector4 params[8]{};
	Vector4 vat{};   // x = playback time (s), y = 1 when it loops, z = 1 when the VAT may move this mesh, w = objectRandom (0..1)
	Vector4 shell{}; // Ticket 23: x = shell instance count (0/1 = off, 2..16 = shells), y = shellLength (world units), z = 0, w = 0
};

struct MaterialMaps {
	uint32_t normal = 0;
	uint32_t orm = 0;
	uint32_t emissive = 0;
	uint32_t stylizedRamp = 0;
	uint32_t stylizedPart = 0;
};

struct MaterialData {
	std::string textureFilePath;
};

struct ModelData {
	std::vector<VertexData> vertices;
	std::vector<uint32_t> indices;
	MaterialData material;
};
