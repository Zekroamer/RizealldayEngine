#include "Post.hlsli"
#include "SceneGbuffer.hlsli"

// Screen-Space Reflections pass 1 (half resolution): 28-step view-space linear raymarch + 4-step binary refinement.
// Outputs premultiplied RGB reflection + confidence in alpha (0 = miss -> falls back to environment probe).
// gScene (t0) = HDR colour, gDepth (t2) = scene depth, gViewNormals (t0, space1) = octahedral normal + roughness + flags.
// gParams[0] = tanHalfFovX, tanHalfFovY, near, far
// gParams[1] = maxDistance, thickness, roughnessCutoff, intensity

static const int kLinearSteps = 28;
static const int kBinarySteps = 4;

float SsrLinearDepth(float rawDepth)
{
    const float nearZ = max(gParams[0].z, 1e-4f);
    const float farZ = max(gParams[0].w, nearZ + 1e-4f);
    return nearZ * farZ / max(farZ - rawDepth * (farZ - nearZ), 1e-6f);
}

float3 SsrViewPosition(float2 uv, float linearZ)
{
    return float3((uv.x * 2.0f - 1.0f) * gParams[0].x * linearZ, (1.0f - uv.y * 2.0f) * gParams[0].y * linearZ, linearZ);
}

float2 SsrProjectToUv(float3 viewPos)
{
    const float invZ = 1.0f / max(viewPos.z, 1e-4f);
    const float u = (viewPos.x * invZ / max(gParams[0].x, 1e-4f)) * 0.5f + 0.5f;
    const float v = 0.5f - (viewPos.y * invZ / max(gParams[0].y, 1e-4f)) * 0.5f;
    return float2(u, v);
}

float4 main(PostVSOutput input) : SV_TARGET
{
    const float rawDepth = gDepth.SampleLevel(gPointSampler, input.uv, 0.0f);
    if (rawDepth >= 0.99999f) {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    const float4 nTex = gViewNormals.SampleLevel(gPointSampler, input.uv, 0.0f);
    if (!SceneNormalHasSurface(nTex)) {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    if ((SceneMaterialFlags(nTex) & kMaterialFlagReceivesSsr) == 0u) {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    const float roughness = nTex.b;
    const float roughnessCutoff = max(gParams[1].z, 0.01f);
    if (roughness >= roughnessCutoff) {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    const float maxDistance = max(gParams[1].x, 0.5f);
    const float thickness = max(gParams[1].y, 0.02f);
    const float nearZ = max(gParams[0].z, 1e-4f);

    const float z = SsrLinearDepth(rawDepth);
    const float3 P = SsrViewPosition(input.uv, z);
    // SceneGbuffer view-space normal has +Z toward camera; SsrViewPosition has +Z forward away from camera -> negate Z
    const float3 vn = DecodeOctahedral(nTex.rg);
    const float3 N = normalize(float3(vn.x, vn.y, -vn.z));
    const float3 V = normalize(P);
    const float3 R = reflect(V, N);

    // Rays heading steeply behind the camera cannot intersect on-screen geometry
    const float backRayFade = smoothstep(-0.85f, -0.15f, R.z);
    if (backRayFade <= 1e-4f) {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    // Interleaved gradient noise jitters the first step to avoid marching bands
    const float jitter = frac(52.9829189f * frac(dot(input.position.xy, float2(0.06711056f, 0.00583715f))));
    const float stepLen = maxDistance / float(kLinearSteps);
    const float3 rayOrigin = P + N * (0.02f + z * 0.003f);

    bool hit = false;
    float prevDist = 0.0f;
    float hitDist = 0.0f;
    float2 hitUv = input.uv;

    [loop]
    for (int i = 0; i < kLinearSteps; ++i) {
        const float dist = (float(i) + 0.25f + 0.75f * jitter) * stepLen;
        const float3 rayPos = rayOrigin + R * dist;
        if (rayPos.z <= nearZ) {
            break;
        }
        const float2 uv = SsrProjectToUv(rayPos);
        if (any(uv < 0.0f) || any(uv > 1.0f)) {
            break;
        }
        const float sampleRawD = gDepth.SampleLevel(gPointSampler, uv, 0.0f);
        if (sampleRawD < 0.99999f) {
            const float sampleZ = SsrLinearDepth(sampleRawD);
            const float depthDiff = rayPos.z - sampleZ;
            const float adaptiveThick = thickness * (1.0f + dist * 0.06f);
            if (depthDiff > 0.0f && depthDiff < adaptiveThick) {
                hit = true;
                hitDist = dist;
                hitUv = uv;
                break;
            }
        }
        prevDist = dist;
    }

    if (!hit) {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    // Binary refinement between prevDist and hitDist to tighten the contact point
    float lo = prevDist;
    float hi = hitDist;
    [unroll]
    for (int b = 0; b < kBinarySteps; ++b) {
        const float mid = 0.5f * (lo + hi);
        const float3 midPos = rayOrigin + R * mid;
        if (midPos.z <= nearZ) {
            hi = mid;
            continue;
        }
        const float2 uv = SsrProjectToUv(midPos);
        if (any(uv < 0.0f) || any(uv > 1.0f)) {
            hi = mid;
            continue;
        }
        const float sampleRawD = gDepth.SampleLevel(gPointSampler, uv, 0.0f);
        const float sampleZ = SsrLinearDepth(sampleRawD);
        if (sampleRawD < 0.99999f && midPos.z >= sampleZ) {
            hi = mid;
            hitUv = uv;
            hitDist = mid;
        } else {
            lo = mid;
        }
    }

    // Fade back-facing hits so reflections do not pull colours from the back side of thin walls
    float facingFade = 1.0f;
    const float4 hitNTex = gViewNormals.SampleLevel(gPointSampler, hitUv, 0.0f);
    if (SceneNormalHasSurface(hitNTex)) {
        const float3 hvn = DecodeOctahedral(hitNTex.rg);
        const float3 hitN = normalize(float3(hvn.x, hvn.y, -hvn.z));
        facingFade = smoothstep(-0.35f, 0.10f, -dot(R, hitN));
    }

    const float edgeDist = min(min(hitUv.x, 1.0f - hitUv.x), min(hitUv.y, 1.0f - hitUv.y));
    const float edgeFade = smoothstep(0.0f, 0.08f, edgeDist);
    const float distFade = 1.0f - smoothstep(maxDistance * 0.70f, maxDistance, hitDist);
    const float roughFade = 1.0f - smoothstep(roughnessCutoff * 0.50f, roughnessCutoff, roughness);
    const float NdotV = saturate(dot(N, -V));
    const float fresnel = lerp(0.65f, 1.0f, pow(1.0f - NdotV, 3.0f));

    const float confidence = saturate(edgeFade * distFade * roughFade * facingFade * backRayFade * fresnel);
    if (confidence <= 1e-4f) {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    const float3 hitColor = gScene.SampleLevel(gLinearSampler, hitUv, 0.0f).rgb;
    return float4(hitColor * confidence, confidence);
}
