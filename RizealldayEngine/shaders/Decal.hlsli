cbuffer DecalConstants : register(b0)
{
    float4x4 gViewProjection;
    float4x4 gInverseViewProjection;
    float4x4 gWorld;
    float4x4 gInverseWorld;
    float4x4 gInverseView;
    float4 gColor;
    float4 gCameraPosAndRoughness; // xyz = camera world position, w = roughness
    float2 gTargetSize;
    float gEdgeFade;       // part of the box height where the decal fades, towards its top and bottom
    float gAngleFadeCos;   // cos(cutoffAngle): surfaces steeper than this fade to 0
    float gAngleStartCos;  // cos(max(cutoffAngle - 15 deg, 0)): where angle fade begins
    uint gFlags;           // bit 0 = lit, bit 1 = hasNormalMap
    float2 gPad;
};

struct DecalVSOutput
{
    float4 position : SV_POSITION;
};
