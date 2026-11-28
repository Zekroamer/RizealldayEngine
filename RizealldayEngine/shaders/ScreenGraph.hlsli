// Screen graph helpers (Effect graphs, Screen domain). Included after Post.hlsli: reads gScene / gDepth with
// gLinearSampler / gPointSampler and gTexelSize. Every function returns plain values; the graph mixes them.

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
