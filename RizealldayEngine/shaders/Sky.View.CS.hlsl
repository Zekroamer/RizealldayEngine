#include "Sky.Atmosphere.hlsli"

cbuffer AtmosphereParams : register(b0)
{
    float4 gSunDirAndTime;
    float4 gAtmoStrengths;
    float4 gGroundAndFog;
    float4 gCameraPosAndFalloff;
    float4x4 gInvViewProj;
};

Texture2D<float4> gTransmittance : register(t0);
Texture2D<float4> gMultiScatter : register(t1);
SamplerState gLinearClamp : register(s0);
RWTexture2D<float4> gOutSkyView : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint w, h;
    gOutSkyView.GetDimensions(w, h);
    if (dtid.x >= w || dtid.y >= h) return;

    float2 uv = (float2(dtid.xy) + 0.5f) / float2(w, h);
    float3 rd = SkyViewUvToDir(uv);
    float3 sunDir = normalize(gSunDirAndTime.xyz);

    float camAltKm = max(gCameraPosAndFalloff.y * 0.001f, 0.05f);
    float3 ro = float3(0.0f, kBottomRadiusKm + camAltKm, 0.0f);

    float tGround = RaySphereIntersectNearest(ro, rd, kBottomRadiusKm);
    float tTop = RaySphereIntersectNearest(ro, rd, kTopRadiusKm);
    float tMax = (tGround > 0.0f) ? tGround : tTop;
    if (tMax <= 0.0f) {
        gOutSkyView[dtid.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
        return;
    }

    float cosTheta = dot(rd, sunDir);
    float rPhase = RayleighPhase(cosTheta);
    float mPhase = MiePhase(cosTheta, kMiePhaseG);

    const int kSteps = 32;
    float3 luminance = 0.0f;
    float3 throughput = 1.0f;

    // Non-linear step spacing: denser near the observer/horizon where air density is highest
    float prevT = 0.0f;
    for (int i = 0; i < kSteps; ++i) {
        float s1 = float(i + 1) / float(kSteps);
        float nextT = tMax * s1 * s1;
        float dt = nextT - prevT;
        float midT = prevT + 0.5f * dt;
        prevT = nextT;

        float3 p = ro + rd * midT;
        float pr = length(p);
        float pAlt = pr - kBottomRadiusKm;

        float3 rayS, mieS, ext;
        SampleAtmosphereMedium(pAlt, gAtmoStrengths.x, gAtmoStrengths.y, rayS, mieS, ext);
        float3 stepTrans = exp(-ext * dt);
        float3 integ = (1.0f - stepTrans) / max(ext, 1e-6f);

        float3 up = p / max(pr, 1e-5f);
        float sunMu = dot(up, sunDir);
        float earthShadow = RaySphereIntersectNearest(p, sunDir, kBottomRadiusKm);
        float3 sunTrans = (earthShadow > 0.0f) ? 0.0f : SampleTransmittance(gTransmittance, gLinearClamp, pr, sunMu);
        float3 ms = SampleMultiScatter(gMultiScatter, gLinearClamp, pAlt, sunMu);

        float3 singleScatter = (rayS * rPhase + mieS * mPhase) * sunTrans;
        float3 multiScatter = (rayS + mieS) * ms;
        luminance += throughput * (singleScatter + multiScatter) * integ;
        throughput *= stepTrans;
    }

    // Subtle ground hemisphere bounce below the horizon
    if (tGround > 0.0f) {
        float3 gp = ro + rd * tGround;
        float3 gUp = normalize(gp);
        float gSunMu = max(dot(gUp, sunDir), 0.0f);
        float3 sunTrans = SampleTransmittance(gTransmittance, gLinearClamp, kBottomRadiusKm, gSunMu);
        float3 groundBounce = (saturate(gGroundAndFog.xyz) / kSkyPi) * (gSunMu * sunTrans + 0.08f * SampleMultiScatter(gMultiScatter, gLinearClamp, 0.0f, dot(float3(0, 1, 0), sunDir)));
        luminance += throughput * groundBounce;
    }

    gOutSkyView[dtid.xy] = float4(luminance * kSunIrradiance, 1.0f);
}
