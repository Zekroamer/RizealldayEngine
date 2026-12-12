struct VertexShaderOutput
{
    float32_t4 position : SV_POSITION;
    float32_t2 texcoord : TEXCOORD0;
    float32_t3 normal : NORMAL0;
    float32_t3 worldPosition : TEXCOORD1;
    float32_t4 tangent : TANGENT0;
    float32_t2 shellData : TEXCOORD2; // Ticket 23: x = shellLayer (0..1, 0 = base), y = shellIndex (0..layers-1)
    float32_t4 currClip : TEXCOORD3;  // Ticket 25: current unjittered clip-space position
    float32_t4 prevClip : TEXCOORD4;  // Ticket 25: previous unjittered clip-space position
};

// Returns UV-space screen velocity (currUv - prevUv), so prevUv = currUv - motion.
float32_t2 ComputeScreenMotion(float32_t4 currClip, float32_t4 prevClip)
{
    if (abs(currClip.w) <= 1e-5f || abs(prevClip.w) <= 1e-5f)
    {
        return float32_t2(0.0f, 0.0f);
    }
    const float32_t2 currNdc = currClip.xy / currClip.w;
    const float32_t2 prevNdc = prevClip.xy / prevClip.w;
    const float32_t2 currUv = float32_t2(currNdc.x * 0.5f + 0.5f, 0.5f - currNdc.y * 0.5f);
    const float32_t2 prevUv = float32_t2(prevNdc.x * 0.5f + 0.5f, 0.5f - prevNdc.y * 0.5f);
    return currUv - prevUv;
}