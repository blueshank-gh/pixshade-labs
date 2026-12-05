#include "surfaces.h"

#include <algorithm>
#include <cmath>

namespace psl
{
    namespace
    {
        constexpr float kLightRange = 8.0f;
        constexpr float kSlopeRange = 1.5f;
        constexpr float kGradientRange = 0.2f;
        constexpr float kPackSteps = 62.0f;
        constexpr float kLift = 0.5f;
        constexpr float kSink = 0.35f;
        constexpr float kSinkDepth = 3.0f;

        float value_hash(int x, int y, int seed)
        {
            uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + static_cast<uint32_t>(seed) * 362437u;
            h = (h ^ (h >> 13)) * 1274126177u;
            h ^= h >> 16;
            return static_cast<float>(h & 0xFFFFFFu) / 16777215.0f;
        }

        float value_noise(float x, float y, int seed)
        {
            float ix = std::floor(x);
            float iy = std::floor(y);
            float fx = x - ix;
            float fy = y - iy;
            float ux = fx * fx * (3.0f - 2.0f * fx);
            float uy = fy * fy * (3.0f - 2.0f * fy);
            int ix0 = static_cast<int>(ix);
            int iy0 = static_cast<int>(iy);
            float a = value_hash(ix0, iy0, seed);
            float b = value_hash(ix0 + 1, iy0, seed);
            float c = value_hash(ix0, iy0 + 1, seed);
            float d = value_hash(ix0 + 1, iy0 + 1, seed);
            return lerp(lerp(a, b, ux), lerp(c, d, ux), uy);
        }

        float value_fbm(float x, float y, int seed, int octaves)
        {
            float sum = 0.0f;
            float amplitude = 0.5f;
            float total = 0.0f;
            float frequency = 1.0f;
            for (int i = 0; i < octaves; ++i)
            {
                sum += value_noise(x * frequency, y * frequency, seed + i * 131) * amplitude;
                total += amplitude;
                frequency *= 2.0f;
                amplitude *= 0.5f;
            }
            return total > 0.0f ? sum / total : 0.0f;
        }

        float lift_value(float amount)
        {
            return amount >= 0.0f ? kLift : amount / -kSink * kSinkDepth;
        }

        int quantize(float value, float range, float steps)
        {
            float t = (value + range) / (2.0f * range);
            t = std::clamp(t, 0.0f, 1.0f);
            return static_cast<int>(std::floor(t * steps + 0.5f));
        }

        uint32_t encode_light(const Vec3& light)
        {
            float r = std::sqrt(saturate(light.x / kLightRange));
            float g = std::sqrt(saturate(light.y / kLightRange));
            float b = std::sqrt(saturate(light.z / kLightRange));
            return pack_color(r, g, b, 1.0f);
        }

        void add_quad(Mesh& mesh, const MeshVertex& a, const MeshVertex& b, const MeshVertex& c, const MeshVertex& d)
        {
            uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
            mesh.vertices.push_back(a);
            mesh.vertices.push_back(b);
            mesh.vertices.push_back(c);
            mesh.vertices.push_back(d);
            mesh.indices.push_back(base + 0);
            mesh.indices.push_back(base + 1);
            mesh.indices.push_back(base + 2);
            mesh.indices.push_back(base + 0);
            mesh.indices.push_back(base + 2);
            mesh.indices.push_back(base + 3);
        }

        Mesh build_terrain(const SurfaceParams& params)
        {
            Mesh mesh;
            int grid = std::clamp(params.grid, 8, 512);
            int side = grid + 1;
            mesh.vertices.resize(static_cast<size_t>(side) * side);

            float half = params.size * 0.5f;
            float step = params.size / static_cast<float>(grid);
            float frequency = params.height_frequency;

            for (int y = 0; y <= grid; ++y)
            {
                for (int x = 0; x <= grid; ++x)
                {
                    float world_x = -half + static_cast<float>(x) * step;
                    float world_y = -half + static_cast<float>(y) * step;

                    float noise = value_fbm(world_x * frequency, world_y * frequency, params.height_seed, 4);
                    float ridge = std::abs(value_fbm(world_x * frequency * 0.35f, world_y * frequency * 0.35f, params.height_seed + 71, 3) - 0.5f);
                    float height = (noise - 0.5f) * 2.0f * params.height_amplitude + ridge * params.height_amplitude * 0.6f;

                    float amount_noise = value_fbm(world_x * 0.01f, world_y * 0.01f, params.height_seed + 313, 3);
                    float amount = std::clamp(params.amount + (amount_noise - 0.5f) * 2.0f * params.amount_variation, 0.0f, 1.0f);

                    size_t index = static_cast<size_t>(y) * side + x;
                    MeshVertex& vertex = mesh.vertices[index];
                    vertex.position = { world_x, world_y, height };
                    vertex.normal = { 0.0f, 0.0f, 1.0f };
                    vertex.uv = { amount, 0.0f };

                    if (params.vertex_light)
                    {
                        float dx = (value_fbm((world_x + step) * frequency, world_y * frequency, params.height_seed, 4) - noise)
                            * (2.0f * params.height_amplitude / std::max(step, 0.0001f));
                        float dy = (value_fbm(world_x * frequency, (world_y + step) * frequency, params.height_seed, 4) - noise)
                            * (2.0f * params.height_amplitude / std::max(step, 0.0001f));
                        Vec3 normal = normalize(Vec3(-dx * 0.25f, -dy * 0.25f, 1.0f));
                        float direct = std::max(dot(normal, normalize(params.sun_direction)), 0.0f);
                        Vec3 light = params.ambient_color + params.sun_color * (direct * params.sun_intensity);
                        vertex.color = encode_light(light);
                    }
                    else
                    {
                        vertex.color = encode_light(Vec3(1.0f, 1.0f, 1.0f));
                    }
                }
            }

            for (int y = 0; y < grid; ++y)
            {
                for (int x = 0; x < grid; ++x)
                {
                    uint32_t i00 = static_cast<uint32_t>(y) * side + x;
                    uint32_t i10 = i00 + 1;
                    uint32_t i01 = i00 + side;
                    uint32_t i11 = i01 + 1;
                    mesh.indices.push_back(i00);
                    mesh.indices.push_back(i10);
                    mesh.indices.push_back(i11);
                    mesh.indices.push_back(i00);
                    mesh.indices.push_back(i11);
                    mesh.indices.push_back(i01);
                }
            }

            std::vector<float> s0x(mesh.vertices.size(), 0.0f);
            std::vector<float> s0y(mesh.vertices.size(), 0.0f);
            std::vector<float> s1x(mesh.vertices.size(), 0.0f);
            std::vector<float> s1y(mesh.vertices.size(), 0.0f);
            std::vector<float> weights(mesh.vertices.size(), 0.0f);

            for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
            {
                uint32_t i1 = mesh.indices[t + 0];
                uint32_t i2 = mesh.indices[t + 1];
                uint32_t i3 = mesh.indices[t + 2];

                const MeshVertex& v1 = mesh.vertices[i1];
                const MeshVertex& v2 = mesh.vertices[i2];
                const MeshVertex& v3 = mesh.vertices[i3];

                float ax = v2.position.x - v1.position.x;
                float ay = v2.position.y - v1.position.y;
                float bx = v3.position.x - v1.position.x;
                float by = v3.position.y - v1.position.y;
                float det = ax * by - bx * ay;
                if (std::abs(det) < 1.0e-6f)
                {
                    continue;
                }

                float h1 = v1.position.z + lift_value(v1.uv.x);
                float dh2 = v2.position.z + lift_value(v2.uv.x) - h1;
                float dh3 = v3.position.z + lift_value(v3.uv.x) - h1;
                float da2 = v2.uv.x - v1.uv.x;
                float da3 = v3.uv.x - v1.uv.x;

                float gx0 = (dh2 * by - dh3 * ay) / det;
                float gy0 = (ax * dh3 - bx * dh2) / det;
                float gx1 = (da2 * by - da3 * ay) / det;
                float gy1 = (ax * da3 - bx * da2) / det;
                float weight = std::abs(det);

                uint32_t triangle[3] = { i1, i2, i3 };
                for (uint32_t index : triangle)
                {
                    s0x[index] += gx0 * weight;
                    s0y[index] += gy0 * weight;
                    s1x[index] += gx1 * weight;
                    s1y[index] += gy1 * weight;
                    weights[index] += weight;
                }
            }

            for (size_t i = 0; i < mesh.vertices.size(); ++i)
            {
                float weight = weights[i] > 0.0f ? 1.0f / weights[i] : 0.0f;
                int q0x = quantize(s0x[i] * weight, kSlopeRange, kPackSteps);
                int q0y = quantize(s0y[i] * weight, kSlopeRange, kPackSteps);
                int q1x = quantize(s1x[i] * weight, kGradientRange, kPackSteps);
                int q1y = quantize(s1y[i] * weight, kGradientRange, kPackSteps);
                float packed = static_cast<float>(((q0x * 64 + q0y) * 64 + q1x) * 64 + q1y);
                mesh.vertices[i].uv.y = packed;
            }

            return mesh;
        }

        Mesh build_box(const SurfaceParams& params)
        {
            Mesh mesh;
            Vec3 half = params.box_size * 0.5f;
            Vec3 size = params.box_size;
            int subdivisions = std::clamp(params.box_subdivisions, 1, 16);

            auto vertex_at = [&](const Vec3& position, const Vec3& normal, float u, float v) {
                MeshVertex vertex;
                vertex.position = position;
                vertex.normal = normal;
                vertex.uv = { u, v };
                vertex.color = 0xFFFFFFFFu;
                return vertex;
            };

            for (int axis = 0; axis < 3; ++axis)
            {
                for (int side = 0; side < 2; ++side)
                {
                    float sign = side == 0 ? -1.0f : 1.0f;
                    Vec3 origin;
                    Vec3 axis_u;
                    Vec3 axis_v;
                    Vec3 normal;

                    if (axis == 0)
                    {
                        origin = { sign * half.x, -half.y, -half.z };
                        axis_u = { 0.0f, size.y, 0.0f };
                        axis_v = { 0.0f, 0.0f, size.z };
                        normal = { sign, 0.0f, 0.0f };
                    }
                    else if (axis == 1)
                    {
                        origin = { -half.x, sign * half.y, -half.z };
                        axis_u = { size.x, 0.0f, 0.0f };
                        axis_v = { 0.0f, 0.0f, size.z };
                        normal = { 0.0f, sign, 0.0f };
                    }
                    else
                    {
                        origin = { -half.x, -half.y, sign * half.z };
                        axis_u = { size.x, 0.0f, 0.0f };
                        axis_v = { 0.0f, size.y, 0.0f };
                        normal = { 0.0f, 0.0f, sign };
                    }

                    for (int b = 0; b < subdivisions; ++b)
                    {
                        for (int a = 0; a < subdivisions; ++a)
                        {
                            float u0 = static_cast<float>(a) / static_cast<float>(subdivisions);
                            float u1 = static_cast<float>(a + 1) / static_cast<float>(subdivisions);
                            float v0 = static_cast<float>(b) / static_cast<float>(subdivisions);
                            float v1 = static_cast<float>(b + 1) / static_cast<float>(subdivisions);

                            Vec3 p00 = origin + axis_u * u0 + axis_v * v0;
                            Vec3 p10 = origin + axis_u * u1 + axis_v * v0;
                            Vec3 p11 = origin + axis_u * u1 + axis_v * v1;
                            Vec3 p01 = origin + axis_u * u0 + axis_v * v1;

                            MeshVertex a0 = vertex_at(p00, normal, u0, v0);
                            MeshVertex b0 = vertex_at(p10, normal, u1, v0);
                            MeshVertex c0 = vertex_at(p11, normal, u1, v1);
                            MeshVertex d0 = vertex_at(p01, normal, u0, v1);

                            Vec3 geometric_normal = cross(p10 - p00, p11 - p00);
                            if (dot(geometric_normal, normal) < 0.0f)
                            {
                                add_quad(mesh, a0, d0, c0, b0);
                            }
                            else
                            {
                                add_quad(mesh, a0, b0, c0, d0);
                            }
                        }
                    }
                }
            }

            return mesh;
        }

        Mesh build_sky_quad(const SurfaceParams& params)
        {
            Mesh mesh;
            float radius = std::max(params.sky_radius, 1.0f);
            float tile = std::max(params.sky_tile, 0.001f);
            float u = params.sky_scroll_u;
            float v = params.sky_scroll_v;
            float height = params.sky_height;

            auto make_vertex = [&](float x, float y) {
                MeshVertex vertex;
                vertex.position = { x, y, height };
                vertex.normal = { 0.0f, 0.0f, -1.0f };
                vertex.uv = { x / tile + u, y / tile + v };
                vertex.color = 0xFFFFFFFFu;
                return vertex;
            };

            MeshVertex a = make_vertex(-radius, -radius);
            MeshVertex b = make_vertex(-radius, radius);
            MeshVertex c = make_vertex(radius, radius);
            MeshVertex d = make_vertex(radius, -radius);
            add_quad(mesh, a, b, c, d);
            return mesh;
        }

        Mesh build_sky_dome(const SurfaceParams& params)
        {
            Mesh mesh;
            float radius = std::max(params.sky_radius, 1.0f);
            float tile = std::max(params.sky_tile, 0.001f);
            int segments = std::clamp(params.sky_segments, 8, 256);
            int rings = std::clamp(params.sky_rings, 4, 128);
            float max_elevation = params.sky_elevation_limit ? 80.0f : 90.0f;
            float height = params.sky_height;

            for (int r = 0; r <= rings; ++r)
            {
                float elevation = radians(max_elevation) * static_cast<float>(r) / static_cast<float>(rings);
                float cos_e = std::cos(elevation);
                float sin_e = std::sin(elevation);
                for (int s = 0; s <= segments; ++s)
                {
                    float azimuth = 2.0f * kPi * static_cast<float>(s) / static_cast<float>(segments);
                    float x = radius * cos_e * std::cos(azimuth);
                    float y = radius * cos_e * std::sin(azimuth);
                    float z = height + radius * sin_e;

                    MeshVertex vertex;
                    vertex.position = { x, y, z };
                    vertex.normal = normalize(Vec3(-cos_e * std::cos(azimuth), -cos_e * std::sin(azimuth), -sin_e));
                    vertex.uv = { azimuth / (2.0f * kPi) * (2.0f * kPi * radius / tile),
                                  static_cast<float>(r) / static_cast<float>(rings) * (kPi * radius / (2.0f * tile)) };
                    vertex.color = 0xFFFFFFFFu;
                    mesh.vertices.push_back(vertex);
                }
            }

            int stride = segments + 1;
            for (int r = 0; r < rings; ++r)
            {
                for (int s = 0; s < segments; ++s)
                {
                    uint32_t i00 = static_cast<uint32_t>(r) * stride + s;
                    uint32_t i10 = i00 + 1;
                    uint32_t i01 = i00 + stride;
                    uint32_t i11 = i01 + 1;
                    mesh.indices.push_back(i00);
                    mesh.indices.push_back(i10);
                    mesh.indices.push_back(i11);
                    mesh.indices.push_back(i00);
                    mesh.indices.push_back(i11);
                    mesh.indices.push_back(i01);
                }
            }

            return mesh;
        }
    } // namespace

    const char* surface_name(SurfaceType type)
    {
        switch (type)
        {
            case SurfaceType::Terrain:
                return "terrain";
            case SurfaceType::Object:
                return "object";
            case SurfaceType::Sky:
                return "sky";
            case SurfaceType::SkyDome:
                return "skydome";
            case SurfaceType::Screen:
                return "screen";
        }
        return "terrain";
    }

    const char* surface_label(SurfaceType type)
    {
        switch (type)
        {
            case SurfaceType::Terrain:
                return "Terrain mesh";
            case SurfaceType::Object:
                return "Object cube";
            case SurfaceType::Sky:
                return "Sky quad";
            case SurfaceType::SkyDome:
                return "Sky dome";
            case SurfaceType::Screen:
                return "Screen quad";
        }
        return "Terrain mesh";
    }

    SurfaceType surface_from_name(const std::string& name)
    {
        if (name == "object")
            return SurfaceType::Object;
        if (name == "sky")
            return SurfaceType::Sky;
        if (name == "skydome")
            return SurfaceType::SkyDome;
        if (name == "screen")
            return SurfaceType::Screen;
        return SurfaceType::Terrain;
    }

    Mesh build_surface(SurfaceType type, const SurfaceParams& params)
    {
        switch (type)
        {
            case SurfaceType::Terrain:
                return build_terrain(params);
            case SurfaceType::Object:
                return build_box(params);
            case SurfaceType::Sky:
                return build_sky_quad(params);
            case SurfaceType::SkyDome:
                return build_sky_dome(params);
            case SurfaceType::Screen:
                return build_screen_quad();
        }
        return {};
    }

    Mesh build_screen_quad()
    {
        Mesh mesh;
        mesh.vertices = {
            { { -1.0f, -1.0f, 0.5f }, { 0.0f, 0.0f, -1.0f }, { 0.0f, 1.0f }, 0xFFFFFFFFu },
            { { -1.0f, 1.0f, 0.5f }, { 0.0f, 0.0f, -1.0f }, { 0.0f, 0.0f }, 0xFFFFFFFFu },
            { { 1.0f, 1.0f, 0.5f }, { 0.0f, 0.0f, -1.0f }, { 1.0f, 0.0f }, 0xFFFFFFFFu },
            { { 1.0f, -1.0f, 0.5f }, { 0.0f, 0.0f, -1.0f }, { 1.0f, 1.0f }, 0xFFFFFFFFu },
        };
        mesh.indices = { 0, 1, 2, 0, 2, 3 };
        return mesh;
    }
} // namespace psl
