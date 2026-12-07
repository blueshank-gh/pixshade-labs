float4x4 cModelViewProj : register(c4);
float4 cEye : register(c2);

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
    float3 ro : TEXCOORD0;
    float3 rd : TEXCOORD1;
};

VS_OUTPUT main(const VS_INPUT input)
{
    VS_OUTPUT output;
    output.pos = mul(float4(input.pos.xyz, 1.0f), cModelViewProj);
    output.ro = cEye.xyz;
    output.rd = input.pos.xyz - cEye.xyz;
    return output;
}
