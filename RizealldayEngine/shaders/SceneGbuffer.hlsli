// Shared scene G-buffer helpers: octahedral view-space normal encoding and material flag bits.
// View-space normal convention: +X right, +Y up, +Z toward the camera (-viewForward),
// so a surface facing the camera has normal (0, 0, +1) and octahedral UV (0.5, 0.5).
#ifndef RIZE_SCENE_GBUFFER_HLSLI
#define RIZE_SCENE_GBUFFER_HLSLI

static const uint kMaterialFlagStylized     = 1u << 0; // bit 0: stylized / toon shading
static const uint kMaterialFlagSkinSss      = 1u << 1; // bit 1: skin subsurface scattering
static const uint kMaterialFlagNoOutline    = 1u << 2; // bit 2: suppress screen-space ink outline
static const uint kMaterialFlagReceivesSsr  = 1u << 3; // bit 3: receives screen-space reflections
static const uint kMaterialFlagSurfaceValid = 1u << 7; // bit 7: 1 on opaque surfaces, 0 on sky

float2 OctSignNotZero(float2 v)
{
    return float2(v.x >= 0.0f ? 1.0f : -1.0f, v.y >= 0.0f ? 1.0f : -1.0f);
}

float2 EncodeOctahedral(float3 n)
{
    float len = abs(n.x) + abs(n.y) + abs(n.z);
    float2 p = len > 1e-6f ? n.xy / len : float2(0.0f, 0.0f);
    if (n.z < 0.0f)
    {
        p = (1.0f - abs(p.yx)) * OctSignNotZero(p);
    }
    return p * 0.5f + 0.5f;
}

float3 DecodeOctahedral(float2 e)
{
    float2 p = e * 2.0f - 1.0f;
    float3 n = float3(p.x, p.y, 1.0f - abs(p.x) - abs(p.y));
    if (n.z < 0.0f)
    {
        float2 folded = (1.0f - abs(n.yx)) * OctSignNotZero(n.xy);
        n.x = folded.x;
        n.y = folded.y;
    }
    float len = length(n);
    return len > 1e-6f ? n / len : float3(0.0f, 0.0f, 1.0f);
}

bool SceneNormalHasSurface(float4 normalTex)
{
    return (uint(round(normalTex.a * 255.0f)) & kMaterialFlagSurfaceValid) != 0u;
}

uint SceneMaterialFlags(float4 normalTex)
{
    return uint(round(normalTex.a * 255.0f)) & 0x7Fu;
}

#endif
