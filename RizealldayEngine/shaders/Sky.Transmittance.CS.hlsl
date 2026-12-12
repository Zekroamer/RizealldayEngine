#include "Sky.Atmosphere.hlsli"

cbuffer AtmosphereParams : register(b0)
{
    float4 gSunDirAndTime;      // xyz = sun dir, w = time
    float4 gAtmoStrengths;      // x = rayleigh, y = mie, z = aerialMaxDist, w = heightFogStart
    float4 gGroundAndFog;       // xyz = groundAlbedo, w = heightFogDensity
    float4 gCameraPosAndFalloff;// xyz = cameraPos, w = heightFogFalloff
    float4x4 gInvViewProj;
};

RWTexture2D<float4> gOutTransmittance : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint w, h;
    gOutTransmittance.GetDimensions(w, h);
    if (dtid.x >= w || dtid.y >= h) return;

    float2 uv = (float2(dtid.xy) + 0.5f) / float2(w, h);
    float r, mu;
    UvToTransmittanceParams(uv, r, mu);

    float3 ro = float3(0.0f, r, 0.0f);
    float sinTheta = SafeSqrt(1.0f - mu * mu);
    float3 rd = float3(sinTheta, mu, 0.0f);

    float tMax = RaySphereIntersectNearest(ro, rd, kTopRadiusKm);
    if (tMax <= 0.0f) {
        gOutTransmittance[dtid.xy] = float4(1.0f, 1.0f, 1.0f, 1.0f);
        return;
    }

    const int kSteps = 40;
    float dt = tMax / float(kSteps);
    float3 opticalDepth = 0.0f;
    for (int i = 0; i < kSteps; ++i) {
        float t = (float(i) + 0.5f) * dt;
        float3 p = ro + rd * t;
        float alt = length(p) - kBottomRadiusKm;
        float3 rayS, mieS, ext;
        SampleAtmosphereMedium(alt, gAtmoStrengths.x, gAtmoStrengths.y, rayS, mieS, ext);
        opticalDepth += ext * dt;
    }

    float3 transmittance = exp(-opticalDepth);
    gOutTransmittance[dtid.xy] = float4(transmittance, 1.0f);
}
