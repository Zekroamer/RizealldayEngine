#include "Object3d.hlsli"
#include "Object3d.Vertex.hlsli"

// Inverted-hull outline: the mesh pushed out along its normals by outlineWidth (world units), drawn with
// front faces culled after the normal pass. Skinning comes from Object3d.Vertex.hlsli.

// Same layout as Material in math/VertexData.h
struct Material
{
    float32_t4 color;
    int32_t enableLighting;
    int32_t lightingType;
    float32_t shininess;
    int32_t receiveShadows;
    float32_t3 specularColor;
    float32_t explodeAmount;
    float32_t2 uvOffset;
    float32_t2 uvTiling;
    float32_t uvRotation;
    float32_t outlineWidth;
    float32_t2 pad;
    float32_t4 outlineColor;
};
ConstantBuffer<Material> gMaterial : register(b3);

VertexShaderOutput main(VertexShaderInput input)
{
    VertexShaderOutput output;

    const ObjectVertex skinned = SkinVertex(input);
    const ObjectVertex v = ApplyMeshGraphOffset(
        input, skinned, gTransformationMatrix.World,
        (float32_t3x3)gTransformationMatrix.WorldInverseTranspose, 0u, output.shellData);
    float32_t4 skinnedPos = v.position;
    float32_t3 skinnedNormal = v.normal;

    // World-space push, taken back to object space (inverse(World) = transpose(WorldInverseTranspose)),
    // so the outline keeps its width on scaled models (e.g. 0.01 Mixamo characters)
    float32_t3x3 wit = (float32_t3x3)gTransformationMatrix.WorldInverseTranspose;
    float32_t3 worldNormal = normalize(mul(skinnedNormal, wit));
    float32_t3 objectOffset = mul(wit, worldNormal * gMaterial.outlineWidth);
    float32_t4 pushed = float32_t4(skinnedPos.xyz + objectOffset, 1.0f);
    float32_t4 prevPushed = float32_t4(SkinVertexPrevPosition(input).xyz + (skinnedPos.xyz - skinned.position.xyz) + objectOffset, 1.0f);

    output.position = mul(pushed, gTransformationMatrix.WVP);
    output.texcoord = input.texcoord;
    output.normal = worldNormal;
    output.worldPosition = mul(pushed, gTransformationMatrix.World).xyz;
    output.tangent = TransformWorldTangent(v.tangent, gTransformationMatrix.World);
    output.currClip = mul(pushed, gTransformationMatrix.UnjitteredWVP);
    output.prevClip = mul(prevPushed, gTransformationMatrix.PrevUnjitteredWVP);
    return output;
}
