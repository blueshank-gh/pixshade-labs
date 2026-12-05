struct PS_INPUT
{
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
};

float4 cBase : register(c0);

float4 main(const PS_INPUT input) : COLOR
{
    float3 normal = normalize(input.normal);
    float light = saturate(dot(normal, normalize(float3(0.4f, 0.8f, 0.2f))) * 0.5f + 0.5f);
    float3 base = lerp(float3(0.035f, 0.055f, 0.095f), float3(cBase.x, cBase.y, cBase.z), light);
    float stripe = 0.5f + 0.5f * sin((input.uv.x + input.uv.y) * 24.0f);
    base += float3(0.02f, 0.05f, 0.08f) * stripe;
    return float4(base, 1.0f);
}

