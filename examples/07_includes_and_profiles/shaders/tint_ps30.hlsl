#include "common.hlsli"

float4 ps_main(const PS_INPUT input) : COLOR
{
    return psl_shade(input.normal, input.uv);
}
