// Shared scene lighting, cascaded shadow map PCF, PBR BRDF, and clustered point/spot lighting.
// Included by Object3d.PS.hlsl and Decal.PS.hlsl so decals match scene lighting identically.

struct DirectionalLightData
{
    float32_t4 color;
    float32_t3 direction;
    float32_t intensity;
    int32_t active;
    float32_t3 pad;
};

struct LightData
{
    float32_t3 position;
    float32_t radius;
    float32_t3 color;
    float32_t intensity;
    float32_t3 direction;
    float32_t decay;
    float32_t cosAngle;
    float32_t cosFalloffStart;
    int32_t isSpot;
    float32_t pad;
};

cbuffer LightGroup : register(b1)
{
    float32_t3 ambientColor;
    float32_t ambientIntensity;
    DirectionalLightData dirLight;
    float32_t4x4 cascadeMatrix[4];
    float32_t4 cascadeEnd;         // view depth where each cascade ends
    float32_t4 cascadeDepthScale;  // depth range of the first shadow map / of this cascade
    float32_t4 cascadeNormalScale; // texel size of this cascade / of the first shadow map
    int32_t shadowActive;
    float32_t shadowBias;
    float32_t shadowStrength;
    float32_t shadowNormalBias;
    float32_t4 viewDepthRow;       // dot(float4(world, 1), this) = view depth
    float32_t2 screenSize;
    float32_t clusterNear;
    float32_t clusterFar;
    float32_t environmentIntensity;
    float32_t environmentMaxMip;
    float32_t2 pad3;
};

Texture2D<float> gShadowMap : register(t1);
SamplerComparisonState gShadowSampler : register(s1);
TextureCube<float32_t4> gEnvironment : register(t5); // mip = roughness * environmentMaxMip
StructuredBuffer<LightData> gLights : register(t6);
StructuredBuffer<uint> gClusters : register(t7);       // offset | count << 24, see render/LightClusters.h
StructuredBuffer<uint> gClusterLights : register(t8);

static const uint kClusterX = 16;
static const uint kClusterY = 9;
static const uint kClusterZ = 16;
static const float32_t kPi = 3.14159265f;
static const float32_t kShadowTileTexel = 1.0f / 2048.0f; // the atlas is 2 x 2 tiles of 2048

float32_t CalculateShadow(float32_t3 worldPos, float32_t3 normal, float32_t3 lightDir, float32_t viewDepth)
{
    if (shadowActive == 0)
    {
        return 1.0f;
    }

    int cascade = 0;
    while (cascade < 4 && viewDepth >= cascadeEnd[cascade])
    {
        ++cascade;
    }
    if (cascade == 4)
    {
        return 1.0f; // beyond the shadow distance
    }

    // Normal offset bias to prevent shadow acne on curved/sloped surfaces
    float32_t NdotL = dot(normal, -lightDir);
    float32_t normalBias = shadowNormalBias * cascadeNormalScale[cascade] * saturate(1.0f - saturate(NdotL));
    float32_t3 biasedWorldPos = worldPos + normal * normalBias;

    float32_t4 lightSpacePos = mul(float32_t4(biasedWorldPos, 1.0f), cascadeMatrix[cascade]);
    if (lightSpacePos.w <= 0.0001f)
    {
        return 1.0f;
    }

    float32_t3 projCoords = lightSpacePos.xyz / lightSpacePos.w;

    // Convert NDC [-1, 1] to UV [0, 1] (invert Y for texture coords)
    float32_t2 shadowUV;
    shadowUV.x = projCoords.x * 0.5f + 0.5f;
    shadowUV.y = -projCoords.y * 0.5f + 0.5f;

    // Outside the light frustum: not in shadow. The margin keeps the filter inside this tile of the atlas.
    const float32_t margin = kShadowTileTexel * 1.5f;
    if (shadowUV.x < margin || shadowUV.x > 1.0f - margin ||
        shadowUV.y < margin || shadowUV.y > 1.0f - margin ||
        projCoords.z < 0.0f || projCoords.z > 1.0f)
    {
        return 1.0f;
    }

    // Slope-scaled depth bias
    float32_t cosTheta = saturate(NdotL);
    float32_t slope = sqrt(saturate(1.0f - cosTheta * cosTheta)) / max(0.001f, cosTheta);
    float32_t slopeBias = shadowBias * min(slope, 3.0f);
    float32_t compareDepth = projCoords.z - (shadowBias + slopeBias) * cascadeDepthScale[cascade];

    const float32_t2 tile = float32_t2(cascade % 2, cascade / 2) * 0.5f;
    const float32_t2 atlasUV = shadowUV * 0.5f + tile;

    // 3x3 PCF (Percentage Closer Filtering)
    float32_t shadow = 0.0f;
    const float32_t texelSize = kShadowTileTexel * 0.5f;
    [unroll]
    for (int x = -1; x <= 1; ++x)
    {
        [unroll]
        for (int y = -1; y <= 1; ++y)
        {
            float32_t2 offset = float32_t2(x, y) * texelSize;
            shadow += gShadowMap.SampleCmpLevelZero(gShadowSampler, atlasUV + offset, compareDepth);
        }
    }
    return shadow / 9.0f;
}

// Cook-Torrance GGX direct light contribution (energy-conserving diffuse + specular)
float32_t3 PbrLight(
    float32_t3 N, float32_t3 V, float32_t3 L, float32_t3 radiance,
    float32_t3 diffuseColor, float32_t3 F0, float32_t roughness)
{
    const float32_t NdotL = saturate(dot(N, L));
    if (NdotL <= 0.0f)
    {
        return float32_t3(0.0f, 0.0f, 0.0f);
    }
    const float32_t3 H = normalize(L + V);
    const float32_t NdotV = max(dot(N, V), 0.0001f);
    const float32_t NdotH = saturate(dot(N, H));
    const float32_t VdotH = saturate(dot(V, H));
    const float32_t a = max(roughness * roughness, 0.002f);
    const float32_t a2 = a * a;
    const float32_t denom = NdotH * NdotH * (a2 - 1.0f) + 1.0f;
    const float32_t D = a2 / (kPi * denom * denom);
    const float32_t visibility = 0.5f / (NdotL * sqrt(NdotV * NdotV * (1.0f - a2) + a2) + NdotV * sqrt(NdotL * NdotL * (1.0f - a2) + a2) + 0.0001f);
    const float32_t3 F = F0 + (1.0f - F0) * pow(1.0f - VdotH, 5.0f);
    return (diffuseColor * (1.0f - F) + D * visibility * F * kPi) * NdotL * radiance;
}

// Karis' fit of the environment BRDF, so no lookup texture is needed
float32_t3 EnvironmentBrdf(float32_t3 F0, float32_t roughness, float32_t NdotV)
{
    const float32_t4 c0 = float32_t4(-1.0f, -0.0275f, -0.572f, 0.022f);
    const float32_t4 c1 = float32_t4(1.0f, 0.0425f, 1.04f, -0.04f);
    const float32_t4 r = roughness * c0 + c1;
    const float32_t a004 = min(r.x * r.x, exp2(-9.28f * NdotV)) * r.x + r.y;
    const float32_t2 ab = float32_t2(-1.04f, 1.04f) * a004 + r.zw;
    return F0 * ab.x + ab.y;
}

// Evaluates directional sun (+ shadows), clustered point/spot lights, and ambient/IBL for a PBR surface.
void EvaluatePbrSceneLighting(
    float32_t3 worldPos,
    float32_t3 N,
    float32_t3 toEye,
    float32_t2 screenPos,
    float32_t3 albedo,
    float32_t roughness,
    float32_t metallic,
    float32_t occlusion,
    bool receiveShadows,
    SamplerState envSampler,
    out float32_t3 outDirect,
    out float32_t3 outAmbient)
{
    const float32_t3 diffuseColor = albedo * (1.0f - metallic);
    const float32_t3 F0 = lerp(float32_t3(0.04f, 0.04f, 0.04f), albedo, metallic);
    const float32_t viewDepth = dot(float32_t4(worldPos, 1.0f), viewDepthRow);

    outDirect = float32_t3(0.0f, 0.0f, 0.0f);

    // 1. Directional Light + Cascaded Shadow Map
    if (dirLight.active != 0)
    {
        float32_t3 lightDir = normalize(dirLight.direction);
        float32_t shadowFactor = 1.0f;
        if (receiveShadows)
        {
            float32_t shadow = CalculateShadow(worldPos, N, lightDir, viewDepth);
            shadowFactor = 1.0f - (1.0f - shadow) * shadowStrength;
        }
        const float32_t3 radiance = dirLight.color.rgb * dirLight.intensity * shadowFactor;
        outDirect += PbrLight(N, toEye, -lightDir, radiance, diffuseColor, F0, roughness);
    }

    // 2. Clustered Point & Spot Lights
    const uint tileX = min(uint(screenPos.x / max(screenSize.x, 1.0f) * kClusterX), kClusterX - 1);
    const uint tileY = min(uint(screenPos.y / max(screenSize.y, 1.0f) * kClusterY), kClusterY - 1);
    const float32_t sliceT = log(max(viewDepth, clusterNear) / max(clusterNear, 1e-4f)) / max(log(max(clusterFar, clusterNear + 1e-3f) / max(clusterNear, 1e-4f)), 1e-4f);
    const uint slice = min(uint(max(sliceT, 0.0f) * kClusterZ), kClusterZ - 1);
    const uint cluster = gClusters[(slice * kClusterY + tileY) * kClusterX + tileX];
    const uint firstLight = cluster & 0xFFFFFFu;
    const uint lightCount = cluster >> 24;
    for (uint i = 0; i < lightCount; ++i)
    {
        const LightData light = gLights[gClusterLights[firstLight + i]];
        float32_t3 lightVec = worldPos - light.position;
        float32_t dist = length(lightVec);
        float32_t3 lightDir = lightVec / max(dist, 0.0001f);

        float32_t attenuation = pow(saturate(-dist / max(0.001f, light.radius) + 1.0f), max(0.001f, light.decay));
        if (light.isSpot != 0)
        {
            float32_t cosTheta = dot(lightDir, light.direction);
            float32_t denom = max(0.001f, light.cosFalloffStart - light.cosAngle);
            attenuation *= saturate((cosTheta - light.cosAngle) / denom);
        }
        const float32_t3 radiance = light.color * light.intensity * attenuation;
        outDirect += PbrLight(N, toEye, -lightDir, radiance, diffuseColor, F0, roughness);
    }

    // 3. Ambient + Environment IBL
    const float32_t NdotV = max(dot(N, toEye), 0.0001f);
    const float32_t3 reflected = reflect(-toEye, N);
    const float32_t3 irradiance = gEnvironment.SampleLevel(envSampler, N, environmentMaxMip).rgb;
    const float32_t3 prefiltered = gEnvironment.SampleLevel(envSampler, reflected, roughness * environmentMaxMip).rgb;
    const float32_t3 ambient = (irradiance + ambientColor * ambientIntensity) * diffuseColor
        + prefiltered * EnvironmentBrdf(F0, roughness, NdotV);
    outAmbient = ambient * environmentIntensity * occlusion;
}
