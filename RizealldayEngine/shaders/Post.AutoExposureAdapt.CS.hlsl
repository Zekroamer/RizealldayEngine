// Averages histogram bins between [lowPercent, highPercent], adapts exposure in EV space, and clears the histogram.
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

RWStructuredBuffer<uint> gHistogram : register(u0);
RWStructuredBuffer<float> gExposure : register(u1);

groupshared uint sHist[64];

[numthreads(64, 1, 1)]
void main(uint groupIndex : SV_GroupIndex)
{
    sHist[groupIndex] = gHistogram[groupIndex];
    gHistogram[groupIndex] = 0u; // reset for next frame
    GroupMemoryBarrierWithGroupSync();

    if (groupIndex == 0u)
    {
        float totalWeight = 0.0f;
        [unroll]
        for (uint i = 0u; i < 64u; ++i)
        {
            totalWeight += float(sHist[i]);
        }

        float avgLogLum = 0.0f;
        if (totalWeight > 0.0f)
        {
            const float lo = clamp(gLowPercent, 0.0f, 0.99f);
            const float hi = clamp(gHighPercent, lo + 0.01f, 1.0f);
            const float lowCut = totalWeight * lo;
            const float highCut = totalWeight * hi;
            const float range = gMaxLogLum - gMinLogLum;

            float cumulative = 0.0f;
            float weightedLogSum = 0.0f;
            float selectedWeight = 0.0f;
            for (uint i = 0u; i < 64u; ++i)
            {
                const float count = float(sHist[i]);
                const float binStart = cumulative;
                const float binEnd = cumulative + count;
                cumulative = binEnd;
                if (count > 0.0f)
                {
                    const float overlapStart = max(binStart, lowCut);
                    const float overlapEnd = min(binEnd, highCut);
                    if (overlapEnd > overlapStart)
                    {
                        const float w = overlapEnd - overlapStart;
                        const float binCenterLog = gMinLogLum + ((float(i) + 0.5f) / 64.0f) * range;
                        weightedLogSum += binCenterLog * w;
                        selectedWeight += w;
                    }
                }
            }
            if (selectedWeight > 0.0f)
            {
                avgLogLum = weightedLogSum / selectedWeight;
            }
        }

        const float loEV = min(gMinEV, gMaxEV);
        const float hiEV = max(gMinEV, gMaxEV);
        const float clampedEV = clamp(avgLogLum, loEV, hiEV);
        const float targetExposure = max((gTargetKey / max(exp2(clampedEV), 1e-5f)) * exp2(gExposureCompensation), 1e-4f);

        const float prevExposure = gExposure[0];
        float adapted = targetExposure;
        if (gReset == 0u && gDeltaTime > 0.0f && prevExposure > 1e-5f)
        {
            const float tau = (targetExposure > prevExposure) ? gAdaptSpeedUp : gAdaptSpeedDown;
            if (tau > 1e-4f)
            {
                const float alpha = 1.0f - exp(-gDeltaTime / tau);
                adapted = exp2(lerp(log2(prevExposure), log2(targetExposure), alpha));
            }
        }
        gExposure[0] = adapted;
    }
}
