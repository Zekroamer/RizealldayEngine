// Vertex input, transform constants and skinning shared by every object vertex shader (main, instanced, outline,
// shadow, instanced shadow): a Vertex offset is added here once, so the shaders cannot drift apart.
// Named Object3d.* so that the editor's shader hot reload rebuilds the object pipelines when it changes.

struct TransformationMatrix
{
    float32_t4x4 WVP;
    float32_t4x4 World;
    float32_t4x4 WorldInverseTranspose;
};
ConstantBuffer<TransformationMatrix> gTransformationMatrix : register(b0);

cbuffer BonePalette : register(b1)
{
    float32_t4x4 gBones[128];
};

struct VertexShaderInput
{
    float32_t4 position : POSITION0;
    float32_t2 texcoord : TEXCOORD0;
    float32_t3 normal : NORMAL0;
    uint4 boneIndices : BLENDINDICES0;
    float4 boneWeights : BLENDWEIGHT0;
};

// The vertex in object space, after skinning
struct ObjectVertex
{
    float32_t4 position;
    float32_t3 normal;
};

ObjectVertex SkinVertex(VertexShaderInput input)
{
    ObjectVertex v;
    v.position = input.position;
    v.normal = input.normal;
    float32_t totalWeight = input.boneWeights.x + input.boneWeights.y + input.boneWeights.z + input.boneWeights.w;
    if (totalWeight > 0.0001f)
    {
        float32_t4x4 skinMatrix =
            gBones[input.boneIndices.x] * input.boneWeights.x +
            gBones[input.boneIndices.y] * input.boneWeights.y +
            gBones[input.boneIndices.z] * input.boneWeights.z +
            gBones[input.boneIndices.w] * input.boneWeights.w;
        v.position = mul(float32_t4(input.position.xyz, 1.0f), skinMatrix);
        v.normal = mul(input.normal, (float32_t3x3)skinMatrix);
    }
    return v;
}

// Instanced draws have no bones
ObjectVertex StaticVertex(VertexShaderInput input)
{
    ObjectVertex v;
    v.position = input.position;
    v.normal = input.normal;
    return v;
}
