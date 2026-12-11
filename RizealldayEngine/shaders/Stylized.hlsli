// Shared stylized anime shading formulas used by both Object3d.PS.hlsl (Stylized Material, lightingType 7)
// and Mesh Material Graph stylized nodes (Ticket 10). Single source of truth for Tickets 06-10.

float32_t3 StylizedRamp3Tone(
    float32_t ndotl,
    float32_t3 shadowTint, float32_t3 midTint, float32_t3 litTint,
    float32_t shadowToMid, float32_t midToLit, float32_t softness)
{
    const float32_t soft = max(softness, 1e-4f);
    const float32_t tMid = smoothstep(shadowToMid - soft, shadowToMid + soft, ndotl);
    const float32_t tLit = smoothstep(midToLit - soft, midToLit + soft, ndotl);
    return lerp(lerp(shadowTint, midTint, tMid), litTint, tLit);
}

// Projects `keyL` onto the head's horizontal plane (orthogonal to up = cross(forward, right)).
// Returns false if the head basis is degenerate; otherwise outputs `mirrorU` (side < 0) and `threshold` in [0, 1].
bool StylizedFaceSdfEvaluate(
    float32_t3 keyL, float32_t3 headRight, float32_t3 headForward, bool isFrontFace, float32_t sdfBias,
    out bool mirrorU, out float32_t threshold)
{
    mirrorU = false;
    threshold = 0.5f;
    if (dot(headRight, headRight) <= 1e-6f || dot(headForward, headForward) <= 1e-6f)
    {
        return false;
    }
    const float32_t3 hr = isFrontFace ? headRight : -headRight;
    const float32_t3 hf = isFrontFace ? headForward : -headForward;
    const float32_t3 headUpRaw = cross(hf, hr);
    if (dot(headUpRaw, headUpRaw) <= 1e-6f)
    {
        return false;
    }
    const float32_t3 headUp = normalize(headUpRaw);
    const float32_t3 lHorizRaw = keyL - headUp * dot(keyL, headUp);
    const float32_t lHorizLenSq = dot(lHorizRaw, lHorizRaw);
    const float32_t3 lHoriz = lHorizLenSq > 1e-8f ? lHorizRaw * rsqrt(lHorizLenSq) : float32_t3(0.0f, 0.0f, 0.0f);
    const float32_t side = dot(lHoriz, hr);
    const float32_t front = dot(lHoriz, hf);
    mirrorU = (side < 0.0f);
    threshold = saturate(0.5f + sdfBias - front * 0.5f);
    return true;
}

float32_t StylizedFaceSdfLit(float32_t sdfSample, float32_t threshold, float32_t sdfSoftness)
{
    const float32_t soft = max(sdfSoftness, 1e-4f);
    return smoothstep(threshold - soft, threshold + soft, sdfSample);
}

// Shifted Kajiya-Kay hair specular lobe (matches StylizedMath::KajiyaKayLobe).
// Peaks at the half-angle condition T.(L + V) == 0; returns 0 (never NaN) on degenerate tangents.
float32_t StylizedKajiyaKayLobe(float32_t3 strandT, float32_t3 N, float32_t3 L, float32_t3 V, float32_t shift, float32_t exponent)
{
    const float32_t tLenSq = dot(strandT, strandT);
    if (tLenSq <= 1e-8f)
    {
        return 0.0f;
    }
    const float32_t3 shifted = strandT * rsqrt(tLenSq) + N * shift;
    const float32_t lenSq = dot(shifted, shifted);
    if (lenSq <= 1e-8f)
    {
        return 0.0f;
    }
    const float32_t3 T = shifted * rsqrt(lenSq);
    const float32_t tDotL = clamp(dot(T, L), -1.0f, 1.0f);
    const float32_t tDotV = clamp(dot(T, V), -1.0f, 1.0f);
    const float32_t sinTL = sqrt(saturate(1.0f - tDotL * tDotL));
    const float32_t sinTV = sqrt(saturate(1.0f - tDotV * tDotV));
    const float32_t base = saturate(sinTL * sinTV - tDotL * tDotV);
    return pow(base, max(exponent, 1.0f));
}

// View-space spherical MatCap UV from a world-space normal (top of image = +viewY).
float32_t2 StylizedMatCapUv(float32_t3 worldN, float32_t4x4 viewMatrix)
{
    const float32_t3 viewNRaw = mul(worldN, (float32_t3x3)viewMatrix);
    const float32_t lenSq = dot(viewNRaw, viewNRaw);
    const float32_t3 viewN = lenSq > 1e-6f ? viewNRaw * rsqrt(lenSq) : float32_t3(0.0f, 0.0f, -1.0f);
    return float32_t2(viewN.x * 0.5f + 0.5f, 0.5f - viewN.y * 0.5f);
}
