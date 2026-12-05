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
    float4 color : COLOR0;
};

float4x4 cModelViewProj : register(c4);

VS_OUTPUT main(const VS_INPUT input)
{
    VS_OUTPUT output;
    output.pos = mul(float4(input.pos.xyz, 1.0f), cModelViewProj);
    output.normal = input.normal;
    output.uv = input.uv;
    output.color = input.color;
    return output;
}
