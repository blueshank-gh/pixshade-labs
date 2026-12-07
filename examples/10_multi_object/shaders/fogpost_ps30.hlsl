sampler2D sScene : register(s0);
sampler2D sDepth : register(s1);

float4 cFogColor : register(c0);
// x = Fog Near
// y = Fog Far
// z = Fog Density
// w = Fog Max Density
float4 cFogContext0 : register(c1);
// x = Fog Mode (0 linear, 1 exp, 2 exp2)
// y = Fog Radial Strength
float4 cFogContext1 : register(c2);
float4 cPostCamera : register(c223);

float4 main(float2 uv : TEXCOORD0) : COLOR
{
    float3 scene_color = tex2D(sScene, uv).rgb;
    float normalized_depth = tex2D(sDepth, uv).r;

    float near_distance = max(cFogContext0.x, 0.0f);
    float far_distance = max(cFogContext0.y, near_distance + 0.0001f);
    float density = max(cFogContext0.z, 0.0f);
    float max_density = saturate(cFogContext0.w);
    float mode = cFogContext1.x;
    float radial_strength = max(cFogContext1.y, 0.0f);

    float distance = normalized_depth * cPostCamera.y;
    float range = max(far_distance - near_distance, 0.0001f);
    float t = saturate((distance - near_distance) / range);

    float fog;
    if (mode < 0.5f)
    {
        fog = t;
    }
    else
    {
        float e = density * max(distance - near_distance, 0.0f);
        fog = (mode < 1.5f) ? (1.0f - exp(-e)) : (1.0f - exp(-e * e));
    }

    float2 screen = uv * 2.0f - 1.0f;
    screen.x *= cPostCamera.w;
    float radial = saturate(length(screen));
    fog *= (1.0f + radial_strength * radial * radial);

    fog = saturate(min(fog, max_density));
    return float4(lerp(scene_color, cFogColor.rgb, fog), 1.0f);
}

