#include "Object3d.hlsli"
#include "Object3d.Vertex.hlsli"

VertexShaderOutput main(VertexShaderInput input, uint instanceId : SV_InstanceID)
{
    VertexShaderOutput output;
    const ObjectVertex skinned = SkinVertex(input);
    const ObjectVertex v = ApplyMeshGraphOffset(
        input, skinned, gTransformationMatrix.World,
        (float32_t3x3)gTransformationMatrix.WorldInverseTranspose, instanceId, output.shellData);
    const float32_t4 prevObjPos = float32_t4(SkinVertexPrevPosition(input).xyz + (v.position.xyz - skinned.position.xyz), 1.0f);
    output.position = mul(v.position, gTransformationMatrix.WVP);
    output.texcoord = input.texcoord;
    output.normal = normalize(mul(v.normal, (float32_t3x3) gTransformationMatrix.WorldInverseTranspose));
    output.worldPosition = mul(v.position, gTransformationMatrix.World).xyz;
    output.tangent = TransformWorldTangent(v.tangent, gTransformationMatrix.World);
    output.currClip = mul(v.position, gTransformationMatrix.UnjitteredWVP);
    output.prevClip = mul(prevObjPos, gTransformationMatrix.PrevUnjitteredWVP);
    return output;
}
