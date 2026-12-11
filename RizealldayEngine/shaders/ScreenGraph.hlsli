// Screen graph helpers (Effect graphs, Screen domain). Included after Post.hlsli: reads gScene / gDepth with
// gLinearSampler / gPointSampler and gTexelSize. Every function returns plain values; the graph mixes them.
#include "SceneGbuffer.hlsli"

float3 ScreenSceneColor(float2 uv)
{
    return gScene.SampleLevel(gLinearSampler, uv, 0).rgb;
}

// Red and blue taken a little apart from the centre outwards (lens fringes, hits, glitches)
float3 ScreenChromaticAberration(float2 uv, float amount, float2 center)
{
    const float2 offset = (uv - center) * amount;
    return float3(ScreenSceneColor(uv + offset).r, ScreenSceneColor(uv).g, ScreenSceneColor(uv - offset).b);
}

// Samples towards the centre: speed lines, dashes, explosions
float3 ScreenRadialBlur(float2 uv, float2 center, float strength)
{
    float3 sum = 0.0;
    [unroll] for (int i = 0; i < 12; ++i) {
        const float t = i / 11.0;
        sum += ScreenSceneColor(lerp(uv, center, t * strength));
    }
    return sum / 12.0;
}

// 3x3 box blur, `radius` in pixels
float3 ScreenBlur(float2 uv, float radius)
{
    float3 sum = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y) {
        [unroll] for (int x = -1; x <= 1; ++x) {
            sum += ScreenSceneColor(uv + float2(x, y) * gTexelSize * radius);
        }
    }
    return sum / 9.0;
}

// The UV snapped to blocks: `pixels` blocks across the screen width (square blocks)
float2 ScreenPixelate(float2 uv, float pixels)
{
    const float aspect = gTexelSize.y / max(gTexelSize.x, 1e-6);
    const float2 cells = float2(max(pixels, 1.0), max(pixels * aspect, 1.0));
    return (floor(uv * cells) + 0.5) / cells;
}

// Sideways waves that move over time (underwater, heat haze)
float2 ScreenWave(float2 uv, float amplitude, float frequency, float speed, float time)
{
    return uv + float2(sin(uv.y * frequency + time * speed), cos(uv.x * frequency + time * speed)) * amplitude;
}

// 1 in the middle, falling to 0 towards the corners
float ScreenVignetteMask(float2 uv, float radius, float softness)
{
    const float d = length((uv - 0.5) * float2(1.0, gTexelSize.x / max(gTexelSize.y, 1e-6))) * 1.4142;
    return 1.0 - smoothstep(radius - softness, radius, d);
}

// 1 where the depth jumps (outlines around objects), Sobel over the depth buffer
float ScreenDepthEdge(float2 uv, float thickness, float threshold)
{
    const float2 o = gTexelSize * max(thickness, 0.0);
    float d[9];
    [unroll] for (int i = 0; i < 9; ++i) {
        d[i] = gDepth.SampleLevel(gPointSampler, uv + float2((i % 3) - 1, (i / 3) - 1) * o, 0);
    }
    const float gx = (d[2] + 2.0 * d[5] + d[8]) - (d[0] + 2.0 * d[3] + d[6]);
    const float gy = (d[6] + 2.0 * d[7] + d[8]) - (d[0] + 2.0 * d[1] + d[2]);
    return step(max(threshold, 1e-6), sqrt(gx * gx + gy * gy));
}

// 1 between the lines, 1 - strength on them (old monitors), the lines roll slowly
float ScreenScanlines(float2 uv, float lines, float strength, float time)
{
    const float wave = 0.5 + 0.5 * sin((uv.y * lines + time * 2.0) * 6.2831853);
    return 1.0 - saturate(strength) * wave;
}

float3 ScreenHueShift(float3 color, float turns)
{
    const float angle = turns * 6.2831853;
    const float3 k = float3(0.57735, 0.57735, 0.57735);
    const float c = cos(angle);
    return color * c + cross(k, color) * sin(angle) + k * dot(k, color) * (1.0 - c);
}

// Brightness (added), contrast and saturation (1 = as it is), hue (turns), posterize (0 = off, else steps)
float3 ScreenColorAdjust(float3 color, float brightness, float contrast, float saturation, float hue, float posterize)
{
    color = color + brightness;
    color = (color - 0.5) * contrast + 0.5;
    const float grey = dot(color, float3(0.2126, 0.7152, 0.0722));
    color = lerp(grey.xxx, color, saturation);
    color = ScreenHueShift(color, hue);
    if (posterize >= 1.0) color = floor(color * posterize + 0.5) / posterize;
    return max(color, 0.0);
}

// Linear depth in world units from raw NDC depth [0, 1]
float ScreenLinearizeDepth(float rawDepth)
{
    const float nearZ = max(gCameraForward.w, 1e-4f);
    const float farZ = max(gSunDirection.w, nearZ + 1e-4f);
    if (gCameraPos.w > 0.5f)
    {
        return lerp(nearZ, farZ, rawDepth);
    }
    return nearZ * farZ / max(farZ - rawDepth * (farZ - nearZ), 1e-6f);
}

float ScreenLinearDepth(float2 uv)
{
    return ScreenLinearizeDepth(gDepth.SampleLevel(gPointSampler, uv, 0.0f));
}

// Reconstructs world-space position from screen UV and raw depth using the inverse view-projection matrix
float3 ScreenWorldPosition(float2 uv, float rawDepth)
{
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 worldH = mul(float4(ndc.x, ndc.y, rawDepth, 1.0f), gInvViewProj);
    return abs(worldH.w) > 1e-6f ? (worldH.xyz / worldH.w) : gCameraPos.xyz;
}

float3 ScreenSceneNormal(float2 uv)
{
    const float4 nTex = gViewNormals.SampleLevel(gPointSampler, uv, 0.0f);
    if (!SceneNormalHasSurface(nTex)) return float3(0.0f, 0.0f, 1.0f);
    return DecodeOctahedral(nTex.rg);
}

float ScreenHasSurface(float2 uv)
{
    return SceneNormalHasSurface(gViewNormals.SampleLevel(gPointSampler, uv, 0.0f)) ? 1.0f : 0.0f;
}

uint ScreenMaterialFlagsRaw(float2 uv)
{
    return SceneMaterialFlags(gViewNormals.SampleLevel(gPointSampler, uv, 0.0f));
}

float3 ScreenPreviousFrame(float2 uv)
{
    return gViewHistoryColor.SampleLevel(gLinearSampler, uv, 0.0f).rgb;
}

// Continuous Sobel edge magnitude (0..1) over linear depth, view-space normals, or scene luminance
float ScreenSobelDepth(float2 uv, float thickness)
{
    const float2 o = gTexelSize * max(thickness, 0.25f);
    const float center = max(ScreenLinearDepth(uv), 0.1f);
    float d[9];
    [unroll] for (int i = 0; i < 9; ++i)
    {
        d[i] = ScreenLinearDepth(uv + float2((i % 3) - 1, (i / 3) - 1) * o) / center;
    }
    const float gx = (d[2] + 2.0f * d[5] + d[8]) - (d[0] + 2.0f * d[3] + d[6]);
    const float gy = (d[6] + 2.0f * d[7] + d[8]) - (d[0] + 2.0f * d[1] + d[2]);
    return saturate(sqrt(gx * gx + gy * gy) * 2.0f);
}

float ScreenSobelNormal(float2 uv, float thickness)
{
    const float2 o = gTexelSize * max(thickness, 0.25f);
    float4 s[9];
    [unroll] for (int i = 0; i < 9; ++i)
    {
        const float4 raw = gViewNormals.SampleLevel(gPointSampler, uv + float2((i % 3) - 1, (i / 3) - 1) * o, 0.0f);
        const float3 vn = SceneNormalHasSurface(raw) ? DecodeOctahedral(raw.rg) : float3(0.0f, 0.0f, 0.0f);
        s[i] = float4(vn, SceneNormalHasSurface(raw) ? 1.0f : 0.0f);
    }
    const float4 gx = (s[2] + 2.0f * s[5] + s[8]) - (s[0] + 2.0f * s[3] + s[6]);
    const float4 gy = (s[6] + 2.0f * s[7] + s[8]) - (s[0] + 2.0f * s[1] + s[2]);
    return saturate(sqrt(dot(gx, gx) + dot(gy, gy)) * 0.5f);
}

float ScreenSobelColor(float2 uv, float thickness)
{
    const float2 o = gTexelSize * max(thickness, 0.25f);
    float l[9];
    [unroll] for (int i = 0; i < 9; ++i)
    {
        const float3 c = ScreenSceneColor(uv + float2((i % 3) - 1, (i / 3) - 1) * o);
        l[i] = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
    }
    const float gx = (l[2] + 2.0f * l[5] + l[8]) - (l[0] + 2.0f * l[3] + l[6]);
    const float gy = (l[6] + 2.0f * l[7] + l[8]) - (l[0] + 2.0f * l[1] + l[2]);
    return saturate(sqrt(gx * gx + gy * gy));
}

// 4-sector Kuwahara painterly filter (radius clamped 1..6 pixels)
float3 ScreenKuwahara(float2 uv, float radius)
{
    const int r = clamp((int)round(radius), 1, 6);
    const float invCount = 1.0f / float((r + 1) * (r + 1));
    float3 bestMean = ScreenSceneColor(uv);
    float bestVar = 1e20f;
    const int2 signs[4] = { int2(-1, -1), int2(1, -1), int2(-1, 1), int2(1, 1) };
    [unroll] for (int q = 0; q < 4; ++q)
    {
        float3 sum = 0.0f;
        float3 sumSq = 0.0f;
        for (int y = 0; y <= r; ++y)
        {
            for (int x = 0; x <= r; ++x)
            {
                const float2 offset = float2(float(x * signs[q].x), float(y * signs[q].y)) * gTexelSize;
                const float3 c = ScreenSceneColor(uv + offset);
                sum += c;
                sumSq += c * c;
            }
        }
        const float3 mean = sum * invCount;
        const float3 var3 = max(sumSq * invCount - mean * mean, 0.0f);
        const float variance = var3.r + var3.g + var3.b;
        if (variance < bestVar)
        {
            bestVar = variance;
            bestMean = mean;
        }
    }
    return bestMean;
}

// Samples a 2D horizontal strip of a 3D LUT (width = size * size, height = size; size = 16, 32, or 64)
float3 ScreenLutSample(Texture2D<float4> lut, float3 color, float size)
{
    const float n = max(size, 2.0f);
    const float3 c = saturate(color);
    const float maxIdx = n - 1.0f;
    const float bScaled = c.b * maxIdx;
    const float slice0 = floor(bScaled);
    const float slice1 = min(slice0 + 1.0f, maxIdx);
    const float bFrac = bScaled - slice0;
    const float invWidth = 1.0f / (n * n);
    const float v = (0.5f + c.g * maxIdx) / n;
    const float u0 = (slice0 * n + 0.5f + c.r * maxIdx) * invWidth;
    const float u1 = (slice1 * n + 0.5f + c.r * maxIdx) * invWidth;
    const float3 col0 = lut.SampleLevel(gLinearSampler, float2(u0, v), 0.0f).rgb;
    const float3 col1 = lut.SampleLevel(gLinearSampler, float2(u1, v), 0.0f).rgb;
    return lerp(col0, col1, bFrac);
}
