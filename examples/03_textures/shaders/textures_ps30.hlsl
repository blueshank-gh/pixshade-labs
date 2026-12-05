sampler2D s0 : register(s0);
sampler2D s1 : register(s1);

struct PS_INPUT
{
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
};

float4 main(const PS_INPUT input) : COLOR
{
    float4 checker = tex2D(s0, input.uv);
    float4 uvmap = tex2D(s1, input.uv);
    float3 normal = normalize(input.normal);
    float light = saturate(dot(normal, normalize(float3(0.4f, 0.8f, 0.2f))) * 0.5f + 0.5f);
    float3 base = lerp(checker.rgb, uvmap.rgb, 0.4f);
    base *= 0.35f + 0.65f * light;
    return float4(base, 1.0f);
}
