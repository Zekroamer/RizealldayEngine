#include "Post.hlsli"

// Depth of Field pass 3: full-resolution HDR composite of sharp scene + far bokeh + near bokeh bleed.
// gScene (t0) = full-res sharp HDR, gDepth (t2) = full-res depth
// t4 = dofNear (rgb = near bokeh, a = near coverage), t5 = dofFar (rgb = far bokeh, a = far coverage)
// gParams[0] = tanHalfFovX, tanHalfFovY, near, far
// gParams[1] = focusDistance, focusRange, nearBlur, farBlur

Texture2D<float4> gDofNear : register(t4);
Texture2D<float4> gDofFar : register(t5);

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
    const float3 sharp = gScene.SampleLevel(gPointSampler, input.uv, 0.0f).rgb;
    const float z = DofLinearDepth(gDepth.SampleLevel(gPointSampler, input.uv, 0.0f));
    const float coc = ComputeSignedCoC(z);

    const float4 farSample = gDofFar.SampleLevel(gLinearSampler, input.uv, 0.0f);
    const float4 nearSample = gDofNear.SampleLevel(gLinearSampler, input.uv, 0.0f);

    // Far blur applies strictly where the full-res pixel itself is behind the focus band (un-premultiply farSample)
    const float farBlend = smoothstep(0.5f, 2.0f, max(coc, 0.0f));
    const float3 farRgb = (farSample.a > 1e-4f) ? (farSample.rgb / farSample.a) : sharp;
    float3 color = lerp(sharp, farRgb, farBlend * saturate(farSample.a * 2.0f));

    // Near bokeh bleeds over the sharp background edge regardless of background CoC (premultiplied over)
    const float nearAlpha = saturate(nearSample.a);
    color = color * (1.0f - nearAlpha) + nearSample.rgb;

    return float4(color, 1.0f);
}
