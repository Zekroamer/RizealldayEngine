#include "Sky.Atmosphere.hlsli"

cbuffer AtmosphereParams : register(b0)
{
    float4 gSunDirAndTime;
    float4 gAtmoStrengths;      // x = rayleigh, y = mie, z = aerialMaxDist (meters), w = heightFogStart (meters)
    float4 gGroundAndFog;       // xyz = groundAlbedo, w = heightFogDensity
    float4 gCameraPosAndFalloff;// xyz = cameraPos, w = heightFogFalloff
    float4x4 gInvViewProj;
};

Texture2D<float4> gTransmittance : register(t0);
Texture2D<float4> gMultiScatter : register(t1);
Texture2D<float4> gSkyView : register(t2);
SamplerState gLinearClamp : register(s0);
RWTexture3D<float4> gOutAerial : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint w, h, d;
    gOutAerial.GetDimensions(w, h, d);
    if (dtid.x >= w || dtid.y >= h) return;

    float2 uv = (float2(dtid.xy) + 0.5f) / float2(w, h);
    float4 clipNear = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 0.0f, 1.0f);
    float4 clipFar  = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 1.0f, 1.0f);
    float4 worldNear = mul(clipNear, gInvViewProj);
    float4 worldFar  = mul(clipFar, gInvViewProj);
    float3 pNear = worldNear.xyz / max(abs(worldNear.w), 1e-6f);
    float3 pFar  = worldFar.xyz / max(abs(worldFar.w), 1e-6f);
    float3 rd = normalize(pFar - pNear);

    float3 sunDir = normalize(gSunDirAndTime.xyz);
    float maxDistMeters = max(gAtmoStrengths.z, 10.0f);
    float fogStart = max(gAtmoStrengths.w, 0.0f);
    float fogDensity = max(gGroundAndFog.w, 0.0f);
    float fogFalloff = max(gCameraPosAndFalloff.w, 0.0f);

    // Scenic aerial perspective scale (100 m world = 6 km optical path so distant objects clearly pick up sky colour)
    const float kAerialKmPerMeter = 0.06f;

    float cosTheta = dot(rd, sunDir);
    float rPhase = RayleighPhase(cosTheta);
    float mPhase = MiePhase(cosTheta, kMiePhaseG);

    // Directional sky tint used to light height fog so ground fog matches day/sunset/night sky
    float3 horizonDir = normalize(float3(rd.x, max(rd.y, 0.04f), rd.z));
    float3 fogSkyColor = gSkyView.SampleLevel(gLinearClamp, SkyViewDirToUv(horizonDir), 0.0f).rgb;

    float3 camPos = gCameraPosAndFalloff.xyz;
    float camAltKm = max(camPos.y * 0.001f, 0.05f);
    float3 roKm = float3(0.0f, kBottomRadiusKm + camAltKm, 0.0f);

    float3 inscatter = 0.0f;
    float3 throughput = 1.0f;
    float prevDistM = 0.0f;

    for (uint z = 0; z < d; ++z) {
        float s1 = float(z + 1) / float(d);
        float nextDistM = maxDistMeters * s1 * s1;
        float dtM = max(nextDistM - prevDistM, 1e-4f);
        float midDistM = prevDistM + 0.5f * dtM;
        prevDistM = nextDistM;

        // 1. Physical Rayleigh + Mie aerial perspective step
        float dtKm = dtM * kAerialKmPerMeter;
        float midKm = midDistM * kAerialKmPerMeter;
        float3 pKm = roKm + rd * midKm;
        float pr = length(pKm);
        float pAltKm = max(pr - kBottomRadiusKm, 0.0f);

        float3 rayS, mieS, ext;
        SampleAtmosphereMedium(pAltKm, gAtmoStrengths.x, gAtmoStrengths.y, rayS, mieS, ext);

        float3 up = pKm / max(pr, 1e-5f);
        float safeR = max(pr, kBottomRadiusKm + 0.02f);
        float3 safePKm = up * safeR;
        float sunMu = dot(up, sunDir);
        float earthShadow = RaySphereIntersectNearest(safePKm, sunDir, kBottomRadiusKm);
        float3 sunTrans = (earthShadow > 0.0f) ? 0.0f : SampleTransmittance(gTransmittance, gLinearClamp, safeR, sunMu);
        float3 ms = SampleMultiScatter(gMultiScatter, gLinearClamp, pAltKm, sunMu);

        float3 atmoStepTrans = exp(-ext * dtKm);
        float3 atmoInteg = (1.0f - atmoStepTrans) / max(ext, 1e-6f);
        float3 atmoScatter = ((rayS * rPhase + mieS * mPhase) * sunTrans + (rayS + mieS) * ms) * kSunIrradiance;

        inscatter += throughput * atmoScatter * atmoInteg;
        throughput *= atmoStepTrans;

        // 2. Exponential height fog thickening near ground (y <= 0), starting at heightFogStart
        if (fogDensity > 0.0f && nextDistM > fogStart) {
            float segStart = max(prevDistM - dtM, fogStart);
            float activeDt = max(nextDistM - segStart, 0.0f);
            float sampleY = camPos.y + rd.y * (segStart + 0.5f * activeDt);
            float heightWeight = (fogFalloff > 0.0f) ? exp(-fogFalloff * max(sampleY, -50.0f)) : 1.0f;
            float fogOptical = fogDensity * heightWeight * activeDt;
            float fogTrans = exp(-fogOptical);
            inscatter += throughput * fogSkyColor * (1.0f - fogTrans);
            throughput *= fogTrans;
        }

        float avgTrans = dot(throughput, float3(1.0f / 3.0f, 1.0f / 3.0f, 1.0f / 3.0f));
        gOutAerial[uint3(dtid.xy, z)] = float4(inscatter, saturate(avgTrans));
    }
}
