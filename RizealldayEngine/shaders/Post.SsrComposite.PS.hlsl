#include "Post.hlsli"
#include "SceneGbuffer.hlsli"

// Screen-Space Reflections pass 2 (full resolution): composites premultiplied half-res SSR onto
// surfaces marked with kMaterialFlagReceivesSsr and roughness below ssrRoughnessCutoff.
// Missing rays (alpha 0) leave the scene's environment-probe reflection untouched.
// gScene (t0) = HDR colour, t4 = half-res SSR (premultiplied RGB, confidence A).
// gParams[1] = maxDistance, thickness, roughnessCutoff, intensity

Texture2D<float4> gSsr : register(t4);

float4 main(PostVSOutput input) : SV_TARGET
{
    const float3 baseColor = gScene.SampleLevel(gPointSampler, input.uv, 0.0f).rgb;
    const float4 nTex = gViewNormals.SampleLevel(gPointSampler, input.uv, 0.0f);
    if (!SceneNormalHasSurface(nTex)) {
        return float4(baseColor, 1.0f);
    }
    if ((SceneMaterialFlags(nTex) & kMaterialFlagReceivesSsr) == 0u) {
        return float4(baseColor, 1.0f);
    }

    const float roughness = nTex.b;
    const float roughnessCutoff = max(gParams[1].z, 0.01f);
    if (roughness >= roughnessCutoff) {
        return float4(baseColor, 1.0f);
    }

    const float4 ssr = gSsr.SampleLevel(gLinearSampler, input.uv, 0.0f);
    if (ssr.a <= 1e-4f) {
        return float4(baseColor, 1.0f);
    }

    const float3 reflColor = ssr.rgb / ssr.a;
    const float roughFade = 1.0f - smoothstep(roughnessCutoff * 0.50f, roughnessCutoff, roughness);
    const float blend = saturate(ssr.a * max(gParams[1].w, 0.0f) * roughFade);
    return float4(lerp(baseColor, reflColor, blend), 1.0f);
}
