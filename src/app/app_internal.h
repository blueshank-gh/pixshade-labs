#pragma once

#include "app.h"

#include <array>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace psl
{
    namespace app_detail
    {
        struct SourceState
        {
            Mat4 world;
            Mat4 view;
            Mat4 projection;
            Mat4 view_projection;
            Mat4 model_view_projection;
            Mat4 view_model;
            Vec3 eye;
            Vec3 sun_direction;
            Vec3 sun_color;
            float sun_intensity = 1.0f;
            Vec3 ambient;
            float fog_start = 0.0f;
            float fog_end = 8000.0f;
        };

        SourceState make_source_state(
            const Camera& camera, float aspect, const SurfaceParams& params, const SceneLighting* lighting, const Mat4& world);
        void zero_range(std::array<Vec4, 256>& registers, int begin, int end);
        void set_matrix(std::array<Vec4, 256>& registers, int base, const Mat4& matrix);
        void fill_vertex_constants(std::array<Vec4, 256>& registers, const SourceState& state);

        template<size_t N> void apply_overrides(std::array<Vec4, N>& registers, const std::map<int, Vec4>& overrides)
        {
            for (const auto& [index, value] : overrides)
            {
                if (index >= 0 && index < static_cast<int>(registers.size()))
                {
                    registers[index] = value;
                }
            }
        }

        template<size_t N, size_t M>
        void copy_unwritten(std::array<Vec4, M>& target, const std::array<Vec4, N>& defaults, const std::array<std::uint8_t, M>& written)
        {
            for (std::size_t index = 0; index < target.size(); ++index)
            {
                const std::uint8_t mask = written[index];
                if ((mask & 1u) == 0)
                {
                    target[index].x = defaults[index].x;
                }
                if ((mask & 2u) == 0)
                {
                    target[index].y = defaults[index].y;
                }
                if ((mask & 4u) == 0)
                {
                    target[index].z = defaults[index].z;
                }
                if ((mask & 8u) == 0)
                {
                    target[index].w = defaults[index].w;
                }
            }
        }

        template<size_t N, size_t M>
        void copy_written(std::array<Vec4, M>& target, const std::array<Vec4, N>& source, const std::array<std::uint8_t, M>& written)
        {
            for (std::size_t index = 0; index < target.size(); ++index)
            {
                const std::uint8_t mask = written[index];
                if ((mask & 1u) != 0)
                {
                    target[index].x = source[index].x;
                }
                if ((mask & 2u) != 0)
                {
                    target[index].y = source[index].y;
                }
                if ((mask & 4u) != 0)
                {
                    target[index].z = source[index].z;
                }
                if ((mask & 8u) != 0)
                {
                    target[index].w = source[index].w;
                }
            }
        }

        Vec3 parse_vec3(const std::string& text, const Vec3& fallback);
        Vec4 parse_vec4(const std::string& text, const Vec4& fallback);
        std::string vec3_text(const Vec3& value);
        std::string vec4_text(const Vec4& value);
        bool any_nonzero(const Vec4& value);
        std::string register_key(int index);
        int parse_register_key(const std::string& key);
        std::string int4_text(const std::array<int, 4>& values);
        std::array<int, 4> parse_int4_text(const std::string& text, const std::array<int, 4>& fallback);
        std::string sampler_state_text(const SamplerState& state);
        SamplerState parse_sampler_state_text(const std::string& text, const SamplerState& fallback);
        std::string documents_directory();
        std::string slugify(const std::string& value, const std::string& fallback = "graph");
        std::string unique_path(const std::string& directory, const std::string& stem, const std::string& extension);
        std::string brand_asset_path(const std::string& file_name);
        std::string manifest_relative_path(const std::string& root, const std::string& path);
        bool shader_file_extension_supported(const std::string& path);
        ShaderStage shader_stage_from_path(const std::string& path);
        std::string shader_profile_from_path(const std::string& path, ShaderStage stage);
        bool valid_identifier(const std::string& name);
        bool valid_shader_file_stem(const std::string& name);
        std::map<std::string, std::string> parse_macro_lines(const std::string& text, std::string& error);
        std::string starter_vertex_shader(const std::string& entry);
        std::string starter_pixel_shader(const std::string& entry);
    } // namespace app_detail
} // namespace psl
