#define GLOW_SCALE 1.12f

struct PS_INPUT
{
    float3 normal : TEXCOORD0;
    float3 view_dir : TEXCOORD1;
};

float4 cGlow : register(c0);

float4 main(const PS_INPUT input) : COLOR
{
    float3 normal = normalize(input.normal);
    float3 view_dir = normalize(input.view_dir);
    float facing = saturate(dot(normal, view_dir));
    float inner = sqrt(1.0f - 1.0f / (GLOW_SCALE * GLOW_SCALE));
    float band = saturate((inner - facing) / inner);
    float glow = step(facing, inner) * pow(1.0f - band, 2.0f);
    return float4(cGlow.rgb, glow);
}
