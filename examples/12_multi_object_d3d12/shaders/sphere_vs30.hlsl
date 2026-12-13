cbuffer Engine : register(b0)
{
    float4 c[256];
};

struct VS_INPUT
{
    float3 pos : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

struct VS_OUTPUT
{
    float4 pos : SV_POSITION;
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
};

VS_OUTPUT main(const VS_INPUT input)
{
    float4x4 mvp = float4x4(c[4], c[5], c[6], c[7]);
    VS_OUTPUT output;
    output.pos = mul(float4(input.pos, 1.0f), mvp);
    output.normal = input.normal;
    output.uv = input.uv;
    return output;
}
