#include "Post.hlsli"

// Camera & per-object motion blur along RG16F motion vectors (Ticket 25).
// Uses 3x3 max-velocity dilation, capped to motionBlurMaxPx, with 11 centered depth-aware taps.
float4 MulRowMajor(float4 v, float4 r0, float4 r1, float4 r2, float4 r3)
{
    return v.x * r0 + v.y * r1 + v.z * r2 + v.w * r3;
}

float2 ComputeSkyMotion(float2 uv)
{
    float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    float4 worldH = mul(float4(ndc, 0.9999f, 1.0f), gInvViewProj);
    float3 worldPos = worldH.xyz / max(abs(worldH.w), 1e-6f);
    float3 rayDir = normalize(worldPos - gCameraPos.xyz);
    float4 prevClip = MulRowMajor(float4(rayDir, 0.0f), gParams[0], gParams[1], gParams[2], gParams[3]);
    if (prevClip.w <= 1e-5f) return float2(0.0f, 0.0f);
    float2 prevNdc = prevClip.xy / prevClip.w;
    float2 prevUv = float2(prevNdc.x * 0.5f + 0.5f, 0.5f - prevNdc.y * 0.5f);
    return uv - prevUv;
}

float2 SamplePixelMotion(float2 uv, out float rawDepth)
{
    rawDepth = gDepth.SampleLevel(gPointSampler, uv, 0);
    if (rawDepth >= 0.99999f)
    {
        return ComputeSkyMotion(uv);
    }
    return gViewMotionVectors.SampleLevel(gPointSampler, uv, 0).xy;
}

float4 main(PostVSOutput input) : SV_TARGET
{
    const float2 uv = input.uv;
    const float2 invTexSize = gTexelSize;
    const float2 texSize = 1.0f / max(invTexSize, float2(1e-6f, 1e-6f));
    const float strength = gParams[4].w;
    const float maxPx = gParams[5].x;

    float centerDepth = 1.0f;
    float2 centerMotion = SamplePixelMotion(uv, centerDepth);

    // 3x3 max-velocity dilation so moving silhouettes blur smoothly over adjacent pixels
    float2 bestMotion = centerMotion;
    float bestLenSq = dot(centerMotion * texSize, centerMotion * texSize);
    [unroll]
    for (int dy = -1; dy <= 1; ++dy)
    {
        [unroll]
        for (int dx = -1; dx <= 1; ++dx)
        {
            if (dx == 0 && dy == 0) continue;
            float2 tapUv = clamp(uv + float2(dx, dy) * invTexSize * 2.0f, invTexSize * 0.5f, 1.0f - invTexSize * 0.5f);
            float d = 1.0f;
            float2 m = SamplePixelMotion(tapUv, d);
            float lenSq = dot(m * texSize, m * texSize);
            // Only dilate from pixels at or in front of the center pixel
            if (lenSq > bestLenSq && d <= centerDepth + 0.002f)
            {
                bestLenSq = lenSq;
                bestMotion = m;
            }
        }
    }

    float2 velPx = bestMotion * texSize * strength;
    float velLen = length(velPx);
    float4 centerColor = gScene.SampleLevel(gPointSampler, uv, 0);
    if (velLen < 0.5f || maxPx <= 0.5f)
    {
        return centerColor;
    }

    if (velLen > maxPx)
    {
        velPx *= (maxPx / velLen);
    }
    float2 velUv = velPx * invTexSize;

    // 11 centered taps along [-0.5, +0.5] * velUv
    const int kTaps = 11;
    float3 accum = centerColor.rgb;
    float weightSum = 1.0f;

    [unroll]
    for (int i = 0; i < kTaps; ++i)
    {
        if (i == kTaps / 2) continue;
        float t = (float(i) / float(kTaps - 1)) - 0.5f;
        float2 sampleUv = clamp(uv + velUv * t, invTexSize * 0.5f, 1.0f - invTexSize * 0.5f);
        float sampleDepth = gDepth.SampleLevel(gPointSampler, sampleUv, 0);
        // Prevent distant background from bleeding strongly onto static foreground
        float depthWeight = (sampleDepth <= centerDepth + 0.002f || dot(centerMotion, centerMotion) > 1e-8f) ? 1.0f : 0.25f;
        float3 sampleRgb = gScene.SampleLevel(gLinearSampler, sampleUv, 0).rgb;
        accum += sampleRgb * depthWeight;
        weightSum += depthWeight;
    }

    return float4(accum / max(weightSum, 1e-5f), centerColor.a);
}
