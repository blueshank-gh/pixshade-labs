cbuffer Engine : register(b0)
{
    float4 c[224];
};

Texture2D scene_texture : register(t0);
Texture2D depth_texture : register(t1);
SamplerState scene_sampler : register(s0);
SamplerState depth_sampler : register(s1);

struct PS_INPUT
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

float4 main(PS_INPUT input) : SV_TARGET
{
    float3 scene_color = scene_texture.Sample(scene_sampler, input.uv).rgb;
    float normalized_depth = depth_texture.Sample(depth_sampler, input.uv).r;

    float4 fog_color = c[0];
    float4 fog_context0 = c[1];
    float fog_mode = c[2].x;
    float3 eye = c[10].xyz;
    float4x4 inv_view_proj = float4x4(c[15], c[16], c[17], c[18]);

    float near_distance = max(fog_context0.x, 0.0f);
    float far_distance = max(fog_context0.y, near_distance + 0.0001f);
    float density = max(fog_context0.z, 0.0f);
    float max_density = saturate(fog_context0.w);

    float2 ndc = input.uv * 2.0f - 1.0f;
    float4 world = mul(float4(ndc, normalized_depth, 1.0f), inv_view_proj);
    world /= world.w;
    float distance = length(world.xyz - eye);
    float range = max(far_distance - near_distance, 0.0001f);
    float t = saturate((distance - near_distance) / range);

    float fog;
    if (fog_mode < 0.5f)
    {
        fog = t;
    }
    else
    {
        float e = density * max(distance - near_distance, 0.0f);
        fog = (fog_mode < 1.5f) ? (1.0f - exp(-e)) : (1.0f - exp(-e * e));
    }

    fog = saturate(min(fog, max_density));
    return float4(lerp(scene_color, fog_color.rgb, fog), 1.0f);
}
