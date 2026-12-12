#include "Object3d.hlsli"
#include "Object3d.Vertex.hlsli"

// Static meshes with the same model and material drawn in one call. No skinning: objects with bones are drawn one by one.
struct Instance
{
    float32_t4x4 WVP;
    float32_t4x4 World;
    float32_t4x4 WorldInverseTranspose;
    float32_t4x4 UnjitteredWVP;
    float32_t4x4 PrevUnjitteredWVP;
};
StructuredBuffer<Instance> gInstances : register(t0, space1);

VertexShaderOutput main(VertexShaderInput input, uint instanceId : SV_InstanceID)
{
    VertexShaderOutput output;
    const Instance instance = gInstances[instanceId];
    const ObjectVertex v = ApplyMeshGraphOffset(
        input, StaticVertex(input), instance.World,
        (float32_t3x3)instance.WorldInverseTranspose, 0u, output.shellData);
    output.position = mul(v.position, instance.WVP);
    output.texcoord = input.texcoord;
    output.normal = normalize(mul(v.normal, (float32_t3x3) instance.WorldInverseTranspose));
    output.worldPosition = mul(v.position, instance.World).xyz;
    output.tangent = TransformWorldTangent(v.tangent, instance.World);
    output.currClip = mul(v.position, instance.UnjitteredWVP);
    output.prevClip = mul(v.position, instance.PrevUnjitteredWVP);
    return output;
}
