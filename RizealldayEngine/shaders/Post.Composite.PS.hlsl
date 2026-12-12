#include "Post.hlsli"
#include "SceneGbuffer.hlsli"

Texture2D<float4> gDiffusion : register(t4);
Texture3D<float4> gAerialPerspective : register(t5);
Texture3D<float4> gVolumetricFog : register(t6);
StructuredBuffer<float> gAdaptedExposure : register(t9);

// ACES filmic curve (Narkowicz fit)
float3 Aces(float3 c)
{
    c *= 0.6f; // the fit expects this scale; without it the picture looks washed out
    return saturate((c * (2.51f * c + 0.03f)) / (c * (2.43f * c + 0.59f) + 0.14f));
}

// gParams: [0] color, density  [1] height, falloff, camera height  [2] height component of the view ray's x, y, z  [3] tanHalfFovX, tanHalfFovY, near, far
float3 ApplyFog(float3 color, float2 uv)
{
    const float d = gDepth.SampleLevel(gPointSampler, uv, 0.0f);
    const float nearZ = gParams[3].z;
    const float farZ = gParams[3].w;
    const float z = nearZ * farZ / (farZ - d * (farZ - nearZ)); // the sky counts as the far plane
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float rayLength = length(float3(ndc * gParams[3].xy, 1.0f)); // per unit of view depth
    const float climb = dot(float3(ndc, 1.0f), gParams[2].xyz) * z; // height gained from the camera to the point

    const float falloff = gParams[1].y;
    float optical = gParams[0].w * rayLength * z;
    if (falloff > 0.0f) {
        // Density falls exponentially with height: the integral along the ray has a closed form
        optical *= exp(-falloff * (gParams[1].z - gParams[1].x));
        const float exponent = falloff * climb;
        optical *= abs(exponent) > 0.001f ? (1.0f - exp(-exponent)) / exponent : 1.0f;
    }
    return lerp(gParams[0].rgb, color, exp(-optical));
}

float3 ApplyAerialPerspective(float3 color, float2 uv)
{
    const float d = gDepth.SampleLevel(gPointSampler, uv, 0.0f);
    if (d >= 0.99999f) return color; // skybox already renders full atmospheric scattering
    const float nearZ = max(gParams[3].z, 0.001f);
    const float farZ = max(gParams[3].w, nearZ + 0.001f);
    const float z = nearZ * farZ / max(farZ - d * (farZ - nearZ), 1e-6f);
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float dist = z * length(float3(ndc * gParams[3].xy, 1.0f));
    const float maxDist = max(gParams[4].z, 1.0f);
    const float slice = sqrt(saturate(dist / maxDist));
    const float4 ap = gAerialPerspective.SampleLevel(gLinearSampler, float3(uv, slice), 0.0f);
    return color * ap.a + ap.rgb;
}

float3 ApplyVolumetricFog(float3 color, float2 uv)
{
    const float d = gDepth.SampleLevel(gPointSampler, uv, 0.0f);
    const float nearZ = max(gParams[3].z, 0.001f);
    const float farZ = max(gParams[3].w, nearZ + 0.001f);
    const float volNear = max(gParams[5].x, 0.1f);
    const float volFar = max(gParams[4].w, volNear + 1.0f);
    const float z = (d >= 0.99999f)
        ? volFar
        : (nearZ * farZ / max(farZ - d * (farZ - nearZ), 1e-6f));
    const float sliceT = saturate(log(max(z, volNear) / volNear) / log(volFar / volNear));
    const float4 vf = gVolumetricFog.SampleLevel(gLinearSampler, float3(uv, sliceT), 0.0f);
    return color * vf.a + vf.rgb;
}

float4 main(PostVSOutput input) : SV_TARGET
{
    const uint debugMode = (gFlags >> 5) & 7u;
    if (debugMode != 0u) {
        if (debugMode == 1u) { // Albedo
            const float4 nTex = gViewNormals.SampleLevel(gPointSampler, input.uv, 0.0f);
            if (!SceneNormalHasSurface(nTex)) return float4(0.05f, 0.05f, 0.05f, 1.0f);
            return float4(saturate(gScene.SampleLevel(gPointSampler, input.uv, 0.0f).rgb), 1.0f);
        }
        if (debugMode == 2u) { // Normals (view-space octahedral)
            const float4 nTex = gViewNormals.SampleLevel(gPointSampler, input.uv, 0.0f);
            if (!SceneNormalHasSurface(nTex)) return float4(0.0f, 0.0f, 0.0f, 1.0f);
            const float3 vn = DecodeOctahedral(nTex.rg);
            return float4(saturate(vn * 0.5f + 0.5f), 1.0f);
        }
        if (debugMode == 3u) { // Roughness
            const float4 nTex = gViewNormals.SampleLevel(gPointSampler, input.uv, 0.0f);
            if (!SceneNormalHasSurface(nTex)) return float4(0.0f, 0.0f, 0.0f, 1.0f);
            return float4(nTex.bbb, 1.0f);
        }
        if (debugMode == 4u) { // Depth
            const float d = gDepth.SampleLevel(gPointSampler, input.uv, 0.0f);
            if (d >= 0.99999f) return float4(0.0f, 0.0f, 0.0f, 1.0f);
            const float nearZ = max(gParams[3].z, 0.001f);
            const float farZ = max(gParams[3].w, nearZ + 0.001f);
            const float z = nearZ * farZ / max(farZ - d * (farZ - nearZ), 1e-6f);
            const float v = 1.0f - saturate(log2(1.0f + max(z - nearZ, 0.0f)) / log2(1.0f + max(farZ - nearZ, 0.001f)));
            return float4(v, v, v, 1.0f);
        }
        if (debugMode == 5u) { // Ambient
            const float3 amb = gViewAmbient.SampleLevel(gPointSampler, input.uv, 0.0f).rgb;
            return float4(saturate(amb), 1.0f);
        }
        if (debugMode == 6u) { // Unlit
            return float4(saturate(gScene.SampleLevel(gPointSampler, input.uv, 0.0f).rgb), 1.0f);
        }
    }

    float3 color = gScene.Sample(gLinearSampler, input.uv).rgb;
    if ((gFlags & 1) == 0) {
        if (gFlags & 2048u) {
            color = ApplyAerialPerspective(color, input.uv);
        }
        return float4(saturate(color), 1.0f); // the sRGB render target encodes it, like rendering directly into it
    }

    if (gFlags & 8) {
        const float ao = gOcclusion.Sample(gLinearSampler, input.uv);
        if (gFlags & 1024u) {
            const float3 amb = gViewAmbient.Sample(gLinearSampler, input.uv).rgb;
            color = max(color - amb * (1.0f - ao), 0.0f);
        } else {
            color *= ao;
        }
    }
    if (gFlags & 2048u) {
        color = ApplyAerialPerspective(color, input.uv);
    } else if (gFlags & 16) {
        color = ApplyFog(color, input.uv);
    }
    if (gFlags & 4096u) {
        color = ApplyVolumetricFog(color, input.uv);
    }
    if (gFlags & 4) {
        color += gBloom.Sample(gLinearSampler, input.uv).rgb * gBloomIntensity;
    }
    float exposure = gExposure;
    if (gFlags & 256u) {
        exposure *= gAdaptedExposure[0];
    }
    color *= exposure;
    if (gFlags & 2) {
        color = Aces(color);
    }
    if (gFlags & 512u) {
        // Soft anime diffusion: gDiffusion (t4) = half-res diffusion pyramid, gParams[4].x = intensity, gParams[4].y = 1 / levels.
        float3 d = gDiffusion.Sample(gLinearSampler, input.uv).rgb * gParams[4].y * exposure;
        d = (gFlags & 2) ? Aces(d) : saturate(d);
        d *= gParams[4].x;
        color = saturate(color + d / (1.0f + max(color, 0.0f)));
    }

    color *= gTint;
    const float luma = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
    color = lerp(luma.xxx, color, gSaturation);
    color = pow(max(color, 0.0f) / 0.18f, gContrast) * 0.18f;

    const float2 centered = input.uv - 0.5f;
    color *= 1.0f - gVignette * smoothstep(0.2f, 0.75f, length(centered));
    if (input.uv.y < gLetterbox || input.uv.y > 1.0f - gLetterbox) {
        color = 0.0f;
    }
    return float4(saturate(color), 1.0f);
}
