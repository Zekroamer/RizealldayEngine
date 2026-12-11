// Moves every particle of one emitter and respawns the ring range [emitStart, emitStart + emitCount).
// 48 bytes; keep in sync with kParticleBytes (GpuParticles.cpp), GpuParticle.VS.hlsl and GpuParticleMesh.hlsli
struct Particle
{
    float3 position;
    float age;
    float3 velocity;
    float life;      // age >= life: dead
    float sizeScale; // times the size keys (taken from a parent particle)
    float rotation;  // degrees (taken from a parent particle)
    uint parent;     // the parent particle it follows; kNoParent = none
    float pad;
};
static const uint kNoParent = 0xFFFFFFFFu;
RWStructuredBuffer<Particle> gParticles : register(u0);
// Spawn from a parent emitter's particles: its buffer as bytes (48- and 64-byte particles start with the same four fields)
ByteAddressBuffer gParents : register(t0);

cbuffer Constants : register(b0)
{
    float3 gOrigin;
    float gDeltaTime;
    float3 gDirection;
    float gCosSpread;
    float3 gGravity;
    float gDrag;
    float gLifeMin;
    float gLifeMax;
    float gSpeedMin;
    float gSpeedMax;
    uint gEmitStart;
    uint gEmitCount;
    uint gCapacity;
    uint gSeed;
    float gFloorHeight;
    float gBounce;
    uint gCollideWithFloor;
    uint gShape;        // 0 Point, 1 Sphere, 2 Box, 3 Cone (base disc), 4 Ring
    float3 gShapeAxisX; // Box half-axes in world space
    float gShapeRadius;
    float3 gShapeAxisY;
    uint gVelocityMode; // 0 Direction (cone around gDirection), 1 Radial (away from the centre)
    float3 gShapeAxisZ;
    uint gParentCount;      // > 0: new particles start at a living particle of the parent emitter
    uint gParentStride;     // bytes per parent particle
    float gParentAgeMin;    // only parents at least this far through their life (0..1)
    float gInheritVelocity; // how much of the parent's velocity a new particle keeps
    float gParentSizeStart; // a fixed-settings parent's size keys (its particles keep only a scale)
    float gParentSizeMiddle;
    float gParentSizeEnd;
    float gParentMiddleTime; // < 0: two keys
    float gInheritSize;     // 0..1: the new particle's size scale moves towards the parent particle's size
    float gInheritRotation; // 0..1: ... its rotation towards the parent particle's rotation
    float gFollow;          // 0..1: how much of its parent particle's motion a living particle keeps getting
    float gPad;
    float gPad2;
};

// A parent particle's current size and rotation: graph particles (64 bytes) store them, fixed ones (48) keep a scale
// of their emitter's size keys
float ParentKey(float t)
{
    if (gParentMiddleTime < 0.0f) return lerp(gParentSizeStart, gParentSizeEnd, t);
    return t < gParentMiddleTime ? lerp(gParentSizeStart, gParentSizeMiddle, t / gParentMiddleTime)
        : lerp(gParentSizeMiddle, gParentSizeEnd, (t - gParentMiddleTime) / (1.0f - gParentMiddleTime));
}
float2 ParentSizeRotation(uint at, float age, float life)
{
    if (gParentStride >= 64u) return float2(asfloat(gParents.Load(at + 48u)), asfloat(gParents.Load(at + 52u)));
    const float t = life > 0.0f ? saturate(age / life) : 0.0f;
    return float2(ParentKey(t) * asfloat(gParents.Load(at + 32u)), asfloat(gParents.Load(at + 36u)));
}

uint Pcg(uint value)
{
    const uint state = value * 747796405u + 2891336453u;
    const uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

float Random(inout uint state)
{
    state = Pcg(state);
    return float(state) / 4294967295.0f;
}

// Same pair as GpuParticleTangents in GpuParticles.h
void Tangents(out float3 tangent, out float3 bitangent)
{
    const float3 helper = abs(gDirection.y) < 0.99f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
    tangent = normalize(cross(helper, gDirection));
    bitangent = cross(gDirection, tangent);
}

float3 RandomInCone(inout uint state)
{
    const float z = lerp(gCosSpread, 1.0f, Random(state));
    const float angle = Random(state) * 6.2831853f;
    const float radius = sqrt(saturate(1.0f - z * z));
    float3 tangent, bitangent;
    Tangents(tangent, bitangent);
    return tangent * (cos(angle) * radius) + bitangent * (sin(angle) * radius) + gDirection * z;
}

float3 UnitSphere(float u1, float u2)
{
    const float z = 1.0f - 2.0f * u1;
    const float ring = sqrt(saturate(1.0f - z * z));
    const float angle = u2 * 6.2831853f;
    return float3(cos(angle) * ring, sin(angle) * ring, z);
}

// Same formulas as GpuParticleSpawnOffset in GpuParticles.h
float3 SpawnOffset(float u1, float u2, float u3)
{
    if (gShape == 1u)
    {
        return UnitSphere(u1, u2) * (gShapeRadius * pow(u3, 1.0f / 3.0f));
    }
    if (gShape == 2u)
    {
        return gShapeAxisX * (u1 * 2.0f - 1.0f) + gShapeAxisY * (u2 * 2.0f - 1.0f) + gShapeAxisZ * (u3 * 2.0f - 1.0f);
    }
    if (gShape == 3u || gShape == 4u)
    {
        float3 tangent, bitangent;
        Tangents(tangent, bitangent);
        const float angle = u1 * 6.2831853f;
        const float r = gShapeRadius * (gShape == 3u ? sqrt(u2) : 1.0f);
        return tangent * (cos(angle) * r) + bitangent * (sin(angle) * r);
    }
    return float3(0.0f, 0.0f, 0.0f);
}

// Same as GpuParticleRadialDirection in GpuParticles.h
float3 RadialDirection(float3 offset, float u1, float u2)
{
    const float len = length(offset);
    return len > 1.0e-4f ? offset / len : UnitSphere(u1, u2);
}

// A new particle in slot `index`. False when every parent guess failed: the slot keeps what it held (B22: a live
// particle there was ended), so the ring position is skipped this frame.
bool Spawn(uint index, inout Particle p)
{
    uint state = index * 2654435761u + gSeed;
    const float u1 = Random(state);
    const float u2 = Random(state);
    const float u3 = Random(state);
    const float3 offset = SpawnOffset(u1, u2, u3);
    float3 origin = gOrigin;
    float3 inherited = float3(0.0f, 0.0f, 0.0f);
    p.sizeScale = 1.0f;
    p.rotation = 0.0f;
    p.parent = kNoParent;
    if (gParentCount > 0u)
    {
        // A few random parents: the first one alive and old enough is the birthplace
        bool found = false;
        [loop] for (uint tries = 0u; tries < 8u && !found; ++tries)
        {
            const uint parent = min((uint)(Random(state) * gParentCount), gParentCount - 1u);
            const float4 positionAge = asfloat(gParents.Load4(parent * gParentStride));
            const float4 velocityLife = asfloat(gParents.Load4(parent * gParentStride + 16u));
            if (positionAge.w < velocityLife.w && positionAge.w >= velocityLife.w * gParentAgeMin)
            {
                origin = positionAge.xyz;
                inherited = velocityLife.xyz * gInheritVelocity;
                const float2 sizeRotation = ParentSizeRotation(parent * gParentStride, positionAge.w, velocityLife.w);
                p.sizeScale = lerp(1.0f, sizeRotation.x, saturate(gInheritSize));
                p.rotation = sizeRotation.y * saturate(gInheritRotation);
                p.parent = gFollow > 0.0f ? parent : kNoParent;
                found = true;
            }
        }
        if (!found)
        {
            return false;
        }
    }
    p.position = origin + offset;
    const float3 heading = gVelocityMode == 1u ? RadialDirection(offset, Random(state), Random(state)) : RandomInCone(state);
    p.velocity = heading * lerp(gSpeedMin, gSpeedMax, Random(state)) + inherited;
    p.life = lerp(gLifeMin, gLifeMax, Random(state));
    p.age = 0.0f;
    return true;
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const uint index = id.x;
    if (index >= gCapacity)
    {
        return;
    }
    Particle p = gParticles[index];
    Particle born = p;
    if ((index + gCapacity - gEmitStart) % gCapacity < gEmitCount && Spawn(index, born))
    {
        p = born;
    }
    else if (p.age < p.life)
    {
        p.velocity += gGravity * gDeltaTime;
        p.velocity *= saturate(1.0f - gDrag * gDeltaTime);
        p.position += p.velocity * gDeltaTime;
        // Following: the parent particle's motion this step is added, while it lives and is still the same particle
        // (a parent younger than its child is a new particle in a reused slot)
        if (p.parent != kNoParent && gParentCount > 0u && p.parent < gParentCount)
        {
            const float4 positionAge = asfloat(gParents.Load4(p.parent * gParentStride));
            const float4 velocityLife = asfloat(gParents.Load4(p.parent * gParentStride + 16u));
            if (positionAge.w < velocityLife.w && positionAge.w + 1.0e-3f >= p.age)
            {
                p.position += velocityLife.xyz * gDeltaTime * gFollow;
            }
            else
            {
                p.parent = kNoParent;
            }
        }
        if (gCollideWithFloor != 0u && p.position.y < gFloorHeight)
        {
            p.position.y = gFloorHeight;
            if (p.velocity.y < 0.0f)
            {
                p.velocity.y *= -gBounce;
                p.velocity.xz *= 0.8f; // friction on every touch, so they come to rest
            }
        }
        p.age += gDeltaTime;
    }
    gParticles[index] = p;
}
