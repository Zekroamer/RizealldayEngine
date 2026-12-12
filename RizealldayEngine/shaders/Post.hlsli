// Shared by the post-process passes and by screen effects: #include "Post.hlsli" and write
//   float4 main(PostVSOutput input) : SV_TARGET
// A screen effect reads the HDR scene and returns the HDR scene. Set its parameters from a script with SetScreenEffect.
struct PostVSOutput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

cbuffer PostConstants : register(b0)
{
    float gExposure;
    float gContrast;
    float gSaturation;
    float gVignette;
    float3 gTint;
    float gLetterbox;
    float gBloomIntensity;
    float gBloomThreshold;
    uint gFlags; // 1 = enabled, 2 = tone mapping, 4 = bloom, 8 = ambient occlusion, 16 = fog, 256 = auto exposure, 512 = diffusion, 1024 = AO ambient only (composite only)
    float gTime; // game time in seconds
    float2 gTexelSize;
    float gEffectIntensity; // screen effects: how much of the effect shows (0..1)
    float gEffectWipe;      // screen effects: before / after wipe, the effect shows from this screen x (0 = everywhere)
    uint gEffectPass;       // screen effects run N times (a graph's Passes): this pass, 0..N-1
    uint gEffectPassCount;
    float2 gEffectPad;
    float4 gParams[8]; // SetScreenEffect parameters (scripts set the first 4)
    float4 gCameraPos;     // xyz = camera world position, w = 1 if orthographic else 0
    float4 gCameraForward; // xyz = camera world forward (unit), w = nearClip
    float4 gSunDirection;  // xyz = unit direction toward sun (-dirLight.direction), w = farClip
    float4 gSunScreen;     // xy = sun screen UV (0..1), z = sunVisible (0..1), w = unused
    float4x4 gInvViewProj; // inverse view-projection for world position reconstruction
};

Texture2D<float4> gScene : register(t0); // HDR scene (effects) / source of this pass
Texture2D<float4> gBloom : register(t1);
Texture2D<float> gDepth : register(t2); // 0 near .. 1 far
Texture2D<float> gOcclusion : register(t3); // ambient occlusion (composite only)
SamplerState gLinearSampler : register(s0);
SamplerState gPointSampler : register(s1);
SamplerState gWrapSampler : register(s2);  // linear, repeat
Texture2D<float4> gEffectInput : register(t8); // screen effects: the picture before the effect's first pass

// Contiguous per-view textures table (root parameter 10, ViewTextures)
Texture2D<float4> gViewNormals : register(t0, space1);
Texture2D<float4> gViewAmbient : register(t1, space1);
Texture2D<float4> gViewOpaqueColor : register(t2, space1);
Texture2D<float>  gViewOpaqueDepth : register(t3, space1);
Texture2D<float>  gViewCharacterDepth : register(t4, space1);
Texture2D<float4> gViewHistoryColor : register(t5, space1);
Texture2D<float2> gViewMotionVectors : register(t6, space1);
Texture2D<float4> gViewSpare : register(t7, space1);

// How much of a screen effect shows at this pixel: lerp(scene, effect, EffectAmount(uv)) at the end of an effect
float EffectAmount(float2 uv)
{
    return uv.x < gEffectWipe ? 0.0f : saturate(gEffectIntensity);
}
