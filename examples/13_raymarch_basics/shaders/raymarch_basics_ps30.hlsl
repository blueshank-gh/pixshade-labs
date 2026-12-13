float4 cControls : register(c0);
float4 cTime : register(c1);

static const int MAX_STEPS = 96;
static const int MAX_SHADOW_STEPS = 24;

struct PS_INPUT
{
    float3 ro : TEXCOORD0;
    float3 rd : TEXCOORD1;
};

float3 sun_direction()
{
    return normalize(float3(0.55f, -0.55f, 0.63f));
}

float3 sphere_center()
{
    return float3(0.35f * sin(cTime.x * 0.7f), 0.0f, 1.05f + 0.12f * sin(cTime.x * 0.9f));
}

float distance_to_scene(float3 p)
{
    float sphere = length(p - sphere_center()) - 0.9f;
    return min(sphere, p.z);
}

float3 scene_normal(float3 p)
{
    const float e = 0.002f;
    float3 dx = float3(e, 0.0f, 0.0f);
    float3 dy = float3(0.0f, e, 0.0f);
    float3 dz = float3(0.0f, 0.0f, e);
    return normalize(float3(
        distance_to_scene(p + dx) - distance_to_scene(p - dx),
        distance_to_scene(p + dy) - distance_to_scene(p - dy),
        distance_to_scene(p + dz) - distance_to_scene(p - dz)));
}

float ambient_occlusion(float3 p, float3 n)
{
    float occlusion = 0.0f;
    float weight = 1.0f;
    [unroll]
    for (int i = 0; i < 4; i++)
    {
        float h = 0.012f + 0.055f * (float)i;
        float d = distance_to_scene(p + n * h);
        occlusion += max(h - d, 0.0f) * weight;
        weight *= 0.62f;
    }
    return saturate(1.0f - 2.2f * occlusion);
}

float soft_shadow(float3 p, float3 l, int steps)
{
    float result = 1.0f;
    float t = 0.03f;
    [loop]
    for (int i = 0; i < MAX_SHADOW_STEPS; i++)
    {
        if (i >= steps)
        {
            break;
        }
        float h = distance_to_scene(p + l * t);
        result = min(result, 9.0f * h / max(t, 0.0001f));
        if (result < 0.02f)
        {
            break;
        }
        t += clamp(h, 0.03f, 0.22f);
        if (t > 6.0f)
        {
            break;
        }
    }
    result = saturate(result);
    return result * result * (3.0f - 2.0f * result);
}

float3 heatmap(float x)
{
    x = saturate(x);
    float3 color = lerp(float3(0.02f, 0.02f, 0.08f), float3(0.0f, 0.45f, 1.0f), saturate(x * 2.2f));
    color = lerp(color, float3(1.0f, 0.85f, 0.15f), saturate((x - 0.45f) * 2.0f));
    color = lerp(color, float3(1.0f, 0.08f, 0.03f), saturate((x - 0.78f) * 4.5f));
    return color;
}

float3 sky_color(float3 rd)
{
    float3 sunDir = sun_direction();
    float up = saturate(rd.z);
    float3 sky = lerp(float3(0.12f, 0.16f, 0.22f), float3(0.20f, 0.38f, 0.64f), pow(up, 0.65f));
    float mu = saturate(dot(rd, sunDir));
    sky += float3(1.0f, 0.62f, 0.28f) * pow(mu, 10.0f) * 0.06f;
    sky += float3(1.0f, 0.88f, 0.65f) * pow(mu, 420.0f) * 2.0f;
    return sky;
}

float4 main(const PS_INPUT input) : COLOR
{
    float3 ro = input.ro;
    float3 rd = normalize(input.rd);

    int maxSteps = (int)clamp(cControls.x, 4.0f, 96.0f);
    float stepScale = clamp(cControls.y, 0.35f, 2.0f);
    int shadowSteps = cControls.w > 0.5f ? 16 : 0;

    float t = 0.06f;
    int steps = 0;
    bool hit = false;
    [loop]
    for (int i = 0; i < MAX_STEPS; i++)
    {
        if (i >= maxSteps)
        {
            break;
        }
        steps = i + 1;
        float3 p = ro + rd * t;
        float d = distance_to_scene(p);
        if (d < 0.0012f * (1.0f + t))
        {
            hit = true;
            break;
        }
        t += max(d * stepScale, 0.004f);
        if (t > 42.0f)
        {
            break;
        }
    }

    if (cControls.z > 0.5f)
    {
        float cost = saturate((float)steps / (float)maxSteps);
        float3 color = heatmap(cost);
        if (!hit && steps < maxSteps)
        {
            color *= 0.35f;
        }
        return float4(color, 1.0f);
    }

    if (!hit)
    {
        return float4(sky_color(rd), 1.0f);
    }

    float3 p = ro + rd * t;
    float3 n = scene_normal(p);
    float3 sunDir = sun_direction();
    float diffuse = saturate(dot(n, sunDir));
    float shadow = shadowSteps > 0 ? soft_shadow(p + n * 0.003f, sunDir, shadowSteps) : 1.0f;
    float ao = ambient_occlusion(p, n);

    bool onSphere = (length(p - sphere_center()) - 0.9f) < 0.01f;
    float3 albedo;
    if (onSphere)
    {
        albedo = float3(0.92f, 0.40f, 0.18f);
    }
    else
    {
        float check = fmod(floor(p.x * 1.6f) + floor(p.y * 1.6f), 2.0f);
        albedo = lerp(float3(0.10f, 0.115f, 0.13f), float3(0.19f, 0.21f, 0.23f), step(0.0f, check));
    }

    float3 ambient = float3(0.22f, 0.28f, 0.40f) * (0.40f + 0.60f * ao);
    float3 lit = albedo * (ambient + float3(1.10f, 0.92f, 0.74f) * diffuse * shadow);

    float3 viewDir = -rd;
    float3 halfDir = normalize(sunDir + viewDir);
    float spec = pow(saturate(dot(n, halfDir)), 48.0f) * shadow * (onSphere ? 0.55f : 0.15f);
    lit += float3(1.0f, 0.88f, 0.70f) * spec;

    float rim = pow(saturate(1.0f - dot(n, viewDir)), 3.0f) * (onSphere ? 0.35f : 0.0f);
    lit += float3(0.40f, 0.62f, 0.95f) * rim;

    float haze = saturate((t - 5.0f) / 22.0f);
    lit = lerp(lit, sky_color(rd), haze * 0.85f);

    return float4(lit, 1.0f);
}
