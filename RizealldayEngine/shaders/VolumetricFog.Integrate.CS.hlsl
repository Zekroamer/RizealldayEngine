// Volumetric Fog + Light Shafts — Pass 2: Front-to-back analytical integration (Ticket 24)
// Marches along Z for each (x, y) froxel column and writes float4(accumScatter, transmittance).

cbuffer VolumetricFogConstants : register(b0)
{
    float4 gCamPos;          // xyz = camera world pos, w = tanHalfFovX
    float4 gCamRight;        // xyz = unit right, w = tanHalfFovY
    float4 gCamUp;           // xyz = unit up, w = nearZ
    float4 gCamForward;      // xyz = unit forward, w = maxDistance
    float4 gFogColorDensity;
    float4 gFogParams;
    float4 gFogParams2;
    uint4  gGridInfo;        // x = gridX, y = gridY, z = gridZ, w = historyValid
    float4x4 gPrevViewProj;
    float4 gPrevViewDepthRow;
};

Texture3D<float4> gInject : register(t7);
RWTexture3D<float4> gOutIntegrated : register(u0);

float SliceToDepth(float sliceT, float nearZ, float maxDist)
{
    return nearZ * pow(maxDist / nearZ, sliceT);
}

[numthreads(8, 8, 1)]
void main(uint3 tid : SV_DispatchThreadID)
{
    if (tid.x >= gGridInfo.x || tid.y >= gGridInfo.y)
    {
        return;
    }

    const float nearZ = max(gCamUp.w, 0.1f);
    const float maxDist = max(gCamForward.w, nearZ + 1.0f);
    const float2 uv = (float2(tid.xy) + 0.5f) / float2(gGridInfo.xy);
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float rayLenPerZ = length(float3(ndc.x * gCamPos.w, ndc.y * gCamRight.w, 1.0f));
    const float invSlices = 1.0f / float(gGridInfo.z);

    float3 accumScatter = float3(0.0f, 0.0f, 0.0f);
    float transmittance = 1.0f;

    float prevZ = nearZ;
    for (uint z = 0u; z < gGridInfo.z; ++z)
    {
        const float nextZ = SliceToDepth(float(z + 1u) * invSlices, nearZ, maxDist);
        const float sliceLen = max((nextZ - prevZ) * rayLenPerZ, 1e-4f);
        prevZ = nextZ;

        const float4 sampleVal = gInject.Load(int4(int(tid.x), int(tid.y), int(z), 0));
        const float3 scatter = max(sampleVal.rgb, float3(0.0f, 0.0f, 0.0f));
        const float density = max(sampleVal.a, 0.0f);

        const float stepTrans = exp(-density * sliceLen);
        const float3 stepScatter = (density > 1e-6f)
            ? (scatter * (1.0f - stepTrans) / density)
            : (scatter * sliceLen);

        accumScatter += transmittance * stepScatter;
        transmittance *= stepTrans;

        gOutIntegrated[uint3(tid.x, tid.y, z)] = float4(accumScatter, transmittance);
    }
}
