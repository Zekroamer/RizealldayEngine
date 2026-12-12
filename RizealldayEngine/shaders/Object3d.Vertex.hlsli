// Vertex input, transform constants and skinning shared by every object vertex shader (main, instanced, outline,
// shadow, instanced shadow): a Vertex offset is added here once, so the shaders cannot drift apart.
// Named Object3d.* so that the editor's shader hot reload rebuilds the object pipelines when it changes.

struct TransformationMatrix
{
    float32_t4x4 WVP;
    float32_t4x4 World;
    float32_t4x4 WorldInverseTranspose;
    float32_t4x4 UnjitteredWVP;
    float32_t4x4 PrevUnjitteredWVP;
};
ConstantBuffer<TransformationMatrix> gTransformationMatrix : register(b0);

cbuffer BonePalette : register(b1)
{
    float32_t4x4 gBones[128];
};

cbuffer PrevBonePalette : register(b5)
{
    float32_t4x4 gPrevBones[128];
};

struct VertexShaderInput
{
    float32_t4 position : POSITION0;
    float32_t2 texcoord : TEXCOORD0;
    float32_t3 normal : NORMAL0;
    uint4 boneIndices : BLENDINDICES0;
    float4 boneWeights : BLENDWEIGHT0;
    float32_t2 texcoord2 : TEXCOORD1; // second UV set: x = the VAT index of Mesh-domain graphs
    float32_t4 tangent : TANGENT0;    // xyz = tangent (+u), w = handedness (+1/-1); zero = derivative fallback
};

// The vertex in object space, after skinning
struct ObjectVertex
{
    float32_t4 position;
    float32_t3 normal;
    float32_t4 tangent;
};

ObjectVertex SkinVertex(VertexShaderInput input)
{
    ObjectVertex v;
    v.position = input.position;
    v.normal = input.normal;
    v.tangent = input.tangent;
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
        v.tangent = float32_t4(mul(input.tangent.xyz, (float32_t3x3)skinMatrix), input.tangent.w);
    }
    return v;
}

float32_t4 SkinVertexPrevPosition(VertexShaderInput input)
{
    float32_t totalWeight = input.boneWeights.x + input.boneWeights.y + input.boneWeights.z + input.boneWeights.w;
    if (totalWeight > 0.0001f)
    {
        float32_t4x4 skinMatrix =
            gPrevBones[input.boneIndices.x] * input.boneWeights.x +
            gPrevBones[input.boneIndices.y] * input.boneWeights.y +
            gPrevBones[input.boneIndices.z] * input.boneWeights.z +
            gPrevBones[input.boneIndices.w] * input.boneWeights.w;
        return mul(float32_t4(input.position.xyz, 1.0f), skinMatrix);
    }
    return input.position;
}

#ifdef RIZE_MESH_GRAPH_VERTEX
// A Mesh-domain graph's vertex stage (Vertex offset, Vertex normal, Shell layers; object space): the editor puts the
// generated function after the vertex shader
void MeshGraphVertex(VertexShaderInput input, inout ObjectVertex v, float4x4 world, float32_t3x3 worldInverseTranspose, uint instanceId, out float32_t2 outShellData);
#endif

// Every object vertex shader calls this after skinning: moves the vertex by shell extrusion + graph Vertex offset, if any
ObjectVertex ApplyMeshGraphOffset(VertexShaderInput input, ObjectVertex v, float4x4 world, float32_t3x3 worldInverseTranspose, uint instanceId, out float32_t2 outShellData)
{
    outShellData = float32_t2(0.0f, 0.0f);
#ifdef RIZE_MESH_GRAPH_VERTEX
    MeshGraphVertex(input, v, world, worldInverseTranspose, instanceId, outShellData);
#endif
    return v;
}

// Instanced draws have no bones
ObjectVertex StaticVertex(VertexShaderInput input)
{
    ObjectVertex v;
    v.position = input.position;
    v.normal = input.normal;
    v.tangent = input.tangent;
    return v;
}

// Transforms an object-space tangent into world space without normalizing a zero tangent (avoids NaN)
float32_t4 TransformWorldTangent(float32_t4 objectTangent, float32_t4x4 world)
{
    const float32_t3 worldT = mul(objectTangent.xyz, (float32_t3x3)world);
    const float32_t lenSq = dot(worldT, worldT);
    if (lenSq > 1e-10f)
    {
        return float32_t4(worldT * rsqrt(lenSq), objectTangent.w);
    }
    return float32_t4(0.0f, 0.0f, 0.0f, 0.0f);
}
