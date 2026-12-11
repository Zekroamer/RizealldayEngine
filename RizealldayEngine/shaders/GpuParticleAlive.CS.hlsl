// Builds an emitter's list of living particles and its indirect draw arguments, in slot order (blending looks the same every frame).
// Pass 0: living particles per group of 1024. Pass 1 (one group): those counts -> each group's first list index + the arguments.
// Pass 2: every living particle writes its slot into the list. Keep the layout in sync with GpuParticles::AliveArgsOffset.
cbuffer Constants : register(b0)
{
    uint gCapacity;
    uint gStride;     // bytes per particle (48 fixed, 64 graph: both start with position, age, velocity, life)
    uint gPass;
    uint gIndexCount; // model particles: indices per instance
    uint gGroups;     // ceil(capacity / 1024) <= 1024
};
ByteAddressBuffer gParticles : register(t0);
RWByteAddressBuffer gList : register(u0); // [capacity] slots, [groups] counts -> offsets, DrawInstanced args, DrawIndexedInstanced args

// HLSL's ?: evaluates both sides: guard every out-of-range read with an if (a stray read hung a GTX 1650 Ti; WARP did not mind)
static const uint kGroupSize = 1024;
groupshared uint sScan[kGroupSize];

bool Alive(uint index)
{
    if (index >= gCapacity) return false;
    return asfloat(gParticles.Load(index * gStride + 12u)) < asfloat(gParticles.Load(index * gStride + 28u));
}

// Inclusive prefix sum of sScan over the group
void ScanGroup(uint t)
{
    for (uint offset = 1u; offset < kGroupSize; offset <<= 1u)
    {
        uint add = 0u;
        if (t >= offset) add = sScan[t - offset];
        GroupMemoryBarrierWithGroupSync();
        sScan[t] += add;
        GroupMemoryBarrierWithGroupSync();
    }
}

[numthreads(1024, 1, 1)]
void main(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID, uint3 id : SV_DispatchThreadID)
{
    const uint t = thread.x;
    const uint countsAt = gCapacity * 4u;
    if (gPass == 1u)
    {
        uint count = 0u;
        if (t < gGroups) count = gList.Load(countsAt + t * 4u);
        sScan[t] = count;
        GroupMemoryBarrierWithGroupSync();
        ScanGroup(t);
        if (t < gGroups)
        {
            uint first = 0u;
            if (t > 0u) first = sScan[t - 1u];
            gList.Store(countsAt + t * 4u, first);
        }
        if (t == kGroupSize - 1u)
        {
            const uint total = sScan[t];
            const uint argsAt = (gCapacity + gGroups) * 4u;
            gList.Store4(argsAt, uint4(6u, total, 0u, 0u));
            gList.Store4(argsAt + 16u, uint4(gIndexCount, total, 0u, 0u));
            gList.Store(argsAt + 32u, 0u);
        }
        return;
    }
    const bool alive = Alive(id.x);
    sScan[t] = alive ? 1u : 0u;
    GroupMemoryBarrierWithGroupSync();
    ScanGroup(t);
    if (gPass == 0u)
    {
        if (t == kGroupSize - 1u) gList.Store(countsAt + group.x * 4u, sScan[t]);
        return;
    }
    if (alive)
    {
        gList.Store((gList.Load(countsAt + group.x * 4u) + sScan[t] - 1u) * 4u, id.x);
    }
}
