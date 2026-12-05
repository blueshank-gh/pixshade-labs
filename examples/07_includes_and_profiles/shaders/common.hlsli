#ifndef PSL_COMMON_HLSLI
#define PSL_COMMON_HLSLI

#ifndef PSL_TINT
#define PSL_TINT float3(0.9f, 0.6f, 0.3f)
#endif

struct VS_INPUT
{
    float4 pos : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

struct VS_OUTPUT
{
    float4 pos : POSITION;
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
};

struct PS_INPUT
{
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
};

float4x4 cModelViewProj : register(c4);

VS_OUTPUT vs_main(const VS_INPUT input)
{
    VS_OUTPUT output;
    output.pos = mul(float4(input.pos.xyz, 1.0f), cModelViewProj);
    output.normal = input.normal;
    output.uv = input.uv;
    return output;
}

float4 psl_shade(float3 normal, float2 uv)
{
    float3 n = normalize(normal);
    float light = saturate(dot(n, normalize(float3(0.4f, 0.8f, 0.2f))) * 0.5f + 0.5f);
    float stripe = 0.5f + 0.5f * sin((uv.x + uv.y) * 24.0f);
    float3 base = lerp(float3(0.04f, 0.06f, 0.10f), PSL_TINT, light);
    base += float3(0.02f, 0.04f, 0.06f) * stripe;
    return float4(base, 1.0f);
}

#endif
