#define GLOW_SCALE 1.12f

struct VS_INPUT
{
    float4 pos : POSITION;
    float3 normal : NORMAL;
};

struct VS_OUTPUT
{
    float4 pos : POSITION;
    float3 normal : TEXCOORD0;
    float3 view_dir : TEXCOORD1;
};

float4x4 cModelViewProj : register(c4);
float4 cEye : register(c2);

VS_OUTPUT main(const VS_INPUT input)
{
    VS_OUTPUT output;
    float3 expanded = input.pos.xyz * GLOW_SCALE;
    output.pos = mul(float4(expanded, 1.0f), cModelViewProj);
    output.normal = normalize(input.normal);
    output.view_dir = cEye.xyz - expanded;
    return output;
}
