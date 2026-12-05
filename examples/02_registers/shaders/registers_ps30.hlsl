float4 cTint : register(c0);
float4 cParams : register(c1);

struct PS_INPUT
{
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
};

float4 main(const PS_INPUT input) : COLOR
{
    float3 normal = normalize(input.normal);
    float light = saturate(dot(normal, normalize(float3(0.4f, 0.8f, 0.2f))) * 0.5f + 0.5f);
    float pulse = 0.5f + 0.5f * sin(cParams.w);
    float3 base = cTint.rgb * (0.35f + 0.65f * light);
    base += float3(0.08f, 0.16f, 0.28f) * pulse;
    float bands = 0.5f + 0.5f * sin((input.uv.x + input.uv.y) * 18.0f + cParams.x);
    base += cTint.rgb * bands * 0.08f;
    return float4(base, 1.0f);
}
