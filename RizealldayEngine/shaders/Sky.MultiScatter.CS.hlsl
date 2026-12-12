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
SamplerState gLinearClamp : register(s0);
RWTexture2D<float4> gOutMultiScatter : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint w, h;
    gOutMultiScatter.GetDimensions(w, h);
    if (dtid.x >= w || dtid.y >= h) return;

    float2 uv = (float2(dtid.xy) + 0.5f) / float2(w, h);
    float sunCosZenith = uv.x * 2.0f - 1.0f;
    float altKm = uv.y * (kTopRadiusKm - kBottomRadiusKm);
    float r = kBottomRadiusKm + clamp(altKm, 0.01f, (kTopRadiusKm - kBottomRadiusKm) - 0.01f);

    float3 ro = float3(0.0f, r, 0.0f);
    float3 sunDir = normalize(float3(SafeSqrt(1.0f - sunCosZenith * sunCosZenith), sunCosZenith, 0.0f));

    // Integrate isotropic multi-scattering over 64 uniform sphere directions (Fibonacci sphere)
    const int kDirCount = 64;
    const int kSteps = 20;
    const float kGoldenAngle = 2.399963229728653f;
    const float kIsotropicPhase = 1.0f / (4.0f * kSkyPi);
    const float3 groundAlbedo = saturate(gGroundAndFog.xyz);

    float3 l2ndSum = 0.0f;
    float3 fmsSum = 0.0f;

    for (int d = 0; d < kDirCount; ++d) {
        float z = 1.0f - 2.0f * (float(d) + 0.5f) / float(kDirCount);
        float radius = SafeSqrt(1.0f - z * z);
        float phi = float(d) * kGoldenAngle;
        float3 rd = float3(cos(phi) * radius, z, sin(phi) * radius);

        float tGround = RaySphereIntersectNearest(ro, rd, kBottomRadiusKm);
        float tTop = RaySphereIntersectNearest(ro, rd, kTopRadiusKm);
        float tMax = (tGround > 0.0f) ? tGround : tTop;
        if (tMax <= 0.0f) continue;

        float dt = tMax / float(kSteps);
        float3 throughput = 1.0f;
        float3 lum = 0.0f;
        float3 fms = 0.0f;

        for (int i = 0; i < kSteps; ++i) {
            float t = (float(i) + 0.5f) * dt;
            float3 p = ro + rd * t;
            float pr = length(p);
            float pAlt = pr - kBottomRadiusKm;

            float3 rayS, mieS, ext;
            SampleAtmosphereMedium(pAlt, gAtmoStrengths.x, gAtmoStrengths.y, rayS, mieS, ext);
            float3 scatter = rayS + mieS;
            float3 stepTrans = exp(-ext * dt);
            float3 integ = (1.0f - stepTrans) / max(ext, 1e-6f);

            float3 up = p / max(pr, 1e-5f);
            float sunMu = dot(up, sunDir);
            float groundHit = RaySphereIntersectNearest(p, sunDir, kBottomRadiusKm);
            float3 sunTrans = (groundHit > 0.0f) ? 0.0f : SampleTransmittance(gTransmittance, gLinearClamp, pr, sunMu);

            lum += throughput * scatter * kIsotropicPhase * sunTrans * integ;
            fms += throughput * scatter * integ;
            throughput *= stepTrans;
        }

        if (tGround > 0.0f) {
            float3 gp = ro + rd * tGround;
            float3 gUp = normalize(gp);
            float gSunMu = dot(gUp, sunDir);
            if (gSunMu > 0.0f) {
                float3 sunTrans = SampleTransmittance(gTransmittance, gLinearClamp, kBottomRadiusKm, gSunMu);
                lum += throughput * (groundAlbedo / kSkyPi) * gSunMu * sunTrans;
            }
        }

        l2ndSum += lum;
        fmsSum += fms;
    }

    float invN = 1.0f / float(kDirCount);
    float3 l2nd = l2ndSum * invN;
    float3 fms = min(fmsSum * invN, 0.95f);
    float3 psiMs = l2nd / max(1.0f - fms, 0.05f);
    gOutMultiScatter[dtid.xy] = float4(psiMs, 1.0f);
}
