float4 cColor : register(c0);

struct PS_INPUT
{
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
    float4 color : COLOR0;
};

float4 main(const PS_INPUT input) : COLOR
{
    float3 normal = normalize(input.normal);
    float3 light_dir = normalize(float3(0.45f, 0.25f, 0.85f));
    float direct = saturate(dot(normal, light_dir) * 0.5f + 0.5f);
    float3 base = lerp(float3(0.06f, 0.05f, 0.10f), float3(cColor.x, cColor.y, cColor.z), direct);
    float2 grid = abs(frac(input.uv * 4.0f) - 0.5f);
    float grid_line = step(0.42f, max(grid.x, grid.y));
    base = lerp(base, float3(0.16f, 0.24f, 0.30f), grid_line * 0.30f);
    base *= input.color.rgb;
    return float4(base, 1.0f);
}
