#include "Object3d.hlsli"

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

struct PixelShaderOutput
{
    float32_t4 color : SV_TARGET0;
#ifdef RIZE_SCENE_MRT
    float32_t4 normal : SV_TARGET1;
    float32_t4 ambient : SV_TARGET2;
    float32_t2 motion : SV_TARGET3;
#endif
};

PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;
    output.color = gMaterial.outlineColor;
#ifdef RIZE_SCENE_MRT
    output.normal = float32_t4(0.0f, 0.0f, 0.0f, 0.0f);
    output.ambient = float32_t4(0.0f, 0.0f, 0.0f, 0.0f);
    output.motion = ComputeScreenMotion(input.currClip, input.prevClip);
#endif
    return output;
}
