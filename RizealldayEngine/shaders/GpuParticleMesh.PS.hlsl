// Model particles: texture x colour, lit by one directional light and a soft ambient (not the scene's light list)
#define RIZE_MESH_PARTICLE_PS
#include "GpuParticleMesh.hlsli"

Texture2D<float4> gTexture : register(t1);
SamplerState gWrapSampler : register(s1);

float4 main(MeshParticleVSOutput input) : SV_TARGET0
{
    const float3 n = normalize(input.normal);
    const float3 toLight = normalize(gLightDirection);
    // Two-sided: the side facing away from the light still gets the ambient, the lit side up to full
    const float lit = 0.35f + 0.65f * saturate(dot(n, toLight));
    const float4 colour = gTexture.Sample(gWrapSampler, input.uv) * input.color;
    return float4(colour.rgb * lit, colour.a);
}
