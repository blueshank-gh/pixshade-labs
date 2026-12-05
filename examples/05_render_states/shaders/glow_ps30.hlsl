float4 cGlow : register(c0);

struct PS_INPUT
{
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
};

float4 main(const PS_INPUT input) : COLOR
{
    float2 p = input.uv * 2.0f - 1.0f;
    float radius = saturate(1.0f - length(p));
    float glow = pow(radius, 3.0f);
    float3 color = cGlow.rgb * glow;
    float alpha = saturate(glow * cGlow.a);
    return float4(color, alpha);
}
