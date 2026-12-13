#pragma once

#include "backends/d3d9/backend.h"
#include "core/sampler.h"
#include "render/surfaces.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace psl
{
    enum class AnimationSource
    {
        Time,
        Delta,
        Frame,
    };

    struct RegisterAnimation
    {
        std::string stage = "ps";
        int index = 0;
        std::string component = "all";
        AnimationSource source = AnimationSource::Time;
        double scale = 1.0;
        double offset = 0.0;
        double wrap = 0.0;
    };

    struct Preset
    {
        std::string id;
        std::string label;
        std::string source_path;
        std::string pixel;
        std::string vertex;
        SurfaceType surface = SurfaceType::Terrain;
        SurfaceParams surface_params;
        Camera camera;
        RenderState render_state;
        std::map<int, Vec4> pixel_registers;
        std::map<int, Vec4> vertex_registers;
        std::map<int, std::string> samplers;
        std::vector<RegisterAnimation> animations;
        std::map<int, SamplerState> sampler_states;
        std::map<int, std::string> vertex_samplers;
        std::map<int, SamplerState> vertex_sampler_states;
        std::map<int, std::array<int, 4>> pixel_int_registers;
        std::map<int, std::array<int, 4>> pixel_bool_registers;
        std::map<int, std::array<int, 4>> vertex_int_registers;
        std::map<int, std::array<int, 4>> vertex_bool_registers;
    };

    Preset make_default_preset(const std::string& pixel, const std::string& vertex);
} // namespace psl
