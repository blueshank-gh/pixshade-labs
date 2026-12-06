#pragma once

#include "core/math_types.h"

#include <cstdint>
#include <string>
#include <vector>

namespace psl
{
    enum class SurfaceType
    {
        Terrain,
        Object,
        Sky,
        SkyDome,
        Screen,
    };

    const char* surface_name(SurfaceType type);
    SurfaceType surface_from_name(const std::string& name);
    const char* surface_label(SurfaceType type);

    struct SurfaceParams
    {
        float size = 512.0f;
        int grid = 192;
        float height_amplitude = 36.0f;
        float height_frequency = 0.012f;
        int height_seed = 7;
        float amount = 0.9f;
        float amount_variation = 0.22f;
        float cover = 0.9f;
        float depth = 6.0f;

        bool vertex_light = true;
        Vec3 sun_direction = normalize(Vec3(0.38f, 0.42f, 0.82f));
        Vec3 sun_color{ 1.0f, 0.94f, 0.84f };
        float sun_intensity = 1.0f;
        Vec3 ambient_color{ 0.30f, 0.38f, 0.52f };

        Vec3 model_translation{ 0.0f, 0.0f, 0.0f };
        bool auto_model_translation = true;

        float sky_radius = 1600.0f;
        float sky_height = 110.0f;
        float sky_tile = 840.0f;
        float sky_scroll_u = 0.2f;
        float sky_scroll_v = 0.2f;
        int sky_segments = 96;
        int sky_rings = 32;
        bool sky_elevation_limit = false;

        Vec3 box_size{ 140.0f, 140.0f, 140.0f };
        int box_subdivisions = 1;
    };

    struct MeshVertex
    {
        Vec3 position;
        Vec3 normal{ 0.0f, 0.0f, 1.0f };
        Vec2 uv;
        uint32_t color = 0xFFFFFFFFu;
    };

    struct Mesh
    {
        std::vector<MeshVertex> vertices;
        std::vector<uint32_t> indices;
        Vec3 map_center;
        float map_radius = 0.0f;
        bool map_mesh = false;

        void clear()
        {
            vertices.clear();
            indices.clear();
            map_center = {};
            map_radius = 0.0f;
            map_mesh = false;
        }
    };

    Mesh build_surface(SurfaceType type, const SurfaceParams& params);
    Mesh build_screen_quad();
} // namespace psl
