#include "Post.hlsli"

// Temporal Anti-Aliasing resolve (Ticket 25):
//   - 3x3 closest-depth velocity dilation + camera-only sky reprojection
//   - 5-tap Catmull-Rom bicubic history sampling
//   - HDR firefly compression (linear in [0, 1], Reinhard above 1.0)
//   - YCoCg variance clipping (Salvi)
//   - Adaptive static sample counter in alpha channel for exact zero-oscillation convergence
Texture2D<float4> gHistory : register(t4);

float4 MulRowMajor(float4 v, float4 r0, float4 r1, float4 r2, float4 r3)
{
    return v.x * r0 + v.y * r1 + v.z * r2 + v.w * r3;
}

float Luma(float3 c)
{
    return dot(c, float3(0.2126f, 0.7152f, 0.0722f));
}

// Linear in [0, 1] so LDR geometry edges converge with zero bias; smoothly compresses HDR fireflies (> 1.0)
float3 CompressHdr(float3 c)
{
    float l = Luma(max(c, 0.0f));
    if (l <= 1.0f) return max(c, 0.0f);
    float excess = l - 1.0f;
    float compressedL = 1.0f + excess / (1.0f + excess);
    return max(c, 0.0f) * (compressedL / max(l, 1e-6f));
}

float3 UncompressHdr(float3 c)
{
    float l = Luma(max(c, 0.0f));
    if (l <= 1.0f) return max(c, 0.0f);
    float excess = min(l - 1.0f, 0.999f);
    float originalL = 1.0f + excess / max(1.0f - excess, 1e-3f);
    return max(c, 0.0f) * (originalL / max(l, 1e-6f));
}

float3 RgbToYCoCg(float3 c)
{
    return float3(
         0.25f * c.r + 0.5f * c.g + 0.25f * c.b,
         0.5f  * c.r              - 0.5f  * c.b,
        -0.25f * c.r + 0.5f * c.g - 0.25f * c.b);
}

float3 YCoCgToRgb(float3 ycc)
{
    float t = ycc.x - ycc.z;
    return float3(t + ycc.y, ycc.x + ycc.z, t - ycc.y);
}

// Clip history color toward box center along ray (preserves hue better than per-axis clamp)
float3 ClipToAabb(float3 aabbMin, float3 aabbMax, float3 center, float3 history, out float clipFrac)
{
    float3 dir = history - center;
    float3 extents = max((aabbMax - aabbMin) * 0.5f, float3(1e-5f, 1e-5f, 1e-5f));
    float3 boxCenter = (aabbMin + aabbMax) * 0.5f;
    float3 offset = history - boxCenter;
    float3 unit = abs(offset / extents);
    float maxComp = max(unit.x, max(unit.y, unit.z));
    if (maxComp > 1.0f)
    {
        clipFrac = saturate((maxComp - 1.0f) / maxComp);
        return boxCenter + offset / maxComp;
    }
    clipFrac = 0.0f;
    return history;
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

float4 SampleHistoryCatmullRom(float2 uv, float2 texSize, float2 invTexSize)
{
    float2 samplePos = uv * texSize;
    float2 texPos1 = floor(samplePos - 0.5f) + 0.5f;
    float2 f = samplePos - texPos1;

    float2 w0 = f * (-0.5f + f * (1.0f - 0.5f * f));
    float2 w1 = 1.0f + f * f * (-2.5f + 1.5f * f);
    float2 w2 = f * (0.5f + f * (2.0f - 1.5f * f));
    float2 w3 = f * f * (-0.5f + 0.5f * f);

    float2 w12 = w1 + w2;
    float2 offset12 = w2 / max(w12, float2(1e-5f, 1e-5f));

    float2 texPos0 = (texPos1 - 1.0f) * invTexSize;
    float2 texPos3 = (texPos1 + 2.0f) * invTexSize;
    float2 texPos12 = (texPos1 + offset12) * invTexSize;

    float4 result = float4(0.0f, 0.0f, 0.0f, 0.0f);
    result += gHistory.SampleLevel(gLinearSampler, float2(texPos12.x, texPos0.y), 0) * (w12.x * w0.y);
    result += gHistory.SampleLevel(gLinearSampler, float2(texPos0.x,  texPos12.y), 0) * (w0.x  * w12.y);
    result += gHistory.SampleLevel(gLinearSampler, float2(texPos12.x, texPos12.y), 0) * (w12.x * w12.y);
    result += gHistory.SampleLevel(gLinearSampler, float2(texPos3.x,  texPos12.y), 0) * (w3.x  * w12.y);
    result += gHistory.SampleLevel(gLinearSampler, float2(texPos12.x, texPos3.y), 0) * (w12.x * w3.y);

    float weightSum = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    result /= max(weightSum, 1e-5f);
    return max(result, float4(0.0f, 0.0f, 0.0f, 0.0f));
}

float4 main(PostVSOutput input) : SV_TARGET
{
    const float2 uv = input.uv;
    const float2 invTexSize = gTexelSize;
    const float2 texSize = 1.0f / max(invTexSize, float2(1e-6f, 1e-6f));
    const float historyValid = gParams[4].x;

    // 1. Sample 3x3 current neighborhood for YCoCg variance bounds and closest-depth velocity dilation
    float3 m1 = float3(0.0f, 0.0f, 0.0f);
    float3 m2 = float3(0.0f, 0.0f, 0.0f);
    float3 minYcc = float3( 1e9f,  1e9f,  1e9f);
    float3 maxYcc = float3(-1e9f, -1e9f, -1e9f);
    float3 centerRgb = float3(0.0f, 0.0f, 0.0f);

    float closestDepth = 1.0f;
    float2 closestUv = uv;

    [unroll]
    for (int dy = -1; dy <= 1; ++dy)
    {
        [unroll]
        for (int dx = -1; dx <= 1; ++dx)
        {
            float2 tapUv = clamp(uv + float2(dx, dy) * invTexSize, invTexSize * 0.5f, 1.0f - invTexSize * 0.5f);
            float3 tapRgb = CompressHdr(gScene.SampleLevel(gPointSampler, tapUv, 0).rgb);
            if (dx == 0 && dy == 0) centerRgb = tapRgb;
            float3 ycc = RgbToYCoCg(tapRgb);
            m1 += ycc;
            m2 += ycc * ycc;
            minYcc = min(minYcc, ycc);
            maxYcc = max(maxYcc, ycc);

            float d = gDepth.SampleLevel(gPointSampler, tapUv, 0);
            if (d < closestDepth)
            {
                closestDepth = d;
                closestUv = tapUv;
            }
        }
    }

    if (historyValid < 0.5f)
    {
        return float4(UncompressHdr(centerRgb), 1.0f);
    }

    // 2. Motion vector (camera-only analytical velocity for sky pixels)
    float2 motion = (closestDepth >= 0.99999f)
        ? ComputeSkyMotion(uv)
        : gViewMotionVectors.SampleLevel(gPointSampler, closestUv, 0).xy;

    float2 prevUv = uv - motion;
    if (prevUv.x < 0.0f || prevUv.x > 1.0f || prevUv.y < 0.0f || prevUv.y > 1.0f)
    {
        return float4(UncompressHdr(centerRgb), 1.0f);
    }

    // 3. Reproject previous frame with Catmull-Rom bicubic sampling
    float4 histSample = SampleHistoryCatmullRom(prevUv, texSize, invTexSize);
    float3 histRgb = CompressHdr(histSample.rgb);
    float prevCount = clamp(histSample.a, 1.0f, 64.0f);

    // 4. YCoCg variance clipping (tightens when velocity is high to eliminate ghosting)
    float3 mean = m1 / 9.0f;
    float3 sigma = sqrt(max(m2 / 9.0f - mean * mean, float3(0.0f, 0.0f, 0.0f)));
    float velPx = length(motion * texSize);
    float gamma = lerp(1.15f, 0.75f, saturate(velPx * 0.5f));
    float3 boxMin = max(minYcc, mean - gamma * sigma);
    float3 boxMax = min(maxYcc, mean + gamma * sigma);

    float clipFrac = 0.0f;
    float3 clippedHistYcc = ClipToAabb(boxMin, boxMax, mean, RgbToYCoCg(histRgb), clipFrac);
    float3 clippedHistRgb = max(YCoCgToRgb(clippedHistYcc), float3(0.0f, 0.0f, 0.0f));

    // 5. Adaptive blend weight:
    //    - Static unclipped pixel: exact running average 1 / N up to 64 frames (zero oscillation)
    //    - Moving or variance-clipped pixel: responsive exponential weight so trails vanish immediately
    float alpha;
    float newCount;
    if (velPx < 0.05f && clipFrac < 0.01f)
    {
        newCount = min(prevCount + 1.0f, 64.0f);
        alpha = 1.0f / newCount;
    }
    else
    {
        float motionAlpha = lerp(0.12f, 0.35f, saturate(velPx / 8.0f));
        alpha = max(motionAlpha, clipFrac * 0.65f);
        newCount = clamp(1.0f / max(alpha, 0.05f), 1.0f, 8.0f);
    }

    float3 resolved = lerp(clippedHistRgb, centerRgb, alpha);
    return float4(UncompressHdr(resolved), newCount);
}
