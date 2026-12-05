float4 cTime : register(c0);
float4 cSpin : register(c1);

struct PS_INPUT
{
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
};

float4 main(const PS_INPUT input) : COLOR
{
    float3 normal = normalize(input.normal);
    float light = saturate(dot(normal, normalize(float3(0.4f, 0.8f, 0.2f))) * 0.5f + 0.5f);
    float2 centered = input.uv * 2.0f - 1.0f;
    float ring = 0.5f + 0.5f * sin(length(centered) * 18.0f - cTime.x * 2.0f);
    float3 base = lerp(float3(0.04f, 0.05f, 0.10f), float3(0.35f, 0.62f, 0.92f), light);
    base += float3(0.15f, 0.35f, 0.55f) * ring * 0.18f;
    base = lerp(base, cSpin.rgb, saturate(cSpin.w) * 0.35f);
    return float4(base, 1.0f);
}
