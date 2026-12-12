#include "Decal.hlsli"
#include "SceneGbuffer.hlsli"
#include "LightingCommon.hlsli"

// Paints whatever the depth buffer shows inside the box, projected along the box's Y axis.
// Uses Scene G-buffer normals to fade steep surfaces without stretching and lights with shared LightingCommon.hlsli.
Texture2D<float4> gTexture : register(t0);
Texture2D<float> gDepth : register(t2);
Texture2D<float4> gSceneNormals : register(t3);
Texture2D<float4> gDecalNormalMap : register(t4);
SamplerState gSampler : register(s0);

float4 main(DecalVSOutput input) : SV_TARGET0
{
    const int2 pixel = int2(input.position.xy);
    const float depth = gDepth.Load(int3(pixel, 0));
    if (depth >= 1.0f)
    {
        discard; // sky
    }
    const float2 uv = input.position.xy / gTargetSize;
    float4 world = mul(float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, depth, 1.0f), gInverseViewProjection);
    world /= world.w;
    const float3 local = mul(world, gInverseWorld).xyz;
    if (any(abs(local) > 0.5f))
    {
        discard;
    }

    // Reconstruct world-space receiving surface normal from Scene G-buffer (depth-derivative fallback when G-buffer is absent)
    const float3 toEye = normalize(gCameraPosAndRoughness.xyz - world.xyz);
    const float4 nTex = gSceneNormals.Load(int3(pixel, 0));
    float3 surfaceNormal;
    if (SceneNormalHasSurface(nTex))
    {
        float3 vn = DecodeOctahedral(nTex.rg);
        vn.z = -vn.z; // undo PackSceneNormal's camera-facing +Z sign
        surfaceNormal = normalize(mul(vn, (float3x3)gInverseView));
    }
    else
    {
        float3 dpdx = ddx(world.xyz);
        float3 dpdy = ddy(world.xyz);
        float3 geomN = cross(dpdx, dpdy);
        float lenSq = dot(geomN, geomN);
        surfaceNormal = (lenSq > 1e-10f) ? (geomN * rsqrt(lenSq)) : normalize(gWorld[1].xyz);
        if (dot(surfaceNormal, toEye) < 0.0f)
        {
            surfaceNormal = -surfaceNormal;
        }
    }

    // Angle fade relative to the decal box's Y projection axis to prevent stretching on steep walls
    const float3 projAxis = normalize(gWorld[1].xyz);
    const float cosAngle = abs(dot(surfaceNormal, projAxis));
    float angleFactor = 1.0f;
    if (gAngleFadeCos > 0.01f)
    {
        angleFactor = smoothstep(gAngleFadeCos, max(gAngleStartCos, gAngleFadeCos + 0.01f), cosAngle);
        if (angleFactor <= 0.001f)
        {
            discard;
        }
    }

    const float height = 1.0f - abs(local.y) * 2.0f; // 1 in the middle of the box, 0 at its top and bottom
    const float fade = gEdgeFade > 0.0f ? saturate(height / gEdgeFade) : 1.0f;
    const float2 decalUv = float2(local.x + 0.5f, 0.5f - local.z);
    const float4 baseColor = gTexture.Sample(gSampler, decalUv) * gColor;
    const float outAlpha = baseColor.a * fade * angleFactor;
    if (outAlpha <= 0.001f)
    {
        discard;
    }

    // Unlit / emissive mode (magic circles, legacy scenes)
    if ((gFlags & 1u) == 0u)
    {
        return float4(baseColor.rgb, outAlpha);
    }

    // Optional normal map tilts the receiving surface normal before lighting
    float3 litNormal = surfaceNormal;
    if ((gFlags & 2u) != 0u)
    {
        float3 T = gWorld[0].xyz;
        T = T - surfaceNormal * dot(T, surfaceNormal);
        float tLenSq = dot(T, T);
        if (tLenSq > 1e-6f)
        {
            T *= rsqrt(tLenSq);
            float3 B = normalize(cross(surfaceNormal, T));
            float3 mapN = gDecalNormalMap.Sample(gSampler, decalUv).xyz * 2.0f - 1.0f;
            litNormal = normalize(T * mapN.x - B * mapN.y + surfaceNormal * max(mapN.z, 0.001f));
        }
    }

    float3 directLit = 0.0f;
    float3 ambientLit = 0.0f;
    EvaluatePbrSceneLighting(
        world.xyz,
        litNormal,
        toEye,
        input.position.xy,
        baseColor.rgb,
        saturate(gCameraPosAndRoughness.w),
        0.0f,
        1.0f,
        true,
        gSampler,
        directLit,
        ambientLit);

    return float4(directLit + ambientLit, outAlpha);
}
