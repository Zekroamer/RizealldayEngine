#include "Object3d.hlsli"
#include "Object3d.Vertex.hlsli"

VertexShaderOutput main(VertexShaderInput input, uint instanceId : SV_InstanceID)
{
    VertexShaderOutput output;
    const ObjectVertex v = ApplyMeshGraphOffset(
        input, SkinVertex(input), gTransformationMatrix.World,
        (float32_t3x3)gTransformationMatrix.WorldInverseTranspose, instanceId, output.shellData);
    output.position = mul(v.position, gTransformationMatrix.WVP);
    output.texcoord = input.texcoord;
    output.normal = normalize(mul(v.normal, (float32_t3x3) gTransformationMatrix.WorldInverseTranspose));
    output.worldPosition = mul(v.position, gTransformationMatrix.World).xyz;
    output.tangent = TransformWorldTangent(v.tangent, gTransformationMatrix.World);
    return output;
}
