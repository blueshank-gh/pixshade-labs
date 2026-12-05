#include "common.hlsli"

float4 cTime : register(c0);

float4 ps_main(const PS_INPUT input) : COLOR
{
    float4 color = psl_shade(input.normal, input.uv);
    float pulse = 0.5f + 0.5f * sin(input.uv.y * 36.0f + cTime.x * 2.0f);
    return float4(color.rgb * (0.6f + 0.4f * pulse), 1.0f);
}
