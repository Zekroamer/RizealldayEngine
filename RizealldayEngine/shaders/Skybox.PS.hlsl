#include "Sky.Atmosphere.hlsli"

struct SkyboxVSOutput
{
    float4 position : SV_POSITION;
    float3 viewDir : TEXCOORD0;
};

struct SkyboxConstants
{
    float4x4 invViewProj;
    float4 topColor;
    float4 horizonColor;
    float4 bottomColor;
    float4 solidColor;
    float rotation;
    float exposure;
    int mode; // 0: Gradient, 1: SolidColor, 2: Cubemap, 3: Procedural
    float time;
    float4 sunDirection;      // xyz = unit dir toward sun, w = starsIntensity
    float4 moonDirection;     // xyz = unit dir toward moon, w = moonSize
    float4 proceduralParams;  // x = moonPhase, y = rayleighStrength, z = mieStrength, w = hasStarTexture
    float4 groundAlbedoAndPad;// xyz = groundAlbedo, w = pad
};

ConstantBuffer<SkyboxConstants> gSkybox : register(b0);
TextureCube<float4> gSkyCubemap : register(t0);
Texture2D<float4> gSkyViewLut : register(t1);
Texture2D<float4> gTransmittanceLut : register(t2);
Texture2D<float4> gStarTexture : register(t3);
SamplerState gSampler : register(s0);

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};

float2 SkyOctaEncode(float3 n)
{
    n /= (abs(n.x) + abs(n.y) + abs(n.z) + 1e-6f);
    if (n.y < 0.0f) {
        float2 s = float2(n.x >= 0.0f ? 1.0f : -1.0f, n.z >= 0.0f ? 1.0f : -1.0f);
        n.xz = (1.0f - abs(n.zx)) * s;
    }
    return n.xz * 0.5f + 0.5f;
}

float3 Hash32(float2 p)
{
    float3 p3 = frac(float3(p.xyx) * float3(0.1031f, 0.1030f, 0.0973f));
    p3 += dot(p3, p3.yxz + 33.33f);
    return frac((p3.xxy + p3.yzz) * p3.zyx);
}

float3 EvaluateProceduralStars(float3 dir, float timeSec)
{
    float2 octUv = SkyOctaEncode(dir);
    float2 grid = octUv * 96.0f;
    float2 cell = floor(grid);
    float2 local = frac(grid);

    float3 h = Hash32(cell);
    if (h.x < 0.88f) return 0.0f;

    float2 center = lerp(float2(0.24f, 0.24f), float2(0.76f, 0.76f), h.yz);
    float dist = length(local - center);
    float radius = lerp(0.08f, 0.17f, frac(h.x * 37.3f));
    float disk = smoothstep(radius, radius * 0.25f, dist);
    if (disk <= 0.0f) return 0.0f;

    float twinkle = 0.78f + 0.22f * sin(timeSec * (2.5f + h.y * 4.0f) + h.z * 6.2831853f);
    float brightness = lerp(0.35f, 1.45f, pow(frac(h.x * 113.7f), 1.5f)) * twinkle;
    float3 tint = lerp(float3(0.78f, 0.88f, 1.0f), float3(1.0f, 0.90f, 0.74f), h.y);
    return tint * brightness * disk;
}

PixelShaderOutput main(SkyboxVSOutput input)
{
    PixelShaderOutput output;
    
    // Mode 1: Solid Color
    if (gSkybox.mode == 1)
    {
        output.color = gSkybox.solidColor;
        return output;
    }
    
    float3 dir = normalize(input.viewDir);
    
    // Mode 2: Cubemap
    if (gSkybox.mode == 2)
    {
        float rad = radians(gSkybox.rotation);
        float cosR = cos(rad);
        float sinR = sin(rad);
        float3 rotDir = float3(
            dir.x * cosR + dir.z * sinR,
            dir.y,
            -dir.x * sinR + dir.z * cosR
        );
        
        float4 skySample = gSkyCubemap.Sample(gSampler, rotDir);
        output.color = float4(skySample.rgb * gSkybox.exposure, 1.0f);
        return output;
    }

    // Mode 3: Procedural physical atmosphere + sun disk + night stars & moon
    if (gSkybox.mode == 3)
    {
        float3 sunDir = normalize(gSkybox.sunDirection.xyz);
        float3 moonDir = normalize(gSkybox.moonDirection.xyz);

        float2 skyUv = SkyViewDirToUv(dir);
        float3 sky = gSkyViewLut.SampleLevel(gSampler, skyUv, 0.0f).rgb;

        // Sun disk attenuated by atmospheric transmittance (only above horizon)
        if (dir.y > -0.02f) {
            float cosSun = dot(dir, sunDir);
            const float sunRadius = 0.014f;
            float sunDisk = smoothstep(cos(sunRadius * 1.25f), cos(sunRadius * 0.82f), cosSun);
            if (sunDisk > 0.0f) {
                float3 sunTrans = SampleTransmittance(gTransmittanceLut, gSampler, kBottomRadiusKm + 0.05f, max(dir.y, 0.0f));
                float horizonFade = smoothstep(-0.02f, 0.01f, dir.y);
                sky += sunDisk * horizonFade * sunTrans * (kSunIrradiance * 4.5f);
            }
        }

        // Night sky: faint airglow, procedural star field (+ optional equirectangular star texture), moon disk with phase
        float nightFactor = smoothstep(0.08f, -0.10f, sunDir.y);
        if (nightFactor > 0.001f && dir.y > -0.02f) {
            float aboveHorizon = smoothstep(-0.02f, 0.14f, dir.y);
            // Faint blue-green night airglow
            float3 airglow = lerp(float3(0.008f, 0.011f, 0.020f), float3(0.004f, 0.006f, 0.014f), saturate(dir.y));
            sky += airglow * nightFactor * aboveHorizon;

            // Procedural stars + optional star texture
            float starsIntensity = max(gSkybox.sunDirection.w, 0.0f);
            if (starsIntensity > 0.0f) {
                float3 stars = EvaluateProceduralStars(dir, gSkybox.time);
                if (gSkybox.proceduralParams.w > 0.5f) {
                    float2 starUv = float2(atan2(dir.z, dir.x) / (2.0f * kSkyPi) + 0.5f, acos(clamp(dir.y, -1.0f, 1.0f)) / kSkyPi);
                    stars += gStarTexture.SampleLevel(gSampler, starUv, 0.0f).rgb;
                }
                sky += stars * starsIntensity * nightFactor * aboveHorizon;
            }

            // Moon disk with phase illumination (moonPhase: 0 = new, 0.5 = full, 1 = new)
            float moonSize = max(gSkybox.moonDirection.w, 0.05f);
            float moonRadius = 0.026f * moonSize;
            float cosMoon = dot(dir, moonDir);
            float cosEdge = cos(moonRadius);
            if (cosMoon > cosEdge * 0.999f) {
                float3 upRef = abs(moonDir.y) < 0.95f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
                float3 mRight = normalize(cross(upRef, moonDir));
                float3 mUp = cross(moonDir, mRight);
                float2 mLocal = float2(dot(dir - moonDir * cosMoon, mRight), dot(dir - moonDir * cosMoon, mUp)) / max(sin(moonRadius), 1e-4f);
                float r2 = dot(mLocal, mLocal);
                if (r2 <= 1.0f) {
                    float nz = sqrt(max(1.0f - r2, 0.0f));
                    float3 sphereN = normalize(float3(mLocal.x, mLocal.y, nz));
                    float phaseAngle = (gSkybox.proceduralParams.x - 0.5f) * (2.0f * kSkyPi);
                    float3 phaseLight = normalize(float3(sin(phaseAngle), 0.15f, cos(phaseAngle)));
                    float lit = smoothstep(-0.08f, 0.25f, dot(sphereN, phaseLight));
                    float edge = smoothstep(1.0f, 0.88f, r2);
                    float3 moonCol = float3(0.85f, 0.88f, 0.94f) * (0.04f + 0.96f * lit) * edge;
                    sky = lerp(sky, moonCol * 0.85f, edge * aboveHorizon * nightFactor);
                }
            }
        }

        output.color = float4(max(sky, 0.0f) * gSkybox.exposure, 1.0f);
        return output;
    }
    
    // Mode 0: Gradient
    // dir.y is elevation angle (-1 bottom to +1 top)
    float t = saturate(dir.y);
    float4 col = lerp(gSkybox.horizonColor, gSkybox.topColor, t);
    if (dir.y < 0.0f)
    {
        col = lerp(gSkybox.horizonColor, gSkybox.bottomColor, saturate(-dir.y * 2.0f));
    }
    
    output.color = col;
    output.color.a = 1.0f;
    return output;
}
