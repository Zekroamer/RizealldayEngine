// 64-bin centre-weighted log2 luminance histogram (groupshared + fixed-point weights).
cbuffer AutoExposureConstants : register(b0)
{
    uint gSampleWidth;
    uint gSampleHeight;
    uint gFrameIndex;
    uint gReset;
    float gMinLogLum;
    float gMaxLogLum;
    float gLowPercent;
    float gHighPercent;
    float gMinEV;
    float gMaxEV;
    float gExposureCompensation;
    float gCenterWeight;
    float gDeltaTime;
    float gAdaptSpeedUp;
    float gAdaptSpeedDown;
    float gTargetKey;
};

Texture2D<float4> gScene : register(t0);
SamplerState gLinearSampler : register(s0);
RWStructuredBuffer<uint> gHistogram : register(u0);

groupshared uint sBins[64];

float2 CellJitter(uint2 coord, uint frame)
{
    const float2 p = float2(coord) + float2(float(frame & 63u) * 5.588238f, float(frame & 63u) * 7.131917f);
    const float jx = frac(52.9829189f * frac(dot(p, float2(0.06711056f, 0.00583715f))));
    const float jy = frac(52.9829189f * frac(dot(p + 17.3f, float2(0.06711056f, 0.00583715f))));
    return float2(jx, jy);
}

[numthreads(16, 16, 1)]
void main(uint3 dispatchId : SV_DispatchThreadID, uint groupIndex : SV_GroupIndex)
{
    if (groupIndex < 64u)
    {
        sBins[groupIndex] = 0u;
    }
    GroupMemoryBarrierWithGroupSync();

    if (dispatchId.x < gSampleWidth && dispatchId.y < gSampleHeight)
    {
        const float2 jitter = CellJitter(dispatchId.xy, gFrameIndex);
        const float2 uv = saturate((float2(dispatchId.xy) + jitter) / float2(max(gSampleWidth, 1u), max(gSampleHeight, 1u)));
        const float3 rgb = max(gScene.SampleLevel(gLinearSampler, uv, 0.0f).rgb, 0.0f);
        const float luma = dot(rgb, float3(0.2126f, 0.7152f, 0.0722f));

        uint bin = 0u;
        if (luma > 1e-5f)
        {
            const float range = max(gMaxLogLum - gMinLogLum, 1e-4f);
            const float t = saturate((log2(luma) - gMinLogLum) / range);
            bin = min(63u, (uint)floor(t * 64.0f));
        }

        const float2 centered = (uv - 0.5f) * 2.0f;
        const float centerFalloff = exp(-dot(centered, centered) * 2.0f);
        const float weight = lerp(1.0f, max(gCenterWeight, 1.0f), centerFalloff);
        const uint fixedWeight = (uint)max(1.0f, round(weight * 16.0f));
        InterlockedAdd(sBins[bin], fixedWeight);
    }

    GroupMemoryBarrierWithGroupSync();

    if (groupIndex < 64u && sBins[groupIndex] > 0u)
    {
        InterlockedAdd(gHistogram[groupIndex], sBins[groupIndex]);
    }
}
