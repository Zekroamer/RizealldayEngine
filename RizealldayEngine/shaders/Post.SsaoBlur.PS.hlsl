#include "Post.hlsli"

// 4 x 4 box over the half-resolution occlusion (the +0.5 centres the even-sized box on this pixel).
// Samples at another distance than this pixel are skipped so it does not bleed over edges. The distance is linear
// (gParams[0].zw = near, far): raw depth bunches everything far away near 1, so the sky would leak into far geometry.
float LinearDepth(float d)
{
    const float nearZ = gParams[0].z;
    const float farZ = gParams[0].w;
    return nearZ * farZ / max(farZ - d * (farZ - nearZ), 1e-6f);
}

float4 main(PostVSOutput input) : SV_TARGET
{
    const float center = LinearDepth(gDepth.SampleLevel(gPointSampler, input.uv, 0.0f));
    const float tolerance = center * 0.05f; // 5 % of the distance: the same edge rule near and far
    float sum = 0.0f;
    float weight = 0.0f;
    for (int y = -2; y < 2; ++y)
    {
        for (int x = -2; x < 2; ++x)
        {
            const float2 uv = input.uv + (float2(x, y) + 0.5f) * gTexelSize;
            const float difference = abs(LinearDepth(gDepth.SampleLevel(gPointSampler, uv, 0.0f)) - center);
            if (difference < tolerance)
            {
                sum += gScene.SampleLevel(gPointSampler, uv, 0.0f).r;
                weight += 1.0f;
            }
        }
    }
    const float ao = weight > 0.0f ? sum / weight : 1.0f;
    return float4(ao, ao, ao, 1.0f);
}
