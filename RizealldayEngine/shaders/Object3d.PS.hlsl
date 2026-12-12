#include "Object3d.hlsli"
#include "SceneGbuffer.hlsli"
#include "Stylized.hlsli"

struct Material
{
    float32_t4 color;
    int32_t enableLighting;
    int32_t lightingType;  // 0=Unlit, 1=Lambert, 2=HalfLambert, 3=Phong, 4=BlinnPhong, 5=Toon, 6=PBR
    float32_t shininess;
    int32_t receiveShadows;
    float32_t3 specularColor;
    float32_t explodeAmount;
    float32_t2 uvOffset;
    float32_t2 uvTiling;
    float32_t uvRotation;
    float32_t outlineWidth;
    float32_t2 pad;
    float32_t4 outlineColor;
    float32_t metallic;
    float32_t roughness;
    float32_t normalStrength;
    float32_t emissiveStrength;
    float32_t3 emissiveColor;
    float32_t pad2;
    // Stylized Material (lightingType 7, Tickets 06-09); keep math/VertexData.h in sync
    float32_t4 stylizedKeyDirAndFlags;
    float32_t4 stylizedKeyColorAndPart;
    float32_t4 stylizedShadowTint;
    float32_t4 stylizedMidTint;
    float32_t4 stylizedLitTint;
    float32_t4 stylizedTerminator;
    float32_t4 stylizedRimColorAndWidth;
    float32_t4 stylizedRimParams;
    float32_t4 stylizedRampFlags;
    float32_t4 stylizedHeadRight;
    float32_t4 stylizedHeadForward;
    float32_t4 stylizedPartColor;
    float32_t4 stylizedPartParamsA;
    float32_t4 stylizedPartParamsB;
    float32_t4 stylizedContactShadow;
};

struct DirectionalLightData
{
    float32_t4 color;
    float32_t3 direction;
    float32_t intensity;
    int32_t active;
    float32_t3 pad;
};

struct LightData
{
    float32_t3 position;
    float32_t radius;
    float32_t3 color;
    float32_t intensity;
    float32_t3 direction;
    float32_t decay;
    float32_t cosAngle;
    float32_t cosFalloffStart;
    int32_t isSpot;
    float32_t pad;
};

ConstantBuffer<Material> gMaterial : register(b3);

cbuffer LightGroup : register(b1)
{
    float32_t3 ambientColor;
    float32_t ambientIntensity;
    DirectionalLightData dirLight;
    float32_t4x4 cascadeMatrix[4];
    float32_t4 cascadeEnd;         // view depth where each cascade ends
    float32_t4 cascadeDepthScale;  // depth range of the first shadow map / of this cascade
    float32_t4 cascadeNormalScale; // texel size of this cascade / of the first shadow map
    int32_t shadowActive;
    float32_t shadowBias;
    float32_t shadowStrength;
    float32_t shadowNormalBias;
    float32_t4 viewDepthRow;       // dot(float4(world, 1), this) = view depth
    float32_t2 screenSize;
    float32_t clusterNear;
    float32_t clusterFar;
    float32_t environmentIntensity;
    float32_t environmentMaxMip;
    float32_t2 pad3;
};

struct CameraForGPU
{
    float32_t3 worldPosition;
    float32_t time; // Mesh-domain Material Graphs: Game time in Play, Wall clock in Edit
    float32_t4x4 view;
    uint debugViewMode; // 0 = Lit, 1 = Albedo, 6 = Unlit (other modes shown in PostProcess)
    float32_t nearClip;
    float32_t farClip;
    float32_t isOrtho;
    float32_t4x4 viewProj;
    uint frameIndex;
    uint3 pad;
};

ConstantBuffer<CameraForGPU> gCamera : register(b2);

Texture2D<float32_t4> gTexture : register(t0);
SamplerState gSampler : register(s0);

Texture2D<float> gShadowMap : register(t1);
SamplerComparisonState gShadowSampler : register(s1);

Texture2D<float32_t4> gNormalMap : register(t2);
Texture2D<float32_t4> gOrmMap : register(t3);      // R occlusion, G roughness, B metallic (glTF layout)
Texture2D<float32_t4> gEmissiveMap : register(t4);
TextureCube<float32_t4> gEnvironment : register(t5); // mip = roughness * environmentMaxMip

StructuredBuffer<LightData> gLights : register(t6);
StructuredBuffer<uint> gClusters : register(t7);       // offset | count << 24, see render/LightClusters.h
StructuredBuffer<uint> gClusterLights : register(t8);

Texture2D<float32_t4> gStylizedRamp : register(t9);
Texture2D<float32_t4> gStylizedPartTex : register(t10);
SamplerState gClampSampler : register(s2);

// Contiguous per-view textures table (root parameter 16, ViewTextures)
Texture2D<float32_t4> gViewNormals : register(t0, space2);
Texture2D<float32_t4> gViewAmbient : register(t1, space2);
Texture2D<float32_t4> gViewOpaqueColor : register(t2, space2);
Texture2D<float>      gViewOpaqueDepth : register(t3, space2);
Texture2D<float>      gViewCharacterDepth : register(t4, space2);
Texture2D<float32_t4> gViewHistoryColor : register(t5, space2);
Texture2D<float32_t2> gViewMotionVectors : register(t6, space2);
Texture2D<float32_t4> gViewSpare : register(t7, space2);
SamplerState gPointClampSampler : register(s3);

static const uint kClusterX = 16;
static const uint kClusterY = 9;
static const uint kClusterZ = 16;
static const float32_t kPi = 3.14159265f;
static const float32_t kShadowTileTexel = 1.0f / 2048.0f; // the atlas is 2 x 2 tiles of 2048

struct PixelShaderOutput
{
    float32_t4 color : SV_TARGET0;
#ifdef RIZE_SCENE_MRT
    float32_t4 normal : SV_TARGET1;
    float32_t4 ambient : SV_TARGET2;
#endif
};

float32_t4 PackSceneNormal(float32_t3 worldN, float32_t roughness, uint flags)
{
    float32_t3 vn = mul(worldN, (float32_t3x3)gCamera.view);
    vn.z = -vn.z; // +Z points toward the camera (-viewForward), matching octahedral centre (0.5, 0.5)
    const float32_t len = length(vn);
    vn = len > 1e-6f ? vn / len : float32_t3(0.0f, 0.0f, 1.0f);
    const float32_t2 oct = EncodeOctahedral(vn);
    return float32_t4(oct.x, oct.y, saturate(roughness), float(flags | kMaterialFlagSurfaceValid) / 255.0f);
}

// Converts raw NDC depth [0, 1] into linear view-space distance (world units from the camera).
float32_t MeshLinearizeDepth(float32_t rawDepth)
{
    const float32_t nearZ = max(gCamera.nearClip, 1e-4f);
    const float32_t farZ = max(gCamera.farClip, nearZ + 1e-4f);
    if (gCamera.isOrtho > 0.5f)
    {
        return lerp(nearZ, farZ, rawDepth);
    }
    return nearZ * farZ / max(farZ - rawDepth * (farZ - nearZ), 1e-6f);
}

float32_t CalculateShadow(float32_t3 worldPos, float32_t3 normal, float32_t3 lightDir, float32_t viewDepth)
{
    if (shadowActive == 0)
    {
        return 1.0f;
    }

    int cascade = 0;
    while (cascade < 4 && viewDepth >= cascadeEnd[cascade])
    {
        ++cascade;
    }
    if (cascade == 4)
    {
        return 1.0f; // beyond the shadow distance
    }

    // Normal offset bias to prevent shadow acne on curved/sloped surfaces
    float32_t NdotL = dot(normal, -lightDir);
    float32_t normalBias = shadowNormalBias * cascadeNormalScale[cascade] * saturate(1.0f - saturate(NdotL));
    float32_t3 biasedWorldPos = worldPos + normal * normalBias;

    float32_t4 lightSpacePos = mul(float32_t4(biasedWorldPos, 1.0f), cascadeMatrix[cascade]);
    if (lightSpacePos.w <= 0.0001f)
    {
        return 1.0f;
    }

    float32_t3 projCoords = lightSpacePos.xyz / lightSpacePos.w;

    // Convert NDC [-1, 1] to UV [0, 1] (invert Y for texture coords)
    float32_t2 shadowUV;
    shadowUV.x = projCoords.x * 0.5f + 0.5f;
    shadowUV.y = -projCoords.y * 0.5f + 0.5f;

    // Outside the light frustum: not in shadow. The margin keeps the filter inside this tile of the atlas.
    const float32_t margin = kShadowTileTexel * 1.5f;
    if (shadowUV.x < margin || shadowUV.x > 1.0f - margin ||
        shadowUV.y < margin || shadowUV.y > 1.0f - margin ||
        projCoords.z < 0.0f || projCoords.z > 1.0f)
    {
        return 1.0f;
    }

    // Slope-scaled depth bias
    float32_t cosTheta = saturate(NdotL);
    float32_t slope = sqrt(saturate(1.0f - cosTheta * cosTheta)) / max(0.001f, cosTheta);
    float32_t slopeBias = shadowBias * min(slope, 3.0f);
    float32_t compareDepth = projCoords.z - (shadowBias + slopeBias) * cascadeDepthScale[cascade];

    const float32_t2 tile = float32_t2(cascade % 2, cascade / 2) * 0.5f;
    const float32_t2 atlasUV = shadowUV * 0.5f + tile;

    // 3x3 PCF (Percentage Closer Filtering)
    float32_t shadow = 0.0f;
    const float32_t texelSize = kShadowTileTexel * 0.5f;
    [unroll]
    for (int x = -1; x <= 1; ++x)
    {
        [unroll]
        for (int y = -1; y <= 1; ++y)
        {
            float32_t2 offset = float32_t2(x, y) * texelSize;
            shadow += gShadowMap.SampleCmpLevelZero(gShadowSampler, atlasUV + offset, compareDepth);
        }
    }
    return shadow / 9.0f;
}

// Diffuse term of the material's reflection model (lightingType 1-5)
float32_t DiffuseTerm(float32_t NdotL)
{
    if (gMaterial.lightingType == 2) {
        return pow(NdotL * 0.5f + 0.5f, 2.0f); // Half-Lambert
    }
    if (gMaterial.lightingType == 5) {
        // Toon: hard bands 0 / 0.6 / 1 (narrow smoothstep keeps the edges from aliasing)
        float32_t d = saturate(NdotL);
        return 0.6f * smoothstep(0.0f, 0.04f, d) + 0.4f * smoothstep(0.5f, 0.54f, d);
    }
    return saturate(NdotL); // Lambert / Phong / Blinn-Phong
}

// Specular term (Phong 02_00, Blinn-Phong 02_01, Toon = a hard Blinn-Phong highlight)
float32_t SpecularTerm(float32_t3 lightDir, float32_t3 N, float32_t3 toEye, float shininess)
{
    if (gMaterial.lightingType == 3) {
        float32_t3 reflectLight = reflect(lightDir, N);
        return pow(saturate(dot(reflectLight, toEye)), shininess);
    }
    if (gMaterial.lightingType == 4 || gMaterial.lightingType == 5) {
        float32_t3 halfVector = normalize(-lightDir + toEye);
        float32_t blinn = pow(saturate(dot(N, halfVector)), shininess);
        return gMaterial.lightingType == 5 ? smoothstep(0.5f, 0.53f, blinn) : blinn;
    }
    return 0.0f;
}

// Tangent frame from screen-space derivatives: works for every mesh, skinned or not, without vertex tangents.
// `tilt` is the tangent-space x/y of the new normal, `z` its tangent-space z.
float32_t3 TiltNormal(float32_t3 N, float32_t3 dp1, float32_t3 dp2, float32_t2 duv1, float32_t2 duv2, float32_t2 tilt, float32_t z)
{
    if (tilt.x == 0.0f && tilt.y == 0.0f)
    {
        return N;
    }
    const float32_t3 perp2 = cross(dp2, N);
    const float32_t3 perp1 = cross(N, dp1);
    const float32_t det = dot(dp1, perp2);
    if (det == 0.0f)
    {
        return N;
    }
    const float32_t3 T = (perp2 * duv1.x + perp1 * duv2.x) / det;
    const float32_t3 B = (perp2 * duv1.y + perp1 * duv2.y) / det;
    const float32_t lenT = length(T);
    const float32_t lenB = length(B);
    if (lenT == 0.0f || lenB == 0.0f)
    {
        return N;
    }
    // Green points up in the image, and image up is -v
    return normalize(T / lenT * tilt.x - B / lenB * tilt.y + N * max(z, 0.001f));
}

// Builds TBN from the vertex tangent when available (Gram-Schmidt against N; bitangent = cross(N, T) * w),
// falling back to the screen-derivative frame when the mesh has no tangents (tangent = 0).
float32_t3 TiltNormalWithTangent(
    float32_t3 N, float32_t4 tangent,
    float32_t3 dp1, float32_t3 dp2, float32_t2 duv1, float32_t2 duv2,
    float32_t2 tilt, float32_t z, float32_t cosRot, float32_t sinRot)
{
    if (tilt.x == 0.0f && tilt.y == 0.0f)
    {
        return N;
    }
    if (length(tangent.xyz) > 0.001f)
    {
        float32_t3 T = tangent.xyz - N * dot(tangent.xyz, N);
        const float32_t lenT = length(T);
        if (lenT > 0.001f)
        {
            T /= lenT;
            const float32_t3 B = cross(N, T) * tangent.w;
            // Account for material UV rotation around the tangent frame
            const float32_t3 rotT = T * cosRot - B * sinRot;
            const float32_t3 rotB = T * sinRot + B * cosRot;
            // Green points up in the image, and image up is -v (-B)
            return normalize(rotT * tilt.x - rotB * tilt.y + N * max(z, 0.001f));
        }
    }
    return TiltNormal(N, dp1, dp2, duv1, duv2, tilt, z);
}

// World-space orthonormal tangent and bitangent for Mesh-domain graph nodes:
// prefers vertex tangent (Gram-Schmidt against N), falls back to UV screen-space derivatives,
// and finally to an arbitrary basis perpendicular to N if UVs are degenerate.
void MeshWorldTangentFrame(
    float32_t3 N, float32_t4 tangent, float32_t3 worldPos, float32_t2 uv,
    out float32_t3 outT, out float32_t3 outB)
{
    if (dot(tangent.xyz, tangent.xyz) > 1e-6f)
    {
        float32_t3 T = tangent.xyz - N * dot(tangent.xyz, N);
        const float32_t lenT = length(T);
        if (lenT > 1e-4f)
        {
            outT = T / lenT;
            outB = cross(N, outT) * (tangent.w < 0.0f ? -1.0f : 1.0f);
            return;
        }
    }
    const float32_t3 dp1 = ddx(worldPos);
    const float32_t3 dp2 = ddy(worldPos);
    const float32_t2 duv1 = ddx(uv);
    const float32_t2 duv2 = ddy(uv);
    const float32_t3 perp2 = cross(dp2, N);
    const float32_t3 perp1 = cross(N, dp1);
    const float32_t det = dot(dp1, perp2);
    if (abs(det) > 1e-8f)
    {
        const float32_t3 T = (perp2 * duv1.x + perp1 * duv2.x) / det;
        const float32_t3 B = (perp2 * duv1.y + perp1 * duv2.y) / det;
        const float32_t lenT = length(T);
        const float32_t lenB = length(B);
        if (lenT > 1e-5f && lenB > 1e-5f)
        {
            outT = T / lenT;
            outB = B / lenB;
            return;
        }
    }
    const float32_t3 helper = abs(N.y) < 0.99f ? float32_t3(0.0f, 1.0f, 0.0f) : float32_t3(1.0f, 0.0f, 0.0f);
    outT = normalize(cross(helper, N));
    outB = cross(N, outT);
}

float32_t3 ApplyNormalMap(float32_t3 N, float32_t4 tangent, float32_t3 worldPos, float32_t2 uv, float32_t cosRot, float32_t sinRot)
{
    const float32_t3 dp1 = ddx(worldPos);
    const float32_t3 dp2 = ddy(worldPos);
    const float32_t2 duv1 = ddx(uv);
    const float32_t2 duv2 = ddy(uv);
    const float32_t2 sampled = gNormalMap.Sample(gSampler, uv).xy;
    // 8-bit 128 is exactly flat, so meshes without a normal map are not bent at all
    const float32_t2 tilt = (sampled * 255.0f - 128.0f) / 127.0f * gMaterial.normalStrength;
    return TiltNormalWithTangent(N, tangent, dp1, dp2, duv1, duv2, tilt, sqrt(saturate(1.0f - dot(tilt, tilt))), cosRot, sinRot);
}

// A tangent-space normal from a Mesh-domain Material Graph ((0, 0, 1) = unchanged)
float32_t3 ApplyTangentNormal(float32_t3 N, float32_t4 tangent, float32_t3 worldPos, float32_t2 uv, float32_t3 tangentNormal)
{
    const float32_t3 dp1 = ddx(worldPos);
    const float32_t3 dp2 = ddy(worldPos);
    const float32_t2 duv1 = ddx(uv);
    const float32_t2 duv2 = ddy(uv);
    const float32_t3 n = normalize(tangentNormal + float32_t3(0.0f, 0.0f, 1e-6f));
    return TiltNormalWithTangent(N, tangent, dp1, dp2, duv1, duv2, n.xy, n.z, 1.0f, 0.0f);
}

// Cook-Torrance GGX for one light. Lights are in the same units as the older models: a white Lambert surface
// facing a light of intensity 1 shows albedo, so the BRDF is multiplied by pi.
float32_t3 PbrLight(float32_t3 N, float32_t3 V, float32_t3 L, float32_t3 radiance, float32_t3 diffuseColor, float32_t3 F0, float32_t roughness)
{
    const float32_t NdotL = saturate(dot(N, L));
    if (NdotL <= 0.0f)
    {
        return float32_t3(0.0f, 0.0f, 0.0f);
    }
    const float32_t3 H = normalize(L + V);
    const float32_t NdotV = max(dot(N, V), 0.0001f);
    const float32_t NdotH = saturate(dot(N, H));
    const float32_t VdotH = saturate(dot(V, H));
    const float32_t a = max(roughness * roughness, 0.002f);
    const float32_t a2 = a * a;
    const float32_t denom = NdotH * NdotH * (a2 - 1.0f) + 1.0f;
    const float32_t D = a2 / (kPi * denom * denom);
    const float32_t visibility = 0.5f / (NdotL * sqrt(NdotV * NdotV * (1.0f - a2) + a2) + NdotV * sqrt(NdotL * NdotL * (1.0f - a2) + a2) + 0.0001f);
    const float32_t3 F = F0 + (1.0f - F0) * pow(1.0f - VdotH, 5.0f);
    return (diffuseColor * (1.0f - F) + D * visibility * F * kPi) * NdotL * radiance;
}

// Key light query shared by Stylized Material and Mesh Material Graph's Key Light / Face SDF / Kajiya-Kay nodes.
// Uses the object's Stylized Material key light when lightingType == 7, otherwise the scene's directional sun.
void MeshKeyLight(float32_t3 worldPos, float32_t3 worldNormal, out float32_t3 outDir, out float32_t3 outColor, out float32_t outShadow)
{
    if (gMaterial.lightingType == 7)
    {
        outDir = normalize(gMaterial.stylizedKeyDirAndFlags.xyz + float32_t3(0.0f, 1e-6f, 0.0f));
        outColor = gMaterial.stylizedKeyColorAndPart.xyz;
    }
    else if (dirLight.active != 0)
    {
        outDir = normalize(-dirLight.direction + float32_t3(0.0f, 1e-6f, 0.0f));
        outColor = dirLight.color.rgb * dirLight.intensity;
    }
    else
    {
        outDir = normalize(float32_t3(0.5f, 1.0f, 0.5f));
        outColor = float32_t3(1.0f, 1.0f, 1.0f);
    }

    outShadow = 1.0f;
#ifndef RIZE_MESH_GRAPH_SHADOW
    if (dirLight.active != 0 && gMaterial.receiveShadows != 0)
    {
        const float32_t viewDepth = dot(float32_t4(worldPos, 1.0f), viewDepthRow);
        const float32_t shadow = CalculateShadow(worldPos, worldNormal, normalize(dirLight.direction), viewDepth);
        outShadow = 1.0f - (1.0f - shadow) * shadowStrength;
    }
#endif
}

// Per-draw world head basis for Mesh Material Graph's Face SDF node: prefers Stylized Material's basis when present,
// otherwise derives orthonormal right (+X) and forward (+Z) from the object's world matrix.
void MeshFaceHeadBasis(float32_t4x4 objectWorld, out float32_t3 outRight, out float32_t3 outForward)
{
    if (gMaterial.lightingType == 7
        && dot(gMaterial.stylizedHeadRight.xyz, gMaterial.stylizedHeadRight.xyz) > 1e-6f
        && dot(gMaterial.stylizedHeadForward.xyz, gMaterial.stylizedHeadForward.xyz) > 1e-6f)
    {
        outRight = gMaterial.stylizedHeadRight.xyz;
        outForward = gMaterial.stylizedHeadForward.xyz;
        return;
    }
    const float32_t3 wf = objectWorld[2].xyz;
    const float32_t3 wr = objectWorld[0].xyz;
    const float32_t fLenSq = dot(wf, wf);
    if (fLenSq <= 1e-8f)
    {
        outRight = float32_t3(0.0f, 0.0f, 0.0f);
        outForward = float32_t3(0.0f, 0.0f, 0.0f);
        return;
    }
    outForward = wf * rsqrt(fLenSq);
    const float32_t3 rOrtho = wr - outForward * dot(wr, outForward);
    const float32_t rLenSq = dot(rOrtho, rOrtho);
    if (rLenSq <= 1e-8f)
    {
        outRight = float32_t3(0.0f, 0.0f, 0.0f);
        outForward = float32_t3(0.0f, 0.0f, 0.0f);
        return;
    }
    outRight = rOrtho * rsqrt(rLenSq);
}

// Karis' fit of the environment BRDF, so no lookup texture is needed
float32_t3 EnvironmentBrdf(float32_t3 F0, float32_t roughness, float32_t NdotV)
{
    const float32_t4 c0 = float32_t4(-1.0f, -0.0275f, -0.572f, 0.022f);
    const float32_t4 c1 = float32_t4(1.0f, 0.0425f, 1.04f, -0.04f);
    const float32_t4 r = roughness * c0 + c1;
    const float32_t a004 = min(r.x * r.x, exp2(-9.28f * NdotV)) * r.x + r.y;
    const float32_t2 ab = float32_t2(-1.04f, 1.04f) * a004 + r.zw;
    return F0 * ab.x + ab.y;
}

#ifdef RIZE_MESH_GRAPH
// A Mesh-domain Material Graph (Surface graph): the editor puts the generated function after this file
struct MeshSurface
{
    float32_t3 baseColor;
    float32_t alpha;
    float32_t3 normal;    // tangent space, (0, 0, 1) = the mesh's own normal
    float32_t roughness;
    float32_t metallic;
    float32_t occlusion;  // multiplies ambient and environment light
    float32_t3 emissive;
    int32_t unlit;        // 1 = base color + emissive is the final colour
    int32_t receivesSsr;  // 1 = sets kMaterialFlagReceivesSsr (Ticket 18)
};
MeshSurface MeshGraphSurface(VertexShaderOutput input);
#endif

#ifndef RIZE_MESH_GRAPH_NO_MAIN // a mesh graph's shadow / outline shader brings its own main
PixelShaderOutput main(VertexShaderOutput input, bool isFrontFace : SV_IsFrontFace)
{
    // UV transformation: Tiling, Rotation, Offset
    float32_t2 uv = input.texcoord;
    uv = uv * gMaterial.uvTiling;
    float cosRot = cos(gMaterial.uvRotation);
    float sinRot = sin(gMaterial.uvRotation);
    uv = float32_t2(
        uv.x * cosRot - uv.y * sinRot,
        uv.x * sinRot + uv.y * cosRot
    );
    uv = uv + gMaterial.uvOffset;

    float32_t4 texColor = gTexture.Sample(gSampler, uv);
    PixelShaderOutput output;

    // The surface: Mesh Renderer colour x texture, or what a Mesh-domain Material Graph says
    float32_t4 surfaceColor = gMaterial.color * texColor;
    // The material's own glow, in every lighting mode (B28: only PBR added it, so an unlit PBR object lost it)
    float32_t3 surfaceEmissive = gEmissiveMap.Sample(gSampler, uv).rgb * gMaterial.emissiveColor * gMaterial.emissiveStrength;
    bool surfaceIsUnlit = (gMaterial.enableLighting == 0 || gMaterial.lightingType == 0);
#ifdef RIZE_MESH_GRAPH
    const MeshSurface surface = MeshGraphSurface(input);
    surfaceColor = float32_t4(surface.baseColor, surface.alpha);
    surfaceEmissive = surface.emissive;
    if (surface.unlit != 0)
    {
        surfaceIsUnlit = true;
    }
#endif

    float32_t3 worldPos = input.worldPosition;
#ifdef RIZE_MESH_GRAPH
    float32_t3 N = ApplyTangentNormal(normalize(input.normal), input.tangent, worldPos, input.texcoord, surface.normal);
#else
    float32_t3 N = ApplyNormalMap(normalize(input.normal), input.tangent, worldPos, uv, cosRot, sinRot);
#endif
    const bool isPbr = gMaterial.lightingType == 6;

    const float32_t3 albedo = surfaceColor.rgb;
#ifdef RIZE_MESH_GRAPH
    // The graph's texture slots use t2..t4: the object's own maps are not read
    const float32_t4 orm = float32_t4(saturate(surface.occlusion), 1.0f, 1.0f, 1.0f);
    const float32_t roughness = saturate(surface.roughness);
    const float32_t metallic = saturate(surface.metallic);
#else
    const float32_t4 orm = isPbr ? gOrmMap.Sample(gSampler, uv) : float32_t4(1.0f, 1.0f, 1.0f, 1.0f);
    const float32_t roughness = saturate(gMaterial.roughness * orm.g);
    const float32_t metallic = saturate(gMaterial.metallic * orm.b);
#endif
#ifdef RIZE_SCENE_MRT
    uint materialFlags = 0u;
    if (gMaterial.lightingType == 5 || gMaterial.lightingType == 7)
    {
        materialFlags |= kMaterialFlagStylized;
    }
#ifdef RIZE_MESH_GRAPH
    if (surface.receivesSsr != 0)
    {
        materialFlags |= kMaterialFlagReceivesSsr;
    }
#else
    if (isPbr && roughness < 0.85f)
    {
        materialFlags |= kMaterialFlagReceivesSsr;
    }
#endif
    output.normal = PackSceneNormal(N, roughness, materialFlags);
    output.ambient = float32_t4(0.0f, 0.0f, 0.0f, 1.0f);
#endif

    // Scene view debug modes that bypass lighting (Edit only)
    if (gCamera.debugViewMode == 1u)
    {
        output.color = float32_t4(albedo, surfaceColor.a);
        return output;
    }
    if (gCamera.debugViewMode == 6u || surfaceIsUnlit)
    {
        output.color = surfaceColor + float32_t4(surfaceEmissive, 0.0f);
        return output;
    }

    float32_t3 toEye = normalize(gCamera.worldPosition - worldPos);
    const float32_t viewDepth = dot(float32_t4(worldPos, 1.0f), viewDepthRow);

    // Stylized Material (lightingType 7): anime cel Body (06), Face SDF (07), Hair Kajiya-Kay (08), Eye MatCap+Parallax (09)
    if (gMaterial.lightingType == 7)
    {
        const int32_t stylizedPart = (int32_t)round(gMaterial.stylizedKeyColorAndPart.w);
        float32_t2 sampleUv = uv;
        float32_t3 stylizedAlbedo = albedo;

        // Ticket 09: Eye parallax iris UV offset (skipped cleanly when mesh has no vertex tangents)
        if (stylizedPart == 3 && gMaterial.stylizedPartParamsA.y > 1e-5f && gMaterial.stylizedPartParamsB.x > 1e-5f
            && dot(input.tangent.xyz, input.tangent.xyz) > 1e-6f)
        {
            const float32_t2 dIris = uv - gMaterial.stylizedPartParamsA.zw;
            const float32_t r = gMaterial.stylizedPartParamsB.x;
            const float32_t distSq = dot(dIris, dIris);
            if (distSq < r * r)
            {
                float32_t3 eyeT = input.tangent.xyz - N * dot(input.tangent.xyz, N);
                const float32_t eyeTLenSq = dot(eyeT, eyeT);
                if (eyeTLenSq > 1e-6f)
                {
                    eyeT *= rsqrt(eyeTLenSq);
                    const float32_t3 eyeB = cross(N, eyeT) * (input.tangent.w < 0.0f ? -1.0f : 1.0f);
                    const float32_t3 viewTan = float32_t3(dot(toEye, eyeT), dot(toEye, eyeB), dot(toEye, N));
                    const float32_t mask = sqrt(saturate(1.0f - distSq / (r * r)));
                    const float32_t scale = (gMaterial.stylizedPartParamsA.y * mask) / max(abs(viewTan.z), 0.25f);
                    sampleUv = uv - viewTan.xy * scale;
                    stylizedAlbedo = (gMaterial.color * gTexture.Sample(gSampler, sampleUv)).rgb;
                }
            }
        }

        const float32_t flatten = saturate(gMaterial.stylizedRimParams.w);
        if (flatten > 0.001f)
        {
            uint texW = 0u, texH = 0u, mipCount = 0u;
            gTexture.GetDimensions(0u, texW, texH, mipCount);
            if (mipCount > 1u)
            {
                const float32_t maxDim = float32_t(max(texW, texH));
                const float32_t lowMip = clamp(log2(max(maxDim / 64.0f, 1.0f)), 0.0f, float32_t(mipCount - 1u));
                const float32_t3 lowRgb = (gMaterial.color * gTexture.SampleLevel(gSampler, sampleUv, lowMip)).rgb;
                const float32_t luma = dot(stylizedAlbedo, float32_t3(0.2126f, 0.7152f, 0.0722f));
                const float32_t lowLuma = dot(lowRgb, float32_t3(0.2126f, 0.7152f, 0.0722f));
                if (luma > lowLuma && luma > 1e-4f)
                {
                    const float32_t targetLuma = lerp(luma, lowLuma, flatten);
                    stylizedAlbedo *= (targetLuma / luma);
                }
            }
        }

        const float32_t3 keyL = normalize(gMaterial.stylizedKeyDirAndFlags.xyz + float32_t3(0.0f, 1e-6f, 0.0f));
        const float32_t3 keyColor = gMaterial.stylizedKeyColorAndPart.xyz;
        const float32_t geomNdotL = dot(N, keyL);
        float32_t ndotl = geomNdotL;

        // Ticket 07: Face SDF shadow (replaces N.L with art-directed SDF threshold when part == Face and SDF texture is set)
        if (stylizedPart == 1 && gMaterial.stylizedRampFlags.z > 0.5f)
        {
            bool mirrorU = false;
            float32_t threshold = 0.5f;
            if (StylizedFaceSdfEvaluate(keyL, gMaterial.stylizedHeadRight.xyz, gMaterial.stylizedHeadForward.xyz, isFrontFace, gMaterial.stylizedHeadRight.w, mirrorU, threshold))
            {
                const float32_t2 sdfUv = float32_t2(mirrorU ? (1.0f - uv.x) : uv.x, uv.y);
                const float32_t sdfSample = gStylizedPartTex.SampleLevel(gClampSampler, sdfUv, 0.0f).r;
                const float32_t lit = StylizedFaceSdfLit(sdfSample, threshold, gMaterial.stylizedHeadForward.w);
                ndotl = lit * 2.0f - 1.0f;
            }
        }

        // Shadow pushes N.L toward the shadow side before the ramp (never multiplies the colour to black)
        float32_t castShadowFactor = 1.0f;
        if (gMaterial.stylizedKeyDirAndFlags.w > 0.5f && gMaterial.receiveShadows != 0 && dirLight.active != 0)
        {
            const float32_t shadow = CalculateShadow(worldPos, N, normalize(dirLight.direction), viewDepth);
            castShadowFactor = 1.0f - (1.0f - shadow) * shadowStrength;
            if (stylizedPart != 3)
            {
                ndotl = lerp(-1.0f, ndotl, castShadowFactor);
            }
        }

        // Ticket 11: Screen-space contact shadow raymarch against the per-view character depth prepass (8 steps)
        if (stylizedPart != 3 && gMaterial.stylizedContactShadow.x > 0.5f && geomNdotL > 0.05f && gMaterial.stylizedContactShadow.y > 1e-4f)
        {
            const float32_t contactLength = gMaterial.stylizedContactShadow.y;
            const float32_t contactThickness = max(gMaterial.stylizedContactShadow.z, 1e-3f);
            const float32_t3 rayStart = worldPos + N * 0.002f;
            const float32_t3 rayEnd = rayStart + keyL * contactLength;
            const float32_t4 startClip = mul(float32_t4(rayStart, 1.0f), gCamera.viewProj);
            const float32_t4 endClip = mul(float32_t4(rayEnd, 1.0f), gCamera.viewProj);
            if (startClip.w > 1e-4f)
            {
                const float32_t2 startUv = float32_t2((startClip.x / startClip.w) * 0.5f + 0.5f, 0.5f - (startClip.y / startClip.w) * 0.5f);
                float32_t rayPxFade = 1.0f;
                if (endClip.w > 1e-4f)
                {
                    const float32_t2 endUv = float32_t2((endClip.x / endClip.w) * 0.5f + 0.5f, 0.5f - (endClip.y / endClip.w) * 0.5f);
                    const float32_t rayPxLen = length((endUv - startUv) * screenSize);
                    rayPxFade = smoothstep(1.0f, 2.5f, rayPxLen);
                }
                if (rayPxFade > 1e-4f)
                {
                    const uint frameMod = gCamera.frameIndex & 63u;
                    const float32_t2 jitterCoord = input.position.xy + float32_t2(float32_t(frameMod) * 5.588238f, float32_t(frameMod) * 7.131917f);
                    const float32_t jitter = frac(52.9829189f * frac(dot(jitterCoord, float32_t2(0.06711056f, 0.00583715f))));
                    const float32_t selfBias = max(0.002f, abs(viewDepth) * 0.001f);
                    float32_t occluded = 0.0f;
                    [unroll]
                    for (int stepIdx = 0; stepIdx < 8; ++stepIdx)
                    {
                        const float32_t t = (float32_t(stepIdx) + 0.25f + 0.75f * jitter) * 0.125f;
                        const float32_t3 stepPos = rayStart + keyL * (t * contactLength);
                        const float32_t4 stepClip = mul(float32_t4(stepPos, 1.0f), gCamera.viewProj);
                        if (stepClip.w > 1e-4f)
                        {
                            const float32_t3 stepNdc = stepClip.xyz / stepClip.w;
                            const float32_t2 stepUv = float32_t2(stepNdc.x * 0.5f + 0.5f, 0.5f - stepNdc.y * 0.5f);
                            if (stepUv.x >= 0.0f && stepUv.x <= 1.0f && stepUv.y >= 0.0f && stepUv.y <= 1.0f
                                && stepNdc.z >= 0.0f && stepNdc.z <= 1.0f)
                            {
                                const float32_t2 safeUv = clamp(stepUv, float32_t2(0.0f, 0.0f), float32_t2(1.0f, 1.0f));
                                const float32_t rawCharDepth = gViewCharacterDepth.SampleLevel(gPointClampSampler, safeUv, 0.0f);
                                if (rawCharDepth < 0.99999f)
                                {
                                    const float32_t stepLinearZ = MeshLinearizeDepth(stepNdc.z);
                                    const float32_t charLinearZ = MeshLinearizeDepth(rawCharDepth);
                                    const float32_t depthDiff = stepLinearZ - charLinearZ;
                                    if (depthDiff > selfBias && depthDiff < contactThickness)
                                    {
                                        const float32_t distFade = 1.0f - smoothstep(0.75f, 1.0f, t);
                                        occluded = max(occluded, distFade);
                                    }
                                }
                            }
                        }
                    }
                    const float32_t ndotlFade = smoothstep(0.05f, 0.15f, geomNdotL);
                    const float32_t contactVisibility = 1.0f - occluded * ndotlFade * rayPxFade;
                    ndotl = lerp(-1.0f, ndotl, contactVisibility);
                }
            }
        }

        const float32_t shadowToMid = gMaterial.stylizedShadowTint.w;
        const float32_t midToLit = gMaterial.stylizedMidTint.w;
        const float32_t soft = max(gMaterial.stylizedLitTint.w, 1e-4f);
        float32_t3 rampColor;
        if (stylizedPart == 3)
        {
            // Eyes ignore the ramp's shadow side and use litTint, gently dimmed in cast shadows by eyeShadowDim
            const float32_t eyeDim = lerp(1.0f, castShadowFactor, saturate(gMaterial.stylizedPartParamsB.y));
            rampColor = gMaterial.stylizedLitTint.rgb * eyeDim;
        }
        else if (gMaterial.stylizedRampFlags.x > 0.5f)
        {
            const float32_t rampU = saturate(ndotl * 0.5f + 0.5f);
            rampColor = gStylizedRamp.SampleLevel(gClampSampler, float32_t2(rampU, saturate(gMaterial.stylizedRampFlags.y)), 0.0f).rgb;
        }
        else
        {
            rampColor = StylizedRamp3Tone(ndotl, gMaterial.stylizedShadowTint.rgb, gMaterial.stylizedMidTint.rgb, gMaterial.stylizedLitTint.rgb, shadowToMid, midToLit, soft);
        }

        // Warm terminator band around shadowToMid (added, never multiplied; omitted on Eyes)
        float32_t3 terminatorAdd = float32_t3(0.0f, 0.0f, 0.0f);
        if (stylizedPart != 3 && gMaterial.stylizedTerminator.w > 1e-5f)
        {
            const float32_t halfW = max(gMaterial.stylizedTerminator.w * 0.5f, 1e-4f);
            const float32_t termBand = 1.0f - smoothstep(0.0f, halfW, abs(ndotl - shadowToMid));
            terminatorAdd = gMaterial.stylizedTerminator.rgb * termBand;
        }

        // Rim band: smoothstep(1 - width, 1, 1 - N.V) ^ power * lerp(1, saturate(N.L), align)
        float32_t3 rimAdd = float32_t3(0.0f, 0.0f, 0.0f);
        const float32_t rimWidth = saturate(gMaterial.stylizedRimColorAndWidth.w);
        if (rimWidth > 1e-4f)
        {
            const float32_t NdotV = saturate(dot(N, toEye));
            const float32_t rimBand = smoothstep(1.0f - rimWidth, 1.0f, 1.0f - NdotV);
            const float32_t rimPower = max(gMaterial.stylizedRimParams.x, 0.01f);
            const float32_t rimAlign = saturate(gMaterial.stylizedRimParams.y);
            const float32_t rimFactor = pow(saturate(rimBand), rimPower) * lerp(1.0f, saturate(ndotl), rimAlign);
            rimAdd = gMaterial.stylizedRimColorAndWidth.rgb * rimFactor;
        }

        // Ticket 08: Hair Kajiya-Kay dual-lobe angel ring highlight (added on top of ramp colour)
        float32_t3 hairAdd = float32_t3(0.0f, 0.0f, 0.0f);
        if (stylizedPart == 2 && dot(input.tangent.xyz, input.tangent.xyz) > 1e-6f)
        {
            float32_t3 hairT = input.tangent.xyz - N * dot(input.tangent.xyz, N);
            const float32_t hairTLenSq = dot(hairT, hairT);
            if (hairTLenSq > 1e-6f)
            {
                hairT *= rsqrt(hairTLenSq);
                const float32_t3 hairB = cross(N, hairT) * (input.tangent.w < 0.0f ? -1.0f : 1.0f);
                const float32_t3 strandDir = (gMaterial.stylizedPartColor.w >= 0.5f) ? hairB : hairT;
                const float32_t texShift = (gMaterial.stylizedRampFlags.z > 0.5f)
                    ? (gStylizedPartTex.Sample(gSampler, uv).r - 0.5f) : 0.0f;
                const float32_t shift1 = gMaterial.stylizedPartParamsB.x + texShift;
                const float32_t shift2 = shift1 + gMaterial.stylizedPartParamsB.y;
                const float32_t lobe1 = StylizedKajiyaKayLobe(strandDir, N, keyL, toEye, shift1, gMaterial.stylizedPartParamsA.x)
                    * max(gMaterial.stylizedPartParamsA.y, 0.0f);
                const float32_t lobe2 = StylizedKajiyaKayLobe(strandDir, N, keyL, toEye, shift2, gMaterial.stylizedPartParamsA.z)
                    * max(gMaterial.stylizedPartParamsA.w, 0.0f);
                const float32_t lightMask = lerp(1.0f, saturate(ndotl), saturate(gMaterial.stylizedPartParamsB.z));
                hairAdd = gMaterial.stylizedPartColor.rgb * keyColor * (lobe1 + lobe2) * lightMask;
            }
        }

        // Small flat scene ambient / environment term so characters fit the scene
        const float32_t3 envIrradiance = gEnvironment.SampleLevel(gSampler, N, environmentMaxMip).rgb * environmentIntensity;
        const float32_t3 ambientTerm = (ambientColor * ambientIntensity + envIrradiance) * max(gMaterial.stylizedRimParams.z, 0.0f) * stylizedAlbedo;

        float32_t3 stylizedColor = stylizedAlbedo * rampColor * keyColor + hairAdd + terminatorAdd + rimAdd + ambientTerm + surfaceEmissive;

        // Ticket 09: Eye MatCap (sampled from view-space normal; top of image = +viewY)
        if (stylizedPart == 3 && gMaterial.stylizedRampFlags.z > 0.5f)
        {
            const float32_t2 matcapUv = StylizedMatCapUv(N, gCamera.view);
            const float32_t3 matcapRgb = gStylizedPartTex.SampleLevel(gClampSampler, matcapUv, 0.0f).rgb;
            const float32_t matcapStrength = max(gMaterial.stylizedPartParamsA.x, 0.0f);
            if (gMaterial.stylizedPartColor.w >= 0.5f)
            {
                stylizedColor *= lerp(float32_t3(1.0f, 1.0f, 1.0f), matcapRgb, saturate(matcapStrength));
            }
            else
            {
                stylizedColor += matcapRgb * matcapStrength;
            }
        }

        output.color = float32_t4(stylizedColor, surfaceColor.a);
#ifdef RIZE_SCENE_MRT
        output.ambient = float32_t4(max(ambientTerm * saturate(gMaterial.stylizedContactShadow.w), 0.0f), 1.0f);
#endif
        return output;
    }

    const float32_t3 diffuseColor = albedo * (1.0f - metallic);
    const float32_t3 F0 = lerp(float32_t3(0.04f, 0.04f, 0.04f), albedo, metallic);

    float32_t3 totalDiffuse = ambientColor * ambientIntensity * orm.r; // ambient occlusion (1 without PBR or a graph)
    float32_t3 totalSpecular = float32_t3(0.0f, 0.0f, 0.0f);
    float32_t3 pbrColor = float32_t3(0.0f, 0.0f, 0.0f);

    float shininess = max(1.0f, gMaterial.shininess);
    float32_t3 specColor = gMaterial.specularColor;

    // 1. Directional Light
    if (dirLight.active != 0)
    {
        float32_t3 lightDir = normalize(dirLight.direction);

        // Shadow calculation: modulates Directional Light diffuse and specular only
        float32_t shadowFactor = 1.0f;
        if (gMaterial.receiveShadows != 0)
        {
            float32_t shadow = CalculateShadow(worldPos, N, lightDir, viewDepth);
            shadowFactor = 1.0f - (1.0f - shadow) * shadowStrength;
        }

        const float32_t3 radiance = dirLight.color.rgb * dirLight.intensity * shadowFactor;
        if (isPbr)
        {
            pbrColor += PbrLight(N, toEye, -lightDir, radiance, diffuseColor, F0, roughness);
        }
        else
        {
            totalDiffuse += radiance * DiffuseTerm(dot(N, -lightDir));
            totalSpecular += radiance * specColor * SpecularTerm(lightDir, N, toEye, shininess);
        }
    }

    // 2. Point and spot lights of this pixel's cluster
    const uint tileX = min(uint(input.position.x / screenSize.x * kClusterX), kClusterX - 1);
    const uint tileY = min(uint(input.position.y / screenSize.y * kClusterY), kClusterY - 1);
    const float32_t sliceT = log(max(viewDepth, clusterNear) / clusterNear) / log(clusterFar / clusterNear);
    const uint slice = min(uint(sliceT * kClusterZ), kClusterZ - 1);
    const uint cluster = gClusters[(slice * kClusterY + tileY) * kClusterX + tileX];
    const uint firstLight = cluster & 0xFFFFFFu;
    const uint lightCount = cluster >> 24;
    for (uint i = 0; i < lightCount; i++)
    {
        const LightData light = gLights[gClusterLights[firstLight + i]];
        float32_t3 lightVec = worldPos - light.position;
        float32_t dist = length(lightVec);
        float32_t3 lightDir = lightVec / max(dist, 0.0001f);

        // Attenuation: pow(saturate(-distance / radius + 1.0f), decay)
        float32_t attenuation = pow(saturate(-dist / max(0.001f, light.radius) + 1.0f), max(0.001f, light.decay));
        if (light.isSpot != 0)
        {
            float32_t cosTheta = dot(lightDir, light.direction);
            float32_t denom = max(0.001f, light.cosFalloffStart - light.cosAngle);
            attenuation *= saturate((cosTheta - light.cosAngle) / denom);
        }

        const float32_t3 radiance = light.color * light.intensity * attenuation;
        if (isPbr)
        {
            pbrColor += PbrLight(N, toEye, -lightDir, radiance, diffuseColor, F0, roughness);
        }
        else
        {
            totalDiffuse += radiance * DiffuseTerm(dot(N, -lightDir));
            totalSpecular += radiance * specColor * SpecularTerm(lightDir, N, toEye, shininess);
        }
    }

    if (isPbr)
    {
        // Image-based light from the sky: the blurriest mip stands in for irradiance
        const float32_t NdotV = max(dot(N, toEye), 0.0001f);
        const float32_t3 reflected = reflect(-toEye, N);
        const float32_t3 irradiance = gEnvironment.SampleLevel(gSampler, N, environmentMaxMip).rgb;
        const float32_t3 prefiltered = gEnvironment.SampleLevel(gSampler, reflected, roughness * environmentMaxMip).rgb;
        const float32_t3 ambient = (irradiance + ambientColor * ambientIntensity) * diffuseColor
            + prefiltered * EnvironmentBrdf(F0, roughness, NdotV);
        const float32_t3 ambientContrib = ambient * environmentIntensity * orm.r;
        pbrColor += ambientContrib;
        pbrColor += surfaceEmissive;
        output.color = float32_t4(pbrColor, surfaceColor.a);
#ifdef RIZE_SCENE_MRT
        output.ambient = float32_t4(max(ambientContrib, 0.0f), 1.0f);
#endif
        return output;
    }

    float32_t3 finalColor = albedo * totalDiffuse + totalSpecular + surfaceEmissive;
    output.color = float32_t4(finalColor, surfaceColor.a);
#ifdef RIZE_SCENE_MRT
    const float32_t3 ambientContrib = albedo * (ambientColor * ambientIntensity * orm.r);
    output.ambient = float32_t4(max(ambientContrib, 0.0f), 1.0f);
#endif
    return output;
}
#endif
