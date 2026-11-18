#include "Object3d.Vertex.hlsli"

// Shadow casters without bones, drawn in one call per model. One light-space matrix per instance.
StructuredBuffer<float32_t4x4> gInstances : register(t0, space1);

float32_t4 main(VertexShaderInput input, uint instanceId : SV_InstanceID) : SV_POSITION
{
    return mul(StaticVertex(input).position, gInstances[instanceId]);
}
