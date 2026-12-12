struct VertexShaderOutput
{
    float32_t4 position : SV_POSITION;
    float32_t2 texcoord : TEXCOORD0;
    float32_t3 normal : NORMAL0;
    float32_t3 worldPosition : TEXCOORD1;
    float32_t4 tangent : TANGENT0;
    float32_t2 shellData : TEXCOORD2; // Ticket 23: x = shellLayer (0..1, 0 = base), y = shellIndex (0..layers-1)
};