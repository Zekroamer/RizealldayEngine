// Volumetric Fog + Light Shafts — Pass 1: Froxel Injection + Temporal Reprojection (Ticket 24)
// Grid: 160 x 90 x 64 (exponential depth slices from nearClip to volumetricDistance).
// Writes float4(inScatteredRadiance, extinctionDensity) into gOutVolume.

static const uint kClusterX = 16;
static const uint kClusterY = 9;
static const uint kClusterZ = 16;

struct DirectionalLightData
{
    float4 color;
    float3 direction;
    float intensity;
    int active;
    float3 pad;
};

struct LightGroupGPU
{
    float3 ambientColor;
    float ambientIntensity;
    DirectionalLightData directionalLight;
    float4x4 cascadeMatrix[4];
    float4 cascadeEnd;
    float4 cascadeDepthScale;
    float4 cascadeNormalScale;
    int shadowActive;
    float shadowBias;
    float shadowStrength;
    float shadowNormalBias;
    float4 viewDepthRow;
    float2 screenSize;
    float clusterNear;
    float clusterFar;
    float environmentIntensity;
    float environmentMaxMip;
    float2 pad;
    float4x4 spotShadowMatrix[4];
    float4 spotShadowParams[4];
    float4 pointShadowPosAndFar;
    float4 pointShadowParams;
};

struct LightGPU
{
    float3 position;
    float radius;
    float3 color;
    float intensity;
    float3 direction;
    float decay;
    float cosAngle;
    float cosFalloffStart;
    int isSpot;
    int shadowIndex;
};

struct FogVolumeGPU
{
    float4x4 invWorld;
    float3 color;
    float density;
    float3 pad;
    float edgeFade;
};

cbuffer VolumetricFogConstants : register(b0)
{
    float4 gCamPos;          // xyz = camera world pos, w = tanHalfFovX
    float4 gCamRight;        // xyz = unit right, w = tanHalfFovY
    float4 gCamUp;           // xyz = unit up, w = nearZ
    float4 gCamForward;      // xyz = unit forward, w = maxDistance
    float4 gFogColorDensity; // rgb = global fog color, a = global volumetric density
    float4 gFogParams;       // x = fogHeight, y = fogHeightFalloff, z = anisotropy g, w = sunScattering
    float4 gFogParams2;      // x = localScattering, y = historyBlend, z = volumeCount (as float), w = frameIndex (as float)
    uint4  gGridInfo;        // x = gridX, y = gridY, z = gridZ, w = historyValid (0/1)
    float4x4 gPrevViewProj;
    float4 gPrevViewDepthRow;
};

ConstantBuffer<LightGroupGPU> gLight : register(b1);
StructuredBuffer<LightGPU> gLights : register(t0);
StructuredBuffer<uint> gClusters : register(t1);
StructuredBuffer<uint> gClusterLights : register(t2);
StructuredBuffer<FogVolumeGPU> gVolumes : register(t3);
Texture2D<float> gShadowMap : register(t4);
Texture2D<float> gSpotShadowMap : register(t5);
TextureCube<float> gPointShadowMap : register(t6);
Texture3D<float4> gPrevInject : register(t7);
RWTexture3D<float4> gOutInject : register(u0);

SamplerState gLinearSampler : register(s0);
SamplerComparisonState gShadowSampler : register(s1);

float HenyeyGreenstein(float cosTheta, float g)
{
    const float g2 = g * g;
    const float denom = max(1.0f + g2 - 2.0f * g * cosTheta, 1e-4f);
    // Scaled by 4*PI so isotropic g = 0 evaluates to 1.0
    return (1.0f - g2) / pow(denom, 1.5f);
}

float SampleDirectionalShadow(float3 worldPos, float viewDepth)
{
    if (gLight.shadowActive == 0) return 1.0f;
    int cascade = -1;
    if (gLight.cascadeEnd.x > 0.0f && viewDepth <= gLight.cascadeEnd.x) cascade = 0;
    else if (gLight.cascadeEnd.y > 0.0f && viewDepth <= gLight.cascadeEnd.y) cascade = 1;
    else if (gLight.cascadeEnd.z > 0.0f && viewDepth <= gLight.cascadeEnd.z) cascade = 2;
    else if (gLight.cascadeEnd.w > 0.0f && viewDepth <= gLight.cascadeEnd.w) cascade = 3;
    if (cascade < 0) return 1.0f;

    float4x4 mat = gLight.cascadeMatrix[0];
    float depthScale = gLight.cascadeDepthScale.x;
    if (cascade == 1) { mat = gLight.cascadeMatrix[1]; depthScale = gLight.cascadeDepthScale.y; }
    else if (cascade == 2) { mat = gLight.cascadeMatrix[2]; depthScale = gLight.cascadeDepthScale.z; }
    else if (cascade == 3) { mat = gLight.cascadeMatrix[3]; depthScale = gLight.cascadeDepthScale.w; }

    const float4 lp = mul(float4(worldPos, 1.0f), mat);
    if (lp.w <= 1e-5f) return 1.0f;
    const float3 ndc = lp.xyz / lp.w;
    const float2 uv = float2(ndc.x * 0.5f + 0.5f, -ndc.y * 0.5f + 0.5f);
    if (uv.x <= 0.001f || uv.x >= 0.999f || uv.y <= 0.001f || uv.y >= 0.999f || ndc.z <= 0.0f || ndc.z >= 1.0f) {
        return 1.0f;
    }
    const float2 tileOrigin = float2(float(cascade % 2), float(cascade / 2)) * 0.5f;
    const float2 atlasUv = tileOrigin + uv * 0.5f;
    const float bias = gLight.shadowBias * max(depthScale, 0.25f) * 1.5f;
    const float s = gShadowMap.SampleCmpLevelZero(gShadowSampler, atlasUv, saturate(ndc.z - bias));
    return 1.0f - (1.0f - s) * gLight.shadowStrength;
}

float SampleLocalShadow(LightGPU light, float3 worldPos)
{
    if (light.shadowIndex < 0) return 1.0f;
    if (light.shadowIndex < 4) {
        const int slot = light.shadowIndex;
        float4x4 mat = gLight.spotShadowMatrix[0];
        float4 sp = gLight.spotShadowParams[0];
        if (slot == 1) { mat = gLight.spotShadowMatrix[1]; sp = gLight.spotShadowParams[1]; }
        else if (slot == 2) { mat = gLight.spotShadowMatrix[2]; sp = gLight.spotShadowParams[2]; }
        else if (slot == 3) { mat = gLight.spotShadowMatrix[3]; sp = gLight.spotShadowParams[3]; }
        const float4 lp = mul(float4(worldPos, 1.0f), mat);
        if (lp.w <= 1e-4f) return 1.0f;
        const float3 ndc = lp.xyz / lp.w;
        const float2 uv = float2(ndc.x * 0.5f + 0.5f, -ndc.y * 0.5f + 0.5f);
        if (uv.x <= 0.001f || uv.x >= 0.999f || uv.y <= 0.001f || uv.y >= 0.999f || ndc.z <= 0.0f || ndc.z >= 1.0f) {
            return 1.0f;
        }
        const float2 tileOrigin = float2(float(slot % 2), float(slot / 2)) * 0.5f;
        const float2 atlasUv = tileOrigin + uv * 0.5f;
        const float s = gSpotShadowMap.SampleCmpLevelZero(gShadowSampler, atlasUv, saturate(ndc.z - sp.x * 2.0f));
        return 1.0f - (1.0f - s) * sp.z;
    }
    if (light.shadowIndex == 4) {
        const float3 toFrag = worldPos - gLight.pointShadowPosAndFar.xyz;
        const float3 absV = abs(toFrag);
        const float maxAxis = max(absV.x, max(absV.y, absV.z));
        const float n = max(gLight.pointShadowParams.z, 0.02f);
        const float f = max(gLight.pointShadowPosAndFar.w, n + 0.1f);
        if (maxAxis <= n || maxAxis >= f) return 1.0f;
        const float ndcZ = (f / (f - n)) * (1.0f - n / maxAxis);
        const float s = gPointShadowMap.SampleCmpLevelZero(gShadowSampler, toFrag, saturate(ndcZ - gLight.pointShadowParams.x * 2.0f));
        return 1.0f - (1.0f - s) * gLight.pointShadowParams.w;
    }
    return 1.0f;
}

float SliceToDepth(float sliceT, float nearZ, float maxDist)
{
    return nearZ * pow(maxDist / nearZ, sliceT);
}

[numthreads(8, 8, 1)]
void main(uint3 tid : SV_DispatchThreadID)
{
    if (tid.x >= gGridInfo.x || tid.y >= gGridInfo.y || tid.z >= gGridInfo.z)
    {
        return;
    }

    const float nearZ = max(gCamUp.w, 0.1f);
    const float maxDist = max(gCamForward.w, nearZ + 1.0f);
    const float3 gridSize = float3(gGridInfo.xyz);
    const float2 uv = (float2(tid.xy) + 0.5f) / gridSize.xy;
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);

    // Deterministic per-froxel temporal jitter along the depth slice (smoothed by temporal reprojection)
    const uint frameMod = uint(gFogParams2.w) & 63u;
    const float jitterRaw = frac(52.9829189f * frac(dot(float2(tid.xy) + float2(float(tid.z) * 13.7f, float(frameMod) * 7.3f), float2(0.06711056f, 0.00583715f))));
    const float jitter = (gGridInfo.w != 0u) ? (jitterRaw - 0.5f) * 0.85f : 0.0f;

    const float sliceT = saturate((float(tid.z) + 0.5f + jitter) / gridSize.z);
    const float sampleZ = SliceToDepth(sliceT, nearZ, maxDist);

    const float3 viewRay = gCamRight.xyz * (ndc.x * gCamPos.w) + gCamUp.xyz * (ndc.y * gCamRight.w) + gCamForward.xyz;
    const float3 worldPos = gCamPos.xyz + viewRay * sampleZ;
    const float3 V = normalize(viewRay);

    // 1. Medium density & scattering albedo: global height fog + local Fog Volume boxes
    const float falloff = max(gFogParams.y, 0.0f);
    const float heightAbove = max(worldPos.y - gFogParams.x, 0.0f);
    const float globalDensity = max(gFogColorDensity.a, 0.0f) * exp(-falloff * heightAbove);
    float totalDensity = globalDensity;
    float3 scatterAlbedo = gFogColorDensity.rgb * globalDensity;

    const uint volumeCount = uint(gFogParams2.z);
    for (uint vIdx = 0u; vIdx < volumeCount; ++vIdx)
    {
        const FogVolumeGPU vol = gVolumes[vIdx];
        const float3 lp = mul(float4(worldPos, 1.0f), vol.invWorld).xyz;
        const float3 edgeDist = 0.5f - abs(lp);
        const float minEdge = min(edgeDist.x, min(edgeDist.y, edgeDist.z));
        if (minEdge > 0.0f)
        {
            const float fade = (vol.edgeFade > 1e-4f) ? saturate(minEdge / vol.edgeFade) : 1.0f;
            const float vd = max(vol.density, 0.0f) * fade;
            totalDensity += vd;
            scatterAlbedo += vol.color * vd;
        }
    }

    // 2. In-scattering: directional sun x shadow map + ambient + clustered local lights
    float3 inScatter = float3(0.0f, 0.0f, 0.0f);
    if (totalDensity > 1e-6f)
    {
        const float g = clamp(gFogParams.z, -0.85f, 0.85f);
        const float sunScatterStrength = max(gFogParams.w, 0.0f);
        const float localScatterStrength = max(gFogParams2.x, 0.0f);

        // Ambient fill so shadowed fog / Fog Volumes still produce visible atmospheric haze
        inScatter += gLight.ambientColor * gLight.ambientIntensity * 0.45f * scatterAlbedo;

        // Directional sun + cascade shadow map
        if (gLight.directionalLight.active != 0 && sunScatterStrength > 1e-4f)
        {
            const float3 sunDir = normalize(gLight.directionalLight.direction);
            const float shadow = SampleDirectionalShadow(worldPos, sampleZ);
            const float phase = HenyeyGreenstein(dot(V, -sunDir), g);
            inScatter += gLight.directionalLight.color.rgb * gLight.directionalLight.intensity * shadow * phase * sunScatterStrength * scatterAlbedo;
        }

        // Clustered point and spot lights
        if (localScatterStrength > 1e-4f)
        {
            const uint tileX = min(uint(uv.x * float(kClusterX)), kClusterX - 1u);
            const uint tileY = min(uint(uv.y * float(kClusterY)), kClusterY - 1u);
            const float cNear = max(gLight.clusterNear, 0.05f);
            const float cFar = max(gLight.clusterFar, cNear + 1.0f);
            const float cSliceT = saturate(log(max(sampleZ, cNear) / cNear) / log(cFar / cNear));
            const uint cSlice = min(uint(cSliceT * float(kClusterZ)), kClusterZ - 1u);
            const uint cluster = gClusters[(cSlice * kClusterY + tileY) * kClusterX + tileX];
            const uint firstLight = cluster & 0xFFFFFFu;
            const uint lightCount = min(cluster >> 24u, 16u);
            for (uint li = 0u; li < lightCount; ++li)
            {
                const LightGPU light = gLights[gClusterLights[firstLight + li]];
                const float3 toFroxel = worldPos - light.position;
                const float dist = length(toFroxel);
                if (dist >= light.radius) continue;
                const float3 lightDir = toFroxel / max(dist, 1e-4f);
                float atten = pow(saturate(-dist / max(0.001f, light.radius) + 1.0f), max(0.001f, light.decay));
                if (light.isSpot != 0)
                {
                    const float cosTheta = dot(lightDir, light.direction);
                    const float denom = max(0.001f, light.cosFalloffStart - light.cosAngle);
                    atten *= saturate((cosTheta - light.cosAngle) / denom);
                }
                if (atten <= 1e-4f) continue;
                const float lShadow = SampleLocalShadow(light, worldPos);
                const float phase = HenyeyGreenstein(dot(V, -lightDir), g);
                inScatter += light.color * light.intensity * atten * lShadow * phase * localScatterStrength * scatterAlbedo;
            }
        }
    }

    float4 current = float4(inScatter, totalDensity);

    // 3. Temporal reprojection using previous view-projection only (smooths jitter & shadow aliasing)
    if (gGridInfo.w != 0u && gFogParams2.y > 1e-3f)
    {
        const float centerT = (float(tid.z) + 0.5f) / gridSize.z;
        const float centerZ = SliceToDepth(centerT, nearZ, maxDist);
        const float3 worldCenter = gCamPos.xyz + viewRay * centerZ;
        const float4 prevClip = mul(float4(worldCenter, 1.0f), gPrevViewProj);
        if (prevClip.w > nearZ)
        {
            const float2 prevUv = float2(prevClip.x / prevClip.w * 0.5f + 0.5f, 0.5f - prevClip.y / prevClip.w * 0.5f);
            const float prevZ = dot(float4(worldCenter, 1.0f), gPrevViewDepthRow);
            const float prevW = log(max(prevZ, nearZ) / nearZ) / log(maxDist / nearZ);
            if (prevUv.x >= 0.0f && prevUv.x <= 1.0f && prevUv.y >= 0.0f && prevUv.y <= 1.0f && prevW >= 0.0f && prevW <= 1.0f)
            {
                const float4 hist = gPrevInject.SampleLevel(gLinearSampler, float3(prevUv, prevW), 0.0f);
                current = lerp(current, hist, saturate(gFogParams2.y));
            }
        }
    }

    gOutInject[tid] = current;
}
