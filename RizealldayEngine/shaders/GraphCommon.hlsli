// Helper functions used by the code that effect node graphs generate (RizealldaySandbox/GraphNodes.cpp)

float GraphHash21(float2 p)
{
    p = frac(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return frac(p.x * p.y);
}

// Smooth value noise in 0..1
float GraphValueNoise(float2 p)
{
    const float2 cell = floor(p);
    const float2 f = frac(p);
    const float2 u = f * f * (3.0f - 2.0f * f);
    const float a = GraphHash21(cell);
    const float b = GraphHash21(cell + float2(1.0f, 0.0f));
    const float c = GraphHash21(cell + float2(0.0f, 1.0f));
    const float d = GraphHash21(cell + float2(1.0f, 1.0f));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

// Three octaves of value noise: soft clouds and flames
float GraphFractalNoise(float2 p)
{
    return GraphValueNoise(p) * 0.5333f + GraphValueNoise(p * 2.0f + 17.0f) * 0.2667f + GraphValueNoise(p * 4.0f + 31.0f) * 0.2f;
}

float2 GraphRotate(float2 uv, float2 center, float angle)
{
    const float s = sin(angle);
    const float c = cos(angle);
    const float2 d = uv - center;
    return center + float2(d.x * c - d.y * s, d.x * s + d.y * c);
}

// Cell `frame` of a columns x rows sprite sheet, read left to right, top to bottom
float2 GraphFlipbook(float2 uv, float columns, float rows, float frame)
{
    const float cols = max(floor(columns), 1.0f);
    const float rws = max(floor(rows), 1.0f);
    const float index = clamp(floor(frame), 0.0f, cols * rws - 1.0f);
    const float2 cell = float2(fmod(index, cols), floor(index / cols));
    return (cell + saturate(uv)) / float2(cols, rws);
}

// x = angle around the centre (0..1), y = distance from the centre (0.5 = the edge of the quad)
float2 GraphPolar(float2 uv, float2 center)
{
    const float2 d = uv - center;
    return float2(atan2(d.y, d.x) / 6.2831853f + 0.5f, length(d));
}

// ---- Particle graphs (compute shader) ----

uint GraphPcg(uint value)
{
    const uint state = value * 747796405u + 2891336453u;
    const uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

// 0..1, fixed for one particle (seed) and one node (salt): the same particle keeps its value all its life
float GraphRandom(uint seed, uint salt)
{
    return float(GraphPcg(seed ^ GraphPcg(salt + 0x9E3779B9u)) >> 8u) / 16777215.0f;
}

float4 GraphRandom4(uint seed, uint salt)
{
    return float4(GraphRandom(seed, salt * 4u), GraphRandom(seed, salt * 4u + 1u), GraphRandom(seed, salt * 4u + 2u), GraphRandom(seed, salt * 4u + 3u));
}

// Uniform direction on the unit sphere
float3 GraphUnitSphere(float u1, float u2)
{
    const float z = 1.0f - 2.0f * u1;
    const float ring = sqrt(max(1.0f - z * z, 0.0f));
    const float angle = u2 * 6.2831853f;
    return float3(cos(angle) * ring, sin(angle) * ring, z);
}

// Two unit vectors across `direction` (normalized)
void GraphTangents(float3 direction, out float3 tangent, out float3 bitangent)
{
    const float3 helper = abs(direction.y) < 0.99f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
    tangent = normalize(cross(helper, direction));
    bitangent = cross(direction, tangent);
}

float3 GraphSafeNormalize(float3 v, float3 fallback)
{
    const float len = length(v);
    return len > 1.0e-5f ? v / len : fallback;
}

// A random direction at most `degrees` away from `direction`
float3 GraphConeDirection(float3 direction, float degrees, float u1, float u2)
{
    const float3 d = GraphSafeNormalize(direction, float3(0.0f, 1.0f, 0.0f));
    float3 t, b;
    GraphTangents(d, t, b);
    const float cosSpread = cos(clamp(degrees, 0.0f, 180.0f) * 0.01745329f);
    const float z = lerp(1.0f, cosSpread, u1);
    const float ring = sqrt(max(1.0f - z * z, 0.0f));
    const float angle = u2 * 6.2831853f;
    return d * z + (t * cos(angle) + b * sin(angle)) * ring;
}

float GraphHash31(float3 p)
{
    const int3 c = int3(floor(p));
    return float(GraphPcg(uint(c.x) + GraphPcg(uint(c.y) + GraphPcg(uint(c.z)))) >> 8u) / 16777215.0f;
}

float GraphValueNoise3(float3 p)
{
    const float3 cell = floor(p);
    const float3 f = frac(p);
    const float3 u = f * f * (3.0f - 2.0f * f);
    const float a = lerp(GraphHash31(cell), GraphHash31(cell + float3(1, 0, 0)), u.x);
    const float b = lerp(GraphHash31(cell + float3(0, 1, 0)), GraphHash31(cell + float3(1, 1, 0)), u.x);
    const float c = lerp(GraphHash31(cell + float3(0, 0, 1)), GraphHash31(cell + float3(1, 0, 1)), u.x);
    const float d = lerp(GraphHash31(cell + float3(0, 1, 1)), GraphHash31(cell + float3(1, 1, 1)), u.x);
    return lerp(lerp(a, b, u.y), lerp(c, d, u.y), u.z);
}

// Swirling flow without sources or sinks: the curl of three noise fields (central differences)
float3 GraphCurlNoise(float3 p)
{
    const float e = 0.1f;
    const float3 o1 = float3(31.4f, 0.0f, 0.0f), o2 = float3(0.0f, 47.2f, 0.0f);
    const float3 dx = float3(e, 0, 0), dy = float3(0, e, 0), dz = float3(0, 0, e);
    // Potential (A, B, C) = noise at three offsets
    const float dCdy = GraphValueNoise3(p + o2 + dy) - GraphValueNoise3(p + o2 - dy);
    const float dBdz = GraphValueNoise3(p + o1 + dz) - GraphValueNoise3(p + o1 - dz);
    const float dAdz = GraphValueNoise3(p + dz) - GraphValueNoise3(p - dz);
    const float dCdx = GraphValueNoise3(p + o2 + dx) - GraphValueNoise3(p + o2 - dx);
    const float dBdx = GraphValueNoise3(p + o1 + dx) - GraphValueNoise3(p + o1 - dx);
    const float dAdy = GraphValueNoise3(p + dy) - GraphValueNoise3(p - dy);
    return float3(dCdy - dBdz, dAdz - dCdx, dBdx - dAdy) / (2.0f * e);
}

// Ordered (Bayer 4x4) dither threshold of a pixel, 1/32 .. 31/32: fades without blending (Dither Fade)
float GraphDither4(float2 pixel)
{
    const uint2 p = uint2(pixel) % 4u;
    const uint bayer[16] = { 0u, 8u, 2u, 10u, 12u, 4u, 14u, 6u, 3u, 11u, 1u, 9u, 15u, 7u, 13u, 5u };
    return (float(bayer[p.y * 4u + p.x]) + 0.5) / 16.0;
}

// High-frequency blue-noise-like screen-space hash (Interleaved Gradient Noise, 0..1)
float GraphInterleavedGradientNoise(float2 pixel)
{
    const float3 magic = float3(0.06711056f, 0.00583715f, 52.9829189f);
    return frac(magic.z * frac(dot(floor(pixel), magic.xy)));
}

// Manga / print halftone dots: `gridPos` is already in cell coordinates (1 unit = 1 dot cell), `angle` in radians.
// Returns 0 inside a dot (darker as `value` drops) and 1 on paper.
float GraphHalftone(float2 gridPos, float angle, float value)
{
    const float s = sin(angle);
    const float c = cos(angle);
    const float2 rot = float2(gridPos.x * c - gridPos.y * s, gridPos.x * s + gridPos.y * c);
    const float2 cell = frac(rot) - 0.5f;
    const float dist = length(cell);
    const float radius = sqrt(saturate(1.0f - saturate(value))) * 0.65f;
    const float aa = max(fwidth(dist), 0.02f);
    return smoothstep(radius - aa, radius + aa, dist);
}

// Sketch cross-hatching: 1..4 rotated stroke layers appear as `value` gets darker. Returns 0 on ink, 1 on paper.
float GraphHatching(float2 uv, float value, float density, float angle, float layers)
{
    const float v = saturate(value);
    const float dens = max(density, 1.0f);
    const int layerCount = clamp((int)round(layers), 1, 4);
    float mask = 1.0f;
    const float offsets[4] = { 0.0f, 1.5707963f, 0.7853982f, -0.7853982f };
    [unroll] for (int i = 0; i < 4; ++i)
    {
        if (i < layerCount)
        {
            const float threshold = 1.0f - (float(i) + 0.5f) / float(layerCount + 1);
            if (v < threshold)
            {
                const float a = angle + offsets[i];
                const float coord = (uv.x * cos(a) - uv.y * sin(a)) * dens;
                const float stripe = abs(frac(coord) - 0.5f) * 2.0f;
                const float lineWidth = saturate((threshold - v) * 2.0f) * 0.45f + 0.08f;
                const float aa = max(fwidth(coord) * 1.5f, 0.03f);
                const float stroke = smoothstep(lineWidth - aa, lineWidth + aa, stripe);
                mask = min(mask, stroke);
            }
        }
    }
    return mask;
}

// ---- Mesh graph helpers (Ticket 05) ----

// 0..1 occlusion mask: 1 when `worldPos` lies between `cameraPos` and `targetPos` within `radius` (world units).
// Pair `1 - occlusion` (Visibility) with Dither Fade for top-down wall fade.
float GraphCameraOcclusion(float3 cameraPos, float3 targetPos, float3 worldPos, float radius, float softness)
{
    const float3 seg = targetPos - cameraPos;
    const float segLen = length(seg);
    if (segLen <= 1.0e-4f)
    {
        return 0.0f;
    }
    const float3 dir = seg / segLen;
    const float3 rel = worldPos - cameraPos;
    const float proj = dot(rel, dir);
    const float soft = max(softness, 1.0e-4f);
    const float inFrontOfCam = smoothstep(0.0f, max(soft * 0.25f, 0.02f), proj);
    const float inFrontOfTarget = 1.0f - smoothstep(max(segLen - max(soft, 0.05f), 0.0f), segLen, proj);
    const float perp = length(rel - dir * proj);
    const float r = max(radius, 0.0f);
    const float radial = 1.0f - smoothstep(r, r + soft, perp);
    return saturate(inFrontOfCam * inFrontOfTarget * radial);
}

// Three-layer procedural foliage wind (trunk sway + branch flutter + leaf ripple).
// Depends only on world/object position, time, and heightWeight so main, outline, and shadow passes agree.
float3 GraphFoliageWind(
    float3 worldPos, float3 objectPos, float3 windDir,
    float strength, float speed,
    float trunkWeight, float branchWeight, float leafWeight,
    float heightWeight, float time)
{
    const float h = max(heightWeight, 0.0f);
    if (h <= 0.0f || abs(strength) <= 1.0e-6f)
    {
        return float3(0.0f, 0.0f, 0.0f);
    }
    const float3 dir = GraphSafeNormalize(windDir, float3(1.0f, 0.0f, 0.0f));
    const float3 side = GraphSafeNormalize(cross(float3(0.0f, 1.0f, 0.0f), dir), float3(0.0f, 0.0f, 1.0f));
    const float t = time * speed;

    const float trunkPhase = t * 1.1f + dot(objectPos.xz, float2(0.37f, 0.23f));
    const float trunk = (sin(trunkPhase) + 0.35f * sin(trunkPhase * 2.1f + 1.3f)) * (h * h);

    const float branchPhase = t * 2.7f + dot(worldPos, float3(0.9f, 0.6f, 0.7f));
    const float3 branch = (dir * sin(branchPhase) + side * cos(branchPhase * 1.3f)) * (0.5f * h);

    const float leafPhase = t * 6.3f + dot(worldPos, float3(3.1f, 2.7f, 3.7f));
    const float3 leaf = float3(sin(leafPhase), cos(leafPhase * 1.17f) * 0.5f, sin(leafPhase * 0.89f + 1.1f)) * (0.2f * h);

    return (dir * (trunk * trunkWeight) + branch * branchWeight + leaf * leafWeight) * strength;
}

// Accumulates one directional Gerstner wave into offset, tangent (dP/dx), and bitangent (dP/dz).
// Matches EvaluateGerstnerWaves in math/GerstnerWave.h.
void GraphGerstnerWave(
    float3 worldPos, float time, float2 dir, float wavelength, float steepness, float speed,
    inout float3 offset, inout float3 tangent, inout float3 bitangent)
{
    const float dLen = length(dir);
    if (dLen <= 1.0e-5f || steepness <= 0.0f)
    {
        return;
    }
    const float2 d = dir / dLen;
    const float k = 6.28318530718f / max(wavelength, 0.01f);
    const float c = sqrt(9.8f / k) * speed;
    const float phase = k * (d.x * worldPos.x + d.y * worldPos.z - c * time);
    const float s = sin(phase);
    const float co = cos(phase);
    const float amp = steepness / k;

    offset.x += d.x * amp * co;
    offset.y += amp * s;
    offset.z += d.y * amp * co;

    tangent.x -= d.x * d.x * steepness * s;
    tangent.y += d.x * steepness * co;
    tangent.z -= d.x * d.y * steepness * s;

    bitangent.x -= d.x * d.y * steepness * s;
    bitangent.y += d.y * steepness * co;
    bitangent.z -= d.y * d.y * steepness * s;
}
