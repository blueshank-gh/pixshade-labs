sampler2D sClouds : register(s0);

float4 cCloudControls : register(c0);
float4 cCloudWind : register(c1);
float4 cCloudSun : register(c2);
float4 cCloudColor : register(c3);

static const float CLOUD_BASE = 240.0f;
static const float CLOUD_TOP = 760.0f;
static const float MAX_MARCH = 3400.0f;
static const int MAX_STEPS = 96;
static const int MAX_LIGHT_STEPS = 8;

struct PS_INPUT
{
    float3 ro : TEXCOORD0;
    float3 rd : TEXCOORD1;
};

float4 cloud_at(float2 uv)
{
    return tex2Dlod(sClouds, float4(uv, 0.0f, 0.0f));
}

float2 wind_offset()
{
    return cCloudWind.xy * cCloudWind.z;
}

float3 wind_world()
{
    return float3(cCloudWind.x, cCloudWind.y, 0.0f) * cCloudWind.z * 4000.0f;
}

float hash31(float3 p)
{
    p = frac(p * 0.1031f);
    p += dot(p, p.yzx + 33.33f);
    return frac((p.x + p.y) * p.z);
}

float noise3(float3 p)
{
    float3 i = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0f - 2.0f * f);

    float n000 = hash31(i + float3(0.0f, 0.0f, 0.0f));
    float n100 = hash31(i + float3(1.0f, 0.0f, 0.0f));
    float n010 = hash31(i + float3(0.0f, 1.0f, 0.0f));
    float n110 = hash31(i + float3(1.0f, 1.0f, 0.0f));
    float n001 = hash31(i + float3(0.0f, 0.0f, 1.0f));
    float n101 = hash31(i + float3(1.0f, 0.0f, 1.0f));
    float n011 = hash31(i + float3(0.0f, 1.0f, 1.0f));
    float n111 = hash31(i + float3(1.0f, 1.0f, 1.0f));

    float nx00 = lerp(n000, n100, f.x);
    float nx10 = lerp(n010, n110, f.x);
    float nx01 = lerp(n001, n101, f.x);
    float nx11 = lerp(n011, n111, f.x);
    float nxy0 = lerp(nx00, nx10, f.y);
    float nxy1 = lerp(nx01, nx11, f.y);
    return lerp(nxy0, nxy1, f.z);
}

float fbm3(float3 p)
{
    float value = noise3(p) * 0.50f;
    value += noise3(p * 2.03f + 17.1f) * 0.27f;
    value += noise3(p * 4.11f + 9.7f) * 0.15f;
    value += noise3(p * 8.13f + 4.3f) * 0.08f;
    return value;
}

float fbm_light(float3 p)
{
    return noise3(p) * 0.65f + noise3(p * 2.03f + 17.1f) * 0.35f;
}

float height_profile(float z)
{
    float h = (z - CLOUD_BASE) / (CLOUD_TOP - CLOUD_BASE);
    return smoothstep(0.0f, 0.10f, h) * (1.0f - smoothstep(0.70f, 1.0f, h));
}

float coverage_mask(float value)
{
    float coverage = cCloudControls.z;
    float d = saturate((value - coverage) / max(1.0f - coverage, 0.10f));
    return d * d * (3.0f - 2.0f * d);
}

float large_scale(float3 p)
{
    float2 uv = p.xy * 0.00035f + wind_offset() * 0.4f;
    return cloud_at(uv).g;
}

float sample_density(float3 p)
{
    float3 q = (p + wind_world()) * 0.0028f;
    q.z *= 1.7f;
    float erosion = noise3(q * 7.0f + 13.0f);
    float shaped = fbm3(q) * 0.72f + large_scale(p) * 0.22f + erosion * 0.06f;
    return coverage_mask(shaped) * height_profile(p.z) * cCloudControls.w;
}

float sample_density_light(float3 p)
{
    float3 q = (p + wind_world()) * 0.0028f;
    q.z *= 1.7f;
    float shaped = fbm_light(q) * 0.78f + large_scale(p) * 0.22f;
    return coverage_mask(shaped) * height_profile(p.z) * cCloudControls.w;
}

float henyey_greenstein(float mu, float g)
{
    float g2 = g * g;
    return (1.0f - g2) / pow(max(1.0f + g2 - 2.0f * g * mu, 0.0001f), 1.5f);
}

float cloud_light(float3 p, float3 sunDir)
{
    int lightSteps = (int)clamp(cCloudControls.y, 0.0f, 8.0f);
    if (lightSteps <= 0)
    {
        return 1.0f;
    }

    float optical = 0.0f;
    float stepLen = 45.0f;
    [loop]
    for (int j = 0; j < MAX_LIGHT_STEPS; j++)
    {
        if (j >= lightSteps)
        {
            break;
        }
        float3 q = p + sunDir * (stepLen * ((float)j + 0.5f));
        optical += sample_density_light(q) * stepLen;
    }
    return exp(-optical * 0.035f);
}

bool cloud_slab(float3 ro, float3 rd, out float t0, out float t1)
{
    if (abs(rd.z) < 1.0e-5f)
    {
        t0 = 0.0f;
        t1 = MAX_MARCH;
        return ro.z >= CLOUD_BASE && ro.z <= CLOUD_TOP;
    }

    float a = (CLOUD_BASE - ro.z) / rd.z;
    float b = (CLOUD_TOP - ro.z) / rd.z;
    t0 = min(a, b);
    t1 = max(a, b);
    return t1 > 0.0f;
}

float3 sky_color(float3 rd, float3 sunDir)
{
    float up = saturate(rd.z);
    float3 horizon = float3(0.72f, 0.58f, 0.52f);
    float3 zenith = float3(0.12f, 0.24f, 0.50f);
    float3 sky = lerp(horizon, zenith, pow(up, 0.55f));

    float mu = saturate(dot(rd, sunDir));
    sky += float3(1.0f, 0.50f, 0.20f) * pow(mu, 10.0f) * 0.10f;
    sky += float3(1.0f, 0.75f, 0.45f) * pow(mu, 2000.0f) * 1.0f;
    return sky;
}

float3 heatmap(float x)
{
    x = saturate(x);
    float3 color = lerp(float3(0.02f, 0.02f, 0.08f), float3(0.0f, 0.45f, 1.0f), saturate(x * 2.2f));
    color = lerp(color, float3(1.0f, 0.85f, 0.15f), saturate((x - 0.45f) * 2.0f));
    color = lerp(color, float3(1.0f, 0.08f, 0.03f), saturate((x - 0.78f) * 4.5f));
    return color;
}

float4 main(const PS_INPUT input) : COLOR
{
    float3 rd = normalize(input.rd);
    float3 ro = input.ro;
    float3 sunDir = normalize(cCloudSun.xyz);
    float3 sky = sky_color(rd, sunDir);

    int steps = (int)clamp(cCloudControls.x, 4.0f, 96.0f);
    int lightSteps = (int)clamp(cCloudControls.y, 0.0f, 8.0f);
    int used = 0;
    int lightUsed = 0;
    float3 scatter = float3(0.0f, 0.0f, 0.0f);
    float transmittance = 1.0f;

    float t0;
    float t1;
    if (cloud_slab(ro, rd, t0, t1))
    {
        t0 = max(t0, 1.0f);
        t1 = min(t1, MAX_MARCH);
        float span = t1 - t0;
        if (span > 0.0f)
        {
            float stepLen = span / (float)steps;
            float phase = henyey_greenstein(dot(rd, sunDir), cCloudColor.w);
            float3 tint = cCloudColor.rgb;

            [loop]
            for (int i = 0; i < MAX_STEPS; i++)
            {
                if (i >= steps)
                {
                    break;
                }
                if (transmittance < 0.02f)
                {
                    break;
                }

                float3 p = ro + rd * (t0 + ((float)i + 0.5f) * stepLen);
                float density = sample_density(p);
                used = i + 1;

                if (density > 0.002f)
                {
                    lightUsed += lightSteps;
                    float shadow = cloud_light(p, sunDir);
                    float sunTerm = cCloudSun.w * shadow * (0.45f + phase * 0.55f);
                    float3 ambientTerm = float3(0.28f, 0.38f, 0.58f) * 0.38f;
                    float extinction = density * stepLen * 0.016f;
                    float alpha = 1.0f - exp(-extinction);
                    scatter += transmittance * (tint * sunTerm + ambientTerm) * alpha;
                    transmittance *= 1.0f - alpha;
                }
            }
        }
    }

    float horizonFade = smoothstep(0.0f, 0.12f, abs(rd.z));
    float3 color = scatter * horizonFade + sky * (1.0f - (1.0f - transmittance) * horizonFade);
    color = 1.0f - exp(-color * 1.6f);

    if (cCloudWind.w > 0.5f)
    {
        float total = (float)(used + lightUsed);
        float budget = (float)(steps * (1 + lightSteps));
        float cost = saturate(total / max(budget, 1.0f));
        return float4(heatmap(cost), 1.0f);
    }

    return float4(color, 1.0f);
}
