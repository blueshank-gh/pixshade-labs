#include "app_internal.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <shlobj.h>
#include <sstream>
#include <vector>

namespace psl
{
    namespace app_detail
    {
        void zero_range(std::array<Vec4, 256>& registers, int begin, int end)
        {
            for (int i = begin; i <= end; ++i)
            {
                registers[i] = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
            }
        }

        void set_matrix(std::array<Vec4, 256>& registers, int base, const Mat4& matrix)
        {
            for (int row = 0; row < 4; ++row)
            {
                registers[base + row] = matrix.row(row);
            }
        }

        void fill_vertex_constants(std::array<Vec4, 256>& registers, const SourceState& state)
        {
            zero_range(registers, 0, 47);
            zero_range(registers, 58, 216);

            registers[0] = Vec4(0.0f, 1.0f, 2.0f, 0.5f);
            registers[1] = Vec4(1.0f / 2.2f, 2.0f, 1.0f / 3.0f, 0.5f);
            registers[2] = Vec4(state.eye.x, state.eye.y, state.eye.z, 0.0f);

            set_matrix(registers, 4, state.model_view_projection);
            set_matrix(registers, 8, state.view_projection);
            registers[12] = state.model_view_projection.row(2);
            registers[13] = state.view_projection.row(2);

            float fog_range = std::max(state.fog_end - state.fog_start, 1.0f);
            registers[16] = Vec4(state.fog_end / fog_range, 1.0f, 1.0f, 1.0f / fog_range);

            set_matrix(registers, 17, state.view_model);

            Vec4 ambient(state.ambient.x, state.ambient.y, state.ambient.z, 0.0f);
            registers[21] = ambient;
            registers[22] = ambient;
            registers[23] = ambient;
            registers[24] = ambient;
            registers[25] = ambient;
            registers[26] = ambient;

            for (int index = 0; index < 4; ++index)
            {
                int base = 27 + index * 5;
                registers[base + 0] = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
                registers[base + 1] = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
                registers[base + 2] = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
                registers[base + 3] = Vec4(1.0f, 0.0f, 0.0f, 0.0f);
                registers[base + 4] = Vec4(1.0f, 1.0f, 1.0f, 1.0f);
            }

            Vec3 light_color = state.sun_color * state.sun_intensity;
            registers[27] = Vec4(light_color.x, light_color.y, light_color.z, 1.0f);
            registers[28] = Vec4(-state.sun_direction.x, -state.sun_direction.y, -state.sun_direction.z, 0.0f);

            registers[47] = Vec4(1.0f, 1.0f, 1.0f, 1.0f);

            const Mat4& world = state.world;
            registers[58] = Vec4(world.m[0][0], world.m[0][1], world.m[0][2], world.m[0][3]);
            registers[59] = Vec4(world.m[1][0], world.m[1][1], world.m[1][2], world.m[1][3]);
            registers[60] = Vec4(world.m[2][0], world.m[2][1], world.m[2][2], world.m[2][3]);
        }

        SourceState make_source_state(
            const Camera& camera, float aspect, const SurfaceParams& params, const SceneLighting* lighting, const Mat4& world)
        {
            SourceState state;
            state.world = world;
            state.view = camera.view();
            state.eye = camera.eye;
            state.projection = camera.projection(std::max(aspect, 0.0001f));
            state.view_projection = state.view * state.projection;
            state.model_view_projection = state.world * state.view_projection;
            state.view_model = state.world * state.view;

            Vec3 sun_direction = params.sun_direction;
            Vec3 sun_color = params.sun_color;
            float sun_intensity = params.sun_intensity;
            Vec3 ambient = params.ambient_color;
            if (lighting)
            {
                if (lighting->has_sun)
                {
                    sun_direction = lighting->sun_direction;
                    sun_color = lighting->sun_color;
                    sun_intensity = lighting->sun_intensity;
                }
                if (lighting->has_ambient)
                {
                    ambient = lighting->ambient_color;
                }
            }
            state.sun_direction = normalize(sun_direction);
            state.sun_color = sun_color;
            state.sun_intensity = sun_intensity;
            state.ambient = ambient;
            return state;
        }

        Vec3 parse_vec3(const std::string& text, const Vec3& fallback)
        {
            std::istringstream stream(text);
            Vec3 value = fallback;
            if (!(stream >> value.x >> value.y >> value.z))
            {
                return fallback;
            }
            return value;
        }

        Vec4 parse_vec4(const std::string& text, const Vec4& fallback)
        {
            std::istringstream stream(text);
            Vec4 value = fallback;
            if (!(stream >> value.x >> value.y >> value.z >> value.w))
            {
                return fallback;
            }
            return value;
        }

        std::string vec3_text(const Vec3& value)
        {
            return format_float(value.x) + " " + format_float(value.y) + " " + format_float(value.z);
        }

        std::string vec4_text(const Vec4& value)
        {
            return format_float(value.x) + " " + format_float(value.y) + " " + format_float(value.z) + " " + format_float(value.w);
        }

        bool any_nonzero(const Vec4& value)
        {
            return value.x != 0.0f || value.y != 0.0f || value.z != 0.0f || value.w != 0.0f;
        }

        std::string register_key(int index)
        {
            return "c" + std::to_string(index);
        }

        int parse_register_key(const std::string& key)
        {
            if (key.size() < 2 || key[0] != 'c')
            {
                return -1;
            }
            try
            {
                return std::stoi(key.substr(1));
            }
            catch (...)
            {
                return -1;
            }
        }

        std::string int4_text(const std::array<int, 4>& values)
        {
            return std::to_string(values[0]) + " " + std::to_string(values[1]) + " " + std::to_string(values[2]) + " " + std::to_string(values[3]);
        }

        std::array<int, 4> parse_int4_text(const std::string& text, const std::array<int, 4>& fallback)
        {
            std::istringstream stream(text);
            std::array<int, 4> values = fallback;
            if (!(stream >> values[0] >> values[1] >> values[2] >> values[3]))
            {
                return fallback;
            }
            return values;
        }

        std::string sampler_state_text(const SamplerState& state)
        {
            std::ostringstream stream;
            stream << texture_filter_name(state.filter) << ',' << texture_address_name(state.address_u) << ','
                   << texture_address_name(state.address_v) << ',' << texture_address_name(state.address_w) << ',' << format_float(state.min_lod)
                   << ',' << format_float(state.max_lod) << ',' << format_float(state.lod_bias) << ',' << state.max_anisotropy << ','
                   << (state.srgb ? 1 : 0) << ',' << format_float(state.border_color[0]) << ',' << format_float(state.border_color[1]) << ','
                   << format_float(state.border_color[2]) << ',' << format_float(state.border_color[3]);
            return stream.str();
        }

        SamplerState parse_sampler_state_text(const std::string& text, const SamplerState& fallback)
        {
            std::vector<std::string> parts = split_string(text, ',');
            if (parts.size() < 13)
            {
                return fallback;
            }
            SamplerState state = fallback;
            parse_texture_filter(parts[0], state.filter);
            parse_texture_address(parts[1], state.address_u);
            parse_texture_address(parts[2], state.address_v);
            parse_texture_address(parts[3], state.address_w);
            try
            {
                state.min_lod = std::stof(parts[4]);
                state.max_lod = std::stof(parts[5]);
                state.lod_bias = std::stof(parts[6]);
                state.max_anisotropy = std::clamp(std::stoi(parts[7]), 1, 16);
                state.srgb = parts[8] == "1" || lowercase(parts[8]) == "true";
                for (int component = 0; component < 4; ++component)
                {
                    state.border_color[component] = std::stof(parts[9 + component]);
                }
            }
            catch (...)
            {
                return fallback;
            }
            return state;
        }

        std::string documents_directory()
        {
            PWSTR path = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &path)))
            {
                std::string result = widen_to_utf8(path);
                CoTaskMemFree(path);
                if (!result.empty())
                {
                    return result;
                }
            }
            char* profile = nullptr;
            std::size_t length = 0;
            _dupenv_s(&profile, &length, "USERPROFILE");
            std::string result = profile && *profile ? path_join(profile, "Documents") : current_directory();
            std::free(profile);
            return result;
        }

        std::string slugify(const std::string& value, const std::string& fallback)
        {
            std::string result;
            for (char character : lowercase(value))
            {
                if (std::isalnum(static_cast<unsigned char>(character)))
                {
                    result.push_back(character);
                }
                else if (!result.empty() && result.back() != '-')
                {
                    result.push_back('-');
                }
            }
            while (!result.empty() && result.back() == '-')
            {
                result.pop_back();
            }
            return result.empty() ? fallback : result;
        }

        std::string unique_path(const std::string& directory, const std::string& stem, const std::string& extension)
        {
            std::string path = path_join(directory, stem + extension);
            int suffix = 2;
            while (file_exists(path) || directory_exists(path))
            {
                path = path_join(directory, stem + "-" + std::to_string(suffix) + extension);
                ++suffix;
            }
            return path;
        }

        std::string brand_asset_path(const std::string& file_name)
        {
            std::vector<std::string> candidates;
            std::filesystem::path exe = std::filesystem::path(exe_directory());
            candidates.push_back((exe / ".." / ".." / ".." / "logos" / file_name).lexically_normal().string());
            candidates.push_back((exe / "logos" / file_name).lexically_normal().string());
            candidates.push_back(path_join(current_directory(), file_name));
            for (const std::string& candidate : candidates)
            {
                if (file_exists(candidate))
                {
                    return candidate;
                }
            }
            return {};
        }

        std::string manifest_relative_path(const std::string& root, const std::string& path)
        {
            std::error_code code;
            std::filesystem::path relative = std::filesystem::relative(std::filesystem::path(path), std::filesystem::path(root), code);
            if (code || relative.empty())
            {
                return normalized_path(path);
            }
            return relative.generic_string();
        }

        bool shader_file_extension_supported(const std::string& path)
        {
            std::string extension = lowercase(std::filesystem::path(path).extension().string());
            return extension == ".hlsl" || extension == ".fx" || extension == ".cg" || extension == ".glsl";
        }

        ShaderStage shader_stage_from_path(const std::string& path)
        {
            std::string name = lowercase(std::filesystem::path(path).filename().string());
            if (name.find("_ps") != std::string::npos || name.rfind("ps_", 0) == 0 || name.rfind("ps", 0) == 0)
            {
                return ShaderStage::Pixel;
            }
            if (name.find("_vs") != std::string::npos || name.rfind("vs_", 0) == 0 || name.rfind("vs", 0) == 0)
            {
                return ShaderStage::Vertex;
            }
            return ShaderStage::Pixel;
        }

        std::string shader_profile_from_path(const std::string& path, ShaderStage stage)
        {
            std::string name = lowercase(std::filesystem::path(path).filename().string());
            const bool pixel = stage == ShaderStage::Pixel;
            if (name.find("5_1") != std::string::npos || name.find("ps51") != std::string::npos || name.find("vs51") != std::string::npos)
            {
                return pixel ? "ps_5_1" : "vs_5_1";
            }
            if (name.find("5_0") != std::string::npos || name.find("ps50") != std::string::npos || name.find("vs50") != std::string::npos)
            {
                return pixel ? "ps_5_0" : "vs_5_0";
            }
            if (name.find("4_1") != std::string::npos || name.find("ps41") != std::string::npos || name.find("vs41") != std::string::npos)
            {
                return pixel ? "ps_4_1" : "vs_4_1";
            }
            if (name.find("4_0") != std::string::npos || name.find("ps40") != std::string::npos || name.find("vs40") != std::string::npos)
            {
                return pixel ? "ps_4_0" : "vs_4_0";
            }
            if (name.find("2x") != std::string::npos || name.find("2_b") != std::string::npos || name.find("_2_") != std::string::npos)
            {
                return pixel ? "ps_2_b" : "vs_2_0";
            }
            return pixel ? "ps_3_0" : "vs_3_0";
        }

        bool valid_identifier(const std::string& name)
        {
            if (name.empty() || (!std::isalpha(static_cast<unsigned char>(name[0])) && name[0] != '_'))
            {
                return false;
            }
            for (char character : name)
            {
                if (!std::isalnum(static_cast<unsigned char>(character)) && character != '_')
                {
                    return false;
                }
            }
            return true;
        }

        bool valid_shader_file_stem(const std::string& name)
        {
            if (name.empty() || name == "." || name == "..")
            {
                return false;
            }
            if (name.back() == '.' || name.back() == ' ')
            {
                return false;
            }
            for (char character : name)
            {
                unsigned char value = static_cast<unsigned char>(character);
                if (value < 32 || character == '<' || character == '>' || character == ':' || character == '"' || character == '/'
                    || character == '\\' || character == '|' || character == '?' || character == '*')
                {
                    return false;
                }
            }
            return true;
        }

        std::map<std::string, std::string> parse_macro_lines(const std::string& text, std::string& error)
        {
            std::map<std::string, std::string> macros;
            std::istringstream stream(text);
            std::string line;
            while (std::getline(stream, line))
            {
                std::string trimmed = trim_string(line);
                if (trimmed.empty() || trimmed.rfind("//", 0) == 0)
                {
                    continue;
                }
                std::size_t equals = trimmed.find('=');
                std::string name = trim_string(trimmed.substr(0, equals));
                std::string value = equals == std::string::npos ? std::string("1") : trim_string(trimmed.substr(equals + 1));
                if (!valid_identifier(name))
                {
                    error = "invalid macro name: " + name;
                    return {};
                }
                macros[name] = value;
            }
            return macros;
        }

        std::string starter_vertex_shader(const std::string& entry)
        {
            std::string source = "struct VS_INPUT\n"
                                 "{\n"
                                 "    float4 pos : POSITION;\n"
                                 "    float3 normal : NORMAL;\n"
                                 "    float2 uv : TEXCOORD0;\n"
                                 "};\n"
                                 "\n"
                                 "struct VS_OUTPUT\n"
                                 "{\n"
                                 "    float4 pos : POSITION;\n"
                                 "    float3 normal : TEXCOORD0;\n"
                                 "    float2 uv : TEXCOORD1;\n"
                                 "};\n"
                                 "\n"
                                 "float4x4 cModelViewProj : register(c4);\n"
                                 "\n"
                                 "VS_OUTPUT ";
            source += entry;
            source += "(const VS_INPUT input)\n"
                      "{\n"
                      "    VS_OUTPUT output;\n"
                      "    output.pos = mul(float4(input.pos.xyz, 1.0f), cModelViewProj);\n"
                      "    output.normal = input.normal;\n"
                      "    output.uv = input.uv;\n"
                      "    return output;\n"
                      "}\n";
            return source;
        }

        std::string starter_pixel_shader(const std::string& entry)
        {
            std::string source = "struct PS_INPUT\n"
                                 "{\n"
                                 "    float3 normal : TEXCOORD0;\n"
                                 "    float2 uv : TEXCOORD1;\n"
                                 "};\n"
                                 "\n"
                                 "float4 ";
            source += entry;
            source += "(const PS_INPUT input) : COLOR\n"
                      "{\n"
                      "    float3 normal = normalize(input.normal);\n"
                      "    float light = saturate(dot(normal, normalize(float3(0.4f, 0.8f, 0.2f))) * 0.5f + 0.5f);\n"
                      "    float3 base = lerp(float3(0.035f, 0.055f, 0.095f), float3(0.35f, 0.62f, 0.92f), light);\n"
                      "    float bands = 0.5f + 0.5f * sin((input.uv.x + input.uv.y) * 24.0f);\n"
                      "    base += float3(0.02f, 0.05f, 0.08f) * bands;\n"
                      "    return float4(base, 1.0f);\n"
                      "}\n";
            return source;
        }
    } // namespace app_detail
} // namespace psl