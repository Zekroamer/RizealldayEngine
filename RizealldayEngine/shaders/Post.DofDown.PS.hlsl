#include "Post.hlsli"

// Depth of Field pass 1: half-resolution HDR colour + signed CoC (pixels at 1080p, negative = near, positive = far).
// gParams[0] = tanHalfFovX, tanHalfFovY, near, far
// gParams[1] = focusDistance, focusRange, nearBlur, farBlur

float DofLinearDepth(float rawDepth)
{
    const float nearZ = max(gParams[0].z, 1e-4f);
    const float farZ = max(gParams[0].w, nearZ + 1e-4f);
    return nearZ * farZ / max(farZ - rawDepth * (farZ - nearZ), 1e-6f);
}

float ComputeSignedCoC(float linearDepth)
{
    const float safeFocus = max(gParams[1].x, 0.05f);
    const float halfRange = max(gParams[1].y, 0.0f) * 0.5f;
    const float delta = linearDepth - safeFocus;
    const float absDelta = abs(delta);
    if (absDelta <= halfRange) {
        return 0.0f;
    }
    const float excess = absDelta - halfRange;
    const float span = max(safeFocus * 0.5f, 1.0f);
    const float t = saturate(excess / span);
    return (delta < 0.0f) ? (-t * max(gParams[1].z, 0.0f)) : (t * max(gParams[1].w, 0.0f));
}

float4 main(PostVSOutput input) : SV_TARGET
{
    const float2 halfTexel = gTexelSize * 0.5f;
    const float2 offsets[4] = {
        float2(-halfTexel.x, -halfTexel.y),
        float2( halfTexel.x, -halfTexel.y),
        float2(-halfTexel.x,  halfTexel.y),
        float2( halfTexel.x,  halfTexel.y)
    };

    float3 sumColor = float3(0.0f, 0.0f, 0.0f);
    float3 nearColor = float3(0.0f, 0.0f, 0.0f);
    float nearWeight = 0.0f;
    float minCoc = 1e6f;
    float3 farColor = float3(0.0f, 0.0f, 0.0f);
    float farCocSum = 0.0f;
    float farWeight = 0.0f;

    [unroll]
    for (int i = 0; i < 4; ++i) {
        const float2 uv = saturate(input.uv + offsets[i]);
        const float3 c = gScene.SampleLevel(gPointSampler, uv, 0.0f).rgb;
        const float z = DofLinearDepth(gDepth.SampleLevel(gPointSampler, uv, 0.0f));
        const float coc = ComputeSignedCoC(z);
        sumColor += c;
        minCoc = min(minCoc, coc);
        if (coc < -0.25f) {
            nearColor += c;
            nearWeight += 1.0f;
        } else if (coc > 0.25f) {
            const float fw = smoothstep(0.25f, 1.5f, coc);
            farColor += c * fw;
            farCocSum += coc * fw;
            farWeight += fw;
        }
    }

    // Preserve near foreground edges so thin near silhouettes bleed smoothly over the in-focus background
    if (nearWeight > 0.0f) {
        return float4(nearColor / nearWeight, minCoc);
    }
    // Never mix in-focus silhouette colours into the far bokeh buffer (prevents haloing around sharp edges)
    if (farWeight > 0.0f) {
        return float4(farColor / farWeight, farCocSum / farWeight);
    }
    return float4(sumColor * 0.25f, 0.0f);
}
