// Model particles: one mesh per particle, read from the same particle buffer as the quads.
// GpuParticleMesh.VS.hlsl (fixed settings) and GpuParticleGraphMesh.VS.hlsl (particle graphs) include this file.
#include "GpuParticle.hlsli"

struct MeshVertex
{
    float4 position : POSITION0;
    float2 uv : TEXCOORD0;
    float3 normal : NORMAL0;
};

struct MeshParticleVSOutput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    float3 normal : NORMAL0;
    float4 data : TEXCOORD1; // x = age 0..1, y = random 0..1 per particle, z = speed
};

#ifdef RIZE_GRAPH_PARTICLES
struct Particle
{
    float3 position;
    float age;
    float3 velocity;
    float life;
    float4 color;
    float size;
    float rotation; // degrees
    uint seed;
    float custom;
};
#else
struct Particle // 48 bytes, as in GpuParticle.CS.hlsl
{
    float3 position;
    float age;
    float3 velocity;
    float life;
    float sizeScale;
    float rotation; // degrees
    uint parent;
    float pad;
};

// Same formula as GpuParticleKey in GpuParticles.h
float4 Key(float t, float4 start, float4 middle, float4 end)
{
    if (gMiddleTime < 0.0f)
    {
        return lerp(start, end, t);
    }
    return t < gMiddleTime ? lerp(start, middle, t / gMiddleTime) : lerp(middle, end, (t - gMiddleTime) / (1.0f - gMiddleTime));
}
#endif
StructuredBuffer<Particle> gParticles : register(t0);
StructuredBuffer<uint> gAlive : register(t5); // the living particles' slots (GpuParticleAlive.CS.hlsl): one instance each

// Rodrigues: v turned by `angle` radians about the unit axis k
float3 TurnAbout(float3 v, float3 k, float angle)
{
    const float c = cos(angle);
    const float s = sin(angle);
    return v * c + cross(k, v) * s + k * dot(k, v) * (1.0f - c);
}

#ifndef RIZE_MESH_PARTICLE_PS // the pixel shader only needs the types above
MeshParticleVSOutput main(MeshVertex vertex, uint instanceId : SV_InstanceID)
{
    MeshParticleVSOutput output;
    const uint slot = gAlive[instanceId];
    const Particle p = gParticles[slot];
#ifdef RIZE_GRAPH_PARTICLES
    const bool alive = p.age < p.life && p.size > 0.0f;
#else
    const bool alive = p.age < p.life;
#endif
    if (!alive)
    {
        output.position = float4(0.0f, 0.0f, 0.0f, 0.0f); // clipped
        output.uv = float2(0.0f, 0.0f);
        output.color = float4(0.0f, 0.0f, 0.0f, 0.0f);
        output.normal = float3(0.0f, 1.0f, 0.0f);
        output.data = float4(0.0f, 0.0f, 0.0f, 0.0f);
        return output;
    }
    const float t = saturate(p.age / p.life);
#ifdef RIZE_GRAPH_PARTICLES
    const float size = p.size;
    const float4 color = p.color;
    const float random = float(p.seed >> 8u) / 16777215.0f;
    const float spin = p.rotation * 0.01745329f;
#else
    const float size = Key(t, gSizeStart.xxxx, gSizeMiddle.xxxx, gSizeEnd.xxxx).x * p.sizeScale;
    const float4 color = Key(t, gColorStart, gColorMiddle, gColorEnd);
    const float random = frac(sin(p.life * 12.9898f + slot * 78.233f) * 43758.5453f);
    const float spin = p.rotation * 0.01745329f;
#endif
    // Each particle tumbles about its own axis at its own speed; Upright keeps them standing (a turn about Y only)
    float3 axis = float3(0.0f, 1.0f, 0.0f);
    if (gUpright < 0.5f)
    {
        axis = float3(frac(random * 13.7f) - 0.5f, frac(random * 71.3f) - 0.5f, frac(random * 29.1f) - 0.5f);
        axis = dot(axis, axis) > 1e-6f ? normalize(axis) : float3(0.0f, 1.0f, 0.0f);
    }
    const float angle = random * 6.2831853f + p.age * (1.0f + random * 2.0f) + spin;
    // The mesh fits a quad of the same Size: centred, its largest half-extent scaled to Size / 2
    const float3 local = (vertex.position.xyz - gMeshCenterScale.xyz) * gMeshCenterScale.w * size;
    const float3 world = p.position + TurnAbout(local, axis, angle);
    output.position = mul(float4(world, 1.0f), gViewProjection);
    output.uv = vertex.uv;
    output.color = color;
    output.normal = TurnAbout(vertex.normal, axis, angle);
    output.data = float4(t, random, sqrt(dot(p.velocity, p.velocity)), 0.0f);
    return output;
}
#endif
