#include "Post.hlsli"

// Depth of Field pass 2: half-resolution 20-tap golden-angle rotated bokeh disc gather.
// gScene (t0) = dofHalf (rgb = half-res HDR, a = signed CoC in 1080p pixels).
// gParams[1] = focusDistance, focusRange, nearBlur, farBlur
// gParams[2] = fieldMode (0 = near field, 1 = far field), resolutionScale (viewHeight / 1080), unused, unused

static const int kTapCount = 20;
static const float kGoldenAngle = 2.39996323f;

float4 main(PostVSOutput input) : SV_TARGET
{
    const float4 center = gScene.SampleLevel(gPointSampler, input.uv, 0.0f);
    const bool isFar = gParams[2].x > 0.5f;
    const float resScale = max(gParams[2].y, 0.1f);
    const float nearMax = max(gParams[1].z, 0.0f);
    const float farMax = max(gParams[1].w, 0.0f);

    // Per-pixel disc rotation hides low-tap rings while staying temporally stable
    const float rot = frac(52.9829189f * frac(dot(input.position.xy, float2(0.06711056f, 0.00583715f)))) * 6.2831853f;

    if (!isFar) {
        // Near field: scatter-as-gather so near foreground bleeds over in-focus background edges
        if (nearMax <= 0.1f) {
            return float4(0.0f, 0.0f, 0.0f, 0.0f);
        }
        const float maxRadiusHalfPx = nearMax * resScale * 0.5f;
        float3 nearSum = float3(0.0f, 0.0f, 0.0f);
        float weightSum = 0.0f;
        float coverage = 0.0f;

        // Include center pixel if it is in the near field
        const float centerNear = max(-center.a, 0.0f);
        if (centerNear > 0.25f) {
            const float w = saturate(centerNear / max(nearMax, 0.001f));
            nearSum += center.rgb * w;
            weightSum += w;
            coverage += w;
        }

        [unroll]
        for (int i = 0; i < kTapCount; ++i) {
            const float rNorm = sqrt((float(i) + 0.5f) / float(kTapCount));
            const float angle = float(i) * kGoldenAngle + rot;
            const float2 dir = float2(cos(angle), sin(angle));
            const float2 offsetPx = dir * (rNorm * maxRadiusHalfPx);
            const float2 uv = saturate(input.uv + offsetPx * gTexelSize);
            const float4 tap = gScene.SampleLevel(gLinearSampler, uv, 0.0f);
            const float tapNear = max(-tap.a, 0.0f);
            const float tapDist1080 = rNorm * nearMax;
            // Tap contributes only if its own near CoC disc reaches the centre pixel
            const float reach = saturate((tapNear - tapDist1080 + 1.0f) * 0.75f);
            if (tapNear > 0.25f && reach > 0.0f) {
                nearSum += tap.rgb * reach;
                weightSum += reach;
                coverage += reach;
            }
        }

        if (weightSum <= 1e-4f) {
            return float4(0.0f, 0.0f, 0.0f, 0.0f);
        }
        // Smooth coverage ramps to full near opacity when a solid near surface covers the disc (premultiplied RGB)
        const float alpha = saturate(coverage / (float(kTapCount) * 0.35f));
        return float4((nearSum / weightSum) * alpha, alpha);
    }

    // Far field: gather ONLY from far pixels (premultiplied RGB so bilinear upsampling never bleeds in-focus colour into far sky)
    const float centerFar = max(center.a, 0.0f);
    if (farMax <= 0.1f || centerFar <= 0.25f) {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    const float radiusHalfPx = centerFar * resScale * 0.5f;
    float3 farSum = center.rgb;
    float weightSum = 1.0f;

    [unroll]
    for (int i = 0; i < kTapCount; ++i) {
        const float rNorm = sqrt((float(i) + 0.5f) / float(kTapCount));
        const float angle = float(i) * kGoldenAngle + rot;
        const float2 offsetPx = float2(cos(angle), sin(angle)) * (rNorm * radiusHalfPx);
        const float2 uv = saturate(input.uv + offsetPx * gTexelSize);
        const float4 tap = gScene.SampleLevel(gPointSampler, uv, 0.0f);
        const float tapFar = max(tap.a, 0.0f);
        // Reject in-focus and near pixels so sharp foreground silhouettes never bleed into far blur
        const float w = smoothstep(0.25f, 1.5f, tapFar) * saturate(tapFar / max(centerFar, 0.5f));
        farSum += tap.rgb * w;
        weightSum += w;
    }

    const float farAlpha = smoothstep(0.5f, 2.0f, centerFar);
    return float4((farSum / weightSum) * farAlpha, farAlpha);
}
