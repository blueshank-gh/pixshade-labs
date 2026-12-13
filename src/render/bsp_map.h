#pragma once

#include "render/surfaces.h"

#include <cstddef>
#include <string>

namespace psl
{
    struct BspMapOptions
    {
        bool include_displacements = true;
        bool include_sky = false;
        bool include_water = false;
    };

    struct BspMapInfo
    {
        std::string name;
        Vec3 mins;
        Vec3 maxs;
        Vec3 center;
        float radius = 0.0f;
        std::size_t faces = 0;
        std::size_t displacement_faces = 0;
    };

    bool build_bsp_map_mesh(const std::string& path, const BspMapOptions& options, Mesh& mesh, BspMapInfo& info, std::string& error);
} // namespace psl
