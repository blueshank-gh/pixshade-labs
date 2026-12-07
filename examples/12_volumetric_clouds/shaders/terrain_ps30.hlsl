float4 cSun : register(c0);
float4 cTerrain : register(c1);

struct PS_INPUT
{
    float3 world : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float2 uv : TEXCOORD2;
    float dist : TEXCOORD3;
};

float4 main(const PS_INPUT input) : COLOR
{
    float3 n = normalize(input.normal);
    float3 sunDir = normalize(cSun.xyz);
    float diffuse = saturate(dot(n, sunDir));

    float3 ambient = float3(0.40f, 0.47f, 0.60f) * cTerrain.w;
    float3 sunColor = cTerrain.rgb * cSun.w;
    float3 low = float3(0.24f, 0.27f, 0.20f);
    float3 high = float3(0.42f, 0.44f, 0.32f);
    float3 albedo = lerp(low, high, saturate(input.world.z / 130.0f));

    float grain = frac(sin(dot(input.world.xy, float2(12.9898f, 78.233f))) * 43758.5453f);
    albedo *= 0.82f + 0.18f * grain;

    float3 color = albedo * (ambient + sunColor * diffuse);
    float3 fogColor = float3(0.72f, 0.58f, 0.52f);
    float fog = saturate((input.dist - 700.0f) / 2200.0f);
    color = lerp(color, fogColor, fog * fog);
    return float4(color, 1.0f);
}
