// CircleShadow.VS.hlsl - Vertex shader untuk circle shadow
// Lebih sederhana dari Object3d.VS.hlsl: tidak ada bone skinning
#include "Object3d.hlsli"

struct TransformationMatrix
{
    float32_t4x4 WVP;
    float32_t4x4 World;
};
ConstantBuffer<TransformationMatrix> gTransformationMatrix : register(b0);

struct VertexInput
{
    float32_t4 position : POSITION0;
    float32_t2 texcoord : TEXCOORD0;
    float32_t3 normal   : NORMAL0;
};

VertexShaderOutput main(VertexInput input)
{
    VertexShaderOutput output;
    output.position      = mul(input.position, gTransformationMatrix.WVP);
    output.texcoord      = input.texcoord;
    output.normal        = normalize(mul(input.normal, (float32_t3x3)gTransformationMatrix.World));
    output.worldPosition = mul(input.position, gTransformationMatrix.World).xyz;
    output.tangent       = float32_t4(0.0f, 0.0f, 0.0f, 0.0f);
    output.shellData     = float32_t2(0.0f, 0.0f);
    output.currClip      = output.position;
    output.prevClip      = output.position;
    return output;
}
