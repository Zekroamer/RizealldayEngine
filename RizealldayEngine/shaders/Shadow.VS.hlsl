#include "Object3d.Vertex.hlsli"

struct VertexShaderOutput
{
    float32_t4 position : SV_POSITION;
};

VertexShaderOutput main(VertexShaderInput input)
{
    VertexShaderOutput output;
    output.position = mul(SkinVertex(input).position, gTransformationMatrix.WVP);
    return output;
}
