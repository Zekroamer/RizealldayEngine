#include "Post.hlsli"
#include "SceneGbuffer.hlsli"

// Screen-Space Subsurface Scattering (Ticket 22): 11-tap separable depth-aware per-channel Gaussian blur.
// Runs in two passes (horizontal then vertical) over the HDR lit scene; pixels without kMaterialFlagSkinSss
// pass through unchanged and non-SSS / depth-discontinuous neighbors are rejected.
// gParams[0] = tanHalfFovX, tanHalfFovY, nearZ, farZ
// gParams[1] = dirX, dirY, worldRadius, strength
// gParams[2] = scatterColor.r, scatterColor.g, scatterColor.b, pad

static const int kSssRadius = 5; // 11 taps: -5..+5

float SssLinearDepth(float rawDepth)
{
    const float nearZ = max(gParams[0].z, 1e-4f);
    const float farZ = max(gParams[0].w, nearZ + 1e-4f);
    return nearZ * farZ / max(farZ - rawDepth * (farZ - nearZ), 1e-6f);
}

float4 main(PostVSOutput input) : SV_TARGET
{
    const float4 centerColor = gScene.SampleLevel(gPointSampler, input.uv, 0.0f);
    const float rawDepth = gDepth.SampleLevel(gPointSampler, input.uv, 0.0f);
    if (rawDepth >= 0.99999f)
    {
        return centerColor;
    }

    const float4 centerNorm = gViewNormals.SampleLevel(gPointSampler, input.uv, 0.0f);
    if (!SceneNormalHasSurface(centerNorm) || (SceneMaterialFlags(centerNorm) & kMaterialFlagSkinSss) == 0u)
    {
        return centerColor;
    }

    const float worldRadius = gParams[1].z;
    const float strength = saturate(gParams[1].w);
    if (worldRadius <= 1e-5f || strength <= 1e-4f)
    {
        return centerColor;
    }

    const float centerZ = SssLinearDepth(rawDepth);
    const float uvRadiusX = min(worldRadius / max(2.0f * centerZ * max(gParams[0].x, 1e-4f), 1e-4f), 0.06f);
    const float uvRadiusY = min(worldRadius / max(2.0f * centerZ * max(gParams[0].y, 1e-4f), 1e-4f), 0.06f);
    const float2 dir = gParams[1].xy;
    const float2 stepUv = dir * float2(uvRadiusX, uvRadiusY) / float(kSssRadius);
    if (dot(stepUv, stepUv) <= 1e-12f)
    {
        return centerColor;
    }

    const float3 scatter = clamp(gParams[2].rgb, float3(0.03f, 0.03f, 0.03f), float3(1.0f, 1.0f, 1.0f));
    const float3 sigma = scatter * 0.52f;
    const float3 invTwoSigmaSq = 0.5f / (sigma * sigma);
    const float maxDepthDiff = max(worldRadius * 2.5f, centerZ * 0.02f);
    const float2 safeTexel = max(gTexelSize, float2(1e-6f, 1e-6f));

    float3 colorSum = centerColor.rgb;
    float3 weightSum = float3(1.0f, 1.0f, 1.0f);

    [unroll]
    for (int i = -kSssRadius; i <= kSssRadius; ++i)
    {
        if (i == 0)
        {
            continue;
        }
        const float2 rawSampleUv = input.uv + stepUv * float(i);
        if (any(rawSampleUv < 0.0f) || any(rawSampleUv > 1.0f))
        {
            continue;
        }
        // Snap to texel centre so colour, depth and G-buffer flags come from the exact same pixel
        const float2 sampleUv = (floor(rawSampleUv / safeTexel) + 0.5f) * safeTexel;
        const float sampleRawD = gDepth.SampleLevel(gPointSampler, sampleUv, 0.0f);
        if (sampleRawD >= 0.99999f)
        {
            continue;
        }
        const float4 sampleNorm = gViewNormals.SampleLevel(gPointSampler, sampleUv, 0.0f);
        if (!SceneNormalHasSurface(sampleNorm) || (SceneMaterialFlags(sampleNorm) & kMaterialFlagSkinSss) == 0u)
        {
            continue;
        }
        const float sampleZ = SssLinearDepth(sampleRawD);
        const float depthDiff = abs(sampleZ - centerZ);
        if (depthDiff > maxDepthDiff * 2.0f)
        {
            continue;
        }
        const float depthWeight = exp(-4.0f * pow(depthDiff / max(maxDepthDiff, 1e-4f), 2.0f));
        const float t = float(i) / float(kSssRadius);
        const float3 w = exp(-(t * t) * invTwoSigmaSq) * depthWeight;
        const float3 sampleRgb = gScene.SampleLevel(gPointSampler, sampleUv, 0.0f).rgb;
        colorSum += sampleRgb * w;
        weightSum += w;
    }

    const float3 scattered = colorSum / max(weightSum, float3(1e-5f, 1e-5f, 1e-5f));
    const float blend = saturate(strength * 2.0f);
    return float4(lerp(centerColor.rgb, scattered, blend), centerColor.a);
}
