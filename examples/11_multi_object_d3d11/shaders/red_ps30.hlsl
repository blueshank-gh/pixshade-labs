struct PS_INPUT
{
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
};

float4 main(const PS_INPUT input) : SV_TARGET
{
    float3 normal = normalize(input.normal);
    float light = saturate(dot(normal, normalize(float3(0.4f, 0.8f, 0.2f))) * 0.5f + 0.5f);
    float3 base = lerp(float3(0.16f, 0.02f, 0.02f), float3(0.95f, 0.22f, 0.18f), light);
    return float4(base, 1.0f);
}
