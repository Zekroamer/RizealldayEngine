#include "Object3d.hlsli"
#include "Object3d.Vertex.hlsli"

VertexShaderOutput main(VertexShaderInput input)
{
    VertexShaderOutput output;
    const ObjectVertex v = ApplyMeshGraphOffset(input, SkinVertex(input), gTransformationMatrix.World);
    output.position = mul(v.position, gTransformationMatrix.WVP);
    output.texcoord = input.texcoord;
    output.normal = normalize(mul(v.normal, (float32_t3x3) gTransformationMatrix.WorldInverseTranspose));
    output.worldPosition = mul(v.position, gTransformationMatrix.World).xyz;
    output.tangent = TransformWorldTangent(v.tangent, gTransformationMatrix.World);
    return output;
}
