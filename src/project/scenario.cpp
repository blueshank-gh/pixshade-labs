#include "scenario.h"

#include "core/sampler.h"
#include "data/json.h"
#include "data/util.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <limits>

namespace psl
{
    namespace fs = std::filesystem;

    namespace
    {
        float read_float(const Json& object, const std::string& key, float fallback)
        {
            return static_cast<float>(object.get_number(key, static_cast<double>(fallback)));
        }

        int read_int(const Json& object, const std::string& key, int fallback)
        {
            return object.get_int(key, fallback);
        }

        bool read_bool(const Json& object, const std::string& key, bool fallback)
        {
            return object.get_bool(key, fallback);
        }

        Vec3 read_vec3(const Json* value, Vec3 fallback)
        {
            if (!value)
            {
                return fallback;
            }
            if (value->is_array())
            {
                const Json::Array& items = value->as_array();
                if (items.size() >= 3)
                {
                    return {
                        static_cast<float>(items[0].as_number(fallback.x)),
                        static_cast<float>(items[1].as_number(fallback.y)),
                        static_cast<float>(items[2].as_number(fallback.z)),
                    };
                }
            }
            else if (value->is_object())
            {
                return {
                    read_float(*value, "x", fallback.x),
                    read_float(*value, "y", fallback.y),
                    read_float(*value, "z", fallback.z),
                };
            }
            return fallback;
        }

        Vec4 read_vec4(const Json* value, Vec4 fallback)
        {
            if (!value)
            {
                return fallback;
            }
            if (value->is_array())
            {
                const Json::Array& items = value->as_array();
                if (items.size() >= 4)
                {
                    return {
                        static_cast<float>(items[0].as_number(fallback.x)),
                        static_cast<float>(items[1].as_number(fallback.y)),
                        static_cast<float>(items[2].as_number(fallback.z)),
                        static_cast<float>(items[3].as_number(fallback.w)),
                    };
                }
                if (items.size() == 3)
                {
                    return {
                        static_cast<float>(items[0].as_number(fallback.x)),
                        static_cast<float>(items[1].as_number(fallback.y)),
                        static_cast<float>(items[2].as_number(fallback.z)),
                        0.0f,
                    };
                }
                if (items.size() == 2)
                {
                    return {
                        static_cast<float>(items[0].as_number(fallback.x)),
                        static_cast<float>(items[1].as_number(fallback.y)),
                        0.0f,
                        0.0f,
                    };
                }
                if (items.size() == 1)
                {
                    float x = static_cast<float>(items[0].as_number(fallback.x));
                    return { x, 0.0f, 0.0f, 0.0f };
                }
            }
            else if (value->is_number())
            {
                float x = static_cast<float>(value->as_number());
                return { x, 0.0f, 0.0f, 0.0f };
            }
            else if (value->is_object())
            {
                return {
                    read_float(*value, "x", fallback.x),
                    read_float(*value, "y", fallback.y),
                    read_float(*value, "z", fallback.z),
                    read_float(*value, "w", fallback.w),
                };
            }
            return fallback;
        }

        Json write_vec3(const Vec3& value)
        {
            Json array = Json::Array{};
            array.push(static_cast<double>(value.x));
            array.push(static_cast<double>(value.y));
            array.push(static_cast<double>(value.z));
            return array;
        }

        Json write_vec4(const Vec4& value)
        {
            Json array = Json::Array{};
            array.push(static_cast<double>(value.x));
            array.push(static_cast<double>(value.y));
            array.push(static_cast<double>(value.z));
            array.push(static_cast<double>(value.w));
            return array;
        }

        bool parse_register_index(const std::string& key, int& index)
        {
            std::string text = trim_string(key);
            if (!text.empty() && (text[0] == 'c' || text[0] == 'C' || text[0] == 'r' || text[0] == 'R'))
            {
                text = text.substr(1);
            }
            if (text.empty())
            {
                return false;
            }
            for (char character : text)
            {
                if (character < '0' || character > '9')
                {
                    return false;
                }
            }
            try
            {
                index = std::stoi(text);
                return true;
            }
            catch (...)
            {
                return false;
            }
        }

        bool read_register_map(const Json* value, std::map<int, Vec4>& registers, int limit, std::string& error)
        {
            if (!value)
            {
                return true;
            }
            if (value->is_null())
            {
                return true;
            }
            if (!value->is_object())
            {
                error = "registers must be an object keyed by register index";
                return false;
            }
            for (const Json::Member& member : value->as_object())
            {
                int index = 0;
                if (!parse_register_index(member.first, index))
                {
                    error = "invalid register key: " + member.first;
                    return false;
                }
                if (index < 0 || index >= limit)
                {
                    error = "register index out of range: " + member.first;
                    return false;
                }
                registers[index] = read_vec4(&member.second, Vec4());
            }
            return true;
        }

        bool has_sampler_state_fields(const Json& object)
        {
            static const char* kFields[] = {
                "filter", "address_u", "address_v", "address_w", "min_lod", "max_lod", "lod_bias", "max_anisotropy", "srgb", "border_color",
            };
            for (const char* field : kFields)
            {
                if (object.has(field))
                {
                    return true;
                }
            }
            return false;
        }

        bool read_sampler_state(const Json& object, SamplerState& state, std::string& error)
        {
            if (object.has("filter"))
            {
                const Json* value = object.find("filter");
                if (!value->is_string())
                {
                    error = "filter must be a string";
                    return false;
                }
                if (!parse_texture_filter(value->as_string(), state.filter))
                {
                    error = "unknown filter: " + value->as_string();
                    return false;
                }
            }

            auto read_address = [&](const char* key, TextureAddress& target) {
                if (!object.has(key))
                {
                    return true;
                }
                const Json* value = object.find(key);
                if (!value->is_string())
                {
                    error = std::string(key) + " must be a string";
                    return false;
                }
                if (!parse_texture_address(value->as_string(), target))
                {
                    error = std::string("unknown ") + key + ": " + value->as_string();
                    return false;
                }
                return true;
            };

            if (!read_address("address_u", state.address_u) || !read_address("address_v", state.address_v)
                || !read_address("address_w", state.address_w))
            {
                return false;
            }

            auto read_lod = [&](const char* key, float& target, bool allow_negative) {
                if (!object.has(key))
                {
                    return true;
                }
                const Json* value = object.find(key);
                if (!value->is_number())
                {
                    error = std::string(key) + " must be a number";
                    return false;
                }
                double number = value->as_number();
                if (!std::isfinite(number) || (!allow_negative && number < 0.0))
                {
                    error = std::string(key) + " is out of range";
                    return false;
                }
                target = static_cast<float>(number);
                return true;
            };

            if (!read_lod("min_lod", state.min_lod, false) || !read_lod("max_lod", state.max_lod, false)
                || !read_lod("lod_bias", state.lod_bias, true))
            {
                return false;
            }

            if (object.has("max_anisotropy"))
            {
                const Json* value = object.find("max_anisotropy");
                if (!value->is_number())
                {
                    error = "max_anisotropy must be an integer";
                    return false;
                }
                double number = value->as_number();
                if (!std::isfinite(number) || number != std::floor(number) || number < 1.0 || number > 16.0)
                {
                    error = "max_anisotropy is out of range: 1..16";
                    return false;
                }
                state.max_anisotropy = static_cast<int>(number);
            }

            if (object.has("srgb"))
            {
                const Json* value = object.find("srgb");
                if (!value->is_bool())
                {
                    error = "srgb must be a boolean";
                    return false;
                }
                state.srgb = value->as_bool();
            }

            if (object.has("border_color"))
            {
                const Json* value = object.find("border_color");
                if (!value->is_array() || value->as_array().size() != 4)
                {
                    error = "border_color must be an array of 4 numbers";
                    return false;
                }
                const Json::Array& items = value->as_array();
                for (std::size_t component = 0; component < items.size(); ++component)
                {
                    if (!items[component].is_number() || !std::isfinite(items[component].as_number()))
                    {
                        error = "border_color must be an array of 4 numbers";
                        return false;
                    }
                    state.border_color[component] = static_cast<float>(items[component].as_number());
                }
            }
            return true;
        }

        bool read_sampler_map(
            const Json* value, const char* label, std::map<int, std::string>& samplers, std::map<int, SamplerState>& states, std::string& error)
        {
            if (!value)
            {
                return true;
            }
            if (value->is_null())
            {
                return true;
            }
            if (!value->is_object())
            {
                error = std::string(label) + " must be an object keyed by sampler index";
                return false;
            }
            for (const Json::Member& member : value->as_object())
            {
                int index = 0;
                if (!parse_register_index(member.first, index))
                {
                    error = "invalid sampler key: " + member.first;
                    return false;
                }
                if (index < 0 || index >= 16)
                {
                    error = "sampler index out of range: " + member.first;
                    return false;
                }

                if (member.second.is_string())
                {
                    samplers[index] = member.second.as_string();
                    continue;
                }
                if (!member.second.is_object())
                {
                    error = "sampler " + member.first + " must be a texture string or an object";
                    return false;
                }

                const Json* texture = member.second.find("texture");
                if (!texture || !texture->is_string())
                {
                    error = "sampler " + member.first + " must name a texture";
                    return false;
                }

                samplers[index] = texture->as_string();
                if (has_sampler_state_fields(member.second))
                {
                    SamplerState state;
                    std::string state_error;
                    if (!read_sampler_state(member.second, state, state_error))
                    {
                        error = "sampler " + member.first + ": " + state_error;
                        return false;
                    }
                    states[index] = state;
                }
            }
            return true;
        }

        bool read_register_values(const Json& value, std::array<int, 4>& registers, bool allow_bool, std::string& error)
        {
            if (!value.is_array() || value.as_array().size() != 4)
            {
                error = "register value must be an array of 4 values";
                return false;
            }
            const Json::Array& items = value.as_array();
            for (std::size_t component = 0; component < items.size(); ++component)
            {
                if (allow_bool && items[component].is_bool())
                {
                    registers[component] = items[component].as_bool() ? 1 : 0;
                    continue;
                }
                if (!items[component].is_number())
                {
                    error = allow_bool ? "register values must be booleans or integers" : "register values must be integers";
                    return false;
                }
                double number = items[component].as_number();
                if (!std::isfinite(number) || number != std::floor(number))
                {
                    error = "register values must be integers";
                    return false;
                }
                if (number < static_cast<double>(std::numeric_limits<int>::min()) || number > static_cast<double>(std::numeric_limits<int>::max()))
                {
                    error = "register value out of range";
                    return false;
                }
                registers[component] = allow_bool ? (number != 0.0 ? 1 : 0) : static_cast<int>(number);
            }
            return true;
        }

        bool read_int_register_map(
            const Json* value, const char* label, std::map<int, std::array<int, 4>>& registers, bool allow_bool, std::string& error)
        {
            if (!value)
            {
                return true;
            }
            if (value->is_null())
            {
                return true;
            }
            if (!value->is_object())
            {
                error = std::string(label) + " must be an object keyed by register index";
                return false;
            }
            for (const Json::Member& member : value->as_object())
            {
                int index = 0;
                if (!parse_register_index(member.first, index))
                {
                    error = std::string("invalid ") + label + " key: " + member.first;
                    return false;
                }
                if (index < 0 || index >= 16)
                {
                    error = std::string(label) + " index out of range: " + member.first;
                    return false;
                }
                std::array<int, 4> values{};
                if (!read_register_values(member.second, values, allow_bool, error))
                {
                    error = std::string(label) + " " + member.first + ": " + error;
                    return false;
                }
                registers[index] = values;
            }
            return true;
        }

        const char* animation_source_name(AnimationSource source)
        {
            switch (source)
            {
                case AnimationSource::Time:
                    return "time";
                case AnimationSource::Delta:
                    return "delta";
                case AnimationSource::Frame:
                    return "frame";
            }
            return "time";
        }

        bool read_animations(const Json* value, std::vector<RegisterAnimation>& animations, std::string& error)
        {
            animations.clear();
            if (!value || value->is_null())
            {
                return true;
            }
            if (!value->is_array())
            {
                error = "animations must be an array";
                return false;
            }

            int ordinal = 0;
            for (const Json& item : value->as_array())
            {
                std::string prefix = "animation " + std::to_string(ordinal) + ": ";
                if (!item.is_object())
                {
                    error = prefix + "must be an object";
                    return false;
                }

                RegisterAnimation animation;

                if (item.has("stage"))
                {
                    if (!item.find("stage")->is_string())
                    {
                        error = prefix + "stage must be a string";
                        return false;
                    }
                    std::string stage = lowercase(item.get_string("stage"));
                    if (stage != "ps" && stage != "vs")
                    {
                        error = prefix + "unknown stage: " + stage;
                        return false;
                    }
                    animation.stage = stage;
                }

                if (item.has("register"))
                {
                    const Json* register_value = item.find("register");
                    if (!register_value->is_number())
                    {
                        error = prefix + "register must be an integer";
                        return false;
                    }
                    double raw_index = register_value->as_number();
                    if (raw_index != std::floor(raw_index))
                    {
                        error = prefix + "register must be an integer";
                        return false;
                    }
                    animation.index = static_cast<int>(raw_index);
                }

                if (item.has("component"))
                {
                    if (!item.find("component")->is_string())
                    {
                        error = prefix + "component must be a string";
                        return false;
                    }
                    std::string component = lowercase(item.get_string("component"));
                    if (component != "all" && component != "x" && component != "y" && component != "z" && component != "w")
                    {
                        error = prefix + "unknown component: " + component;
                        return false;
                    }
                    animation.component = component;
                }

                if (item.has("source"))
                {
                    if (!item.find("source")->is_string())
                    {
                        error = prefix + "source must be a string";
                        return false;
                    }
                    std::string source = lowercase(item.get_string("source"));
                    if (source == "time")
                    {
                        animation.source = AnimationSource::Time;
                    }
                    else if (source == "delta")
                    {
                        animation.source = AnimationSource::Delta;
                    }
                    else if (source == "frame")
                    {
                        animation.source = AnimationSource::Frame;
                    }
                    else
                    {
                        error = prefix + "unknown source: " + source;
                        return false;
                    }
                }

                auto read_number = [&](const char* key, double& target) {
                    if (!item.has(key))
                    {
                        return true;
                    }
                    const Json* number = item.find(key);
                    if (!number->is_number())
                    {
                        error = prefix + key + " must be a number";
                        return false;
                    }
                    target = number->as_number();
                    return true;
                };

                if (!read_number("scale", animation.scale) || !read_number("offset", animation.offset) || !read_number("wrap", animation.wrap))
                {
                    return false;
                }

                if (animation.wrap <= 0.0)
                {
                    animation.wrap = 0.0;
                }

                int limit = animation.stage == "vs" ? 256 : 224;
                if (animation.index < 0 || animation.index >= limit)
                {
                    error = prefix + "register index out of range for " + animation.stage;
                    return false;
                }

                animations.push_back(std::move(animation));
                ++ordinal;
            }
            return true;
        }

        bool known_surface(const std::string& name)
        {
            std::string value = lowercase(name);
            return value == "terrain" || value == "object" || value == "sky" || value == "skydome" || value == "screen";
        }

        bool read_camera(const Json* value, Camera& camera, std::string& error)
        {
            if (!value)
            {
                return true;
            }
            if (!value->is_object())
            {
                error = "camera must be an object";
                return false;
            }
            camera.target = read_vec3(value->find("target"), camera.target);
            camera.yaw_degrees = read_float(*value, "yaw", camera.yaw_degrees);
            camera.pitch_degrees = read_float(*value, "pitch", camera.pitch_degrees);
            camera.distance = read_float(*value, "distance", camera.distance);
            camera.fov_degrees = read_float(*value, "fov", camera.fov_degrees);
            camera.near_plane = read_float(*value, "near", camera.near_plane);
            camera.far_plane = read_float(*value, "far", camera.far_plane);
            return true;
        }

        Json write_camera(const Camera& camera)
        {
            Json value;
            value.set("target", write_vec3(camera.target));
            value.set("yaw", static_cast<double>(camera.yaw_degrees));
            value.set("pitch", static_cast<double>(camera.pitch_degrees));
            value.set("distance", static_cast<double>(camera.distance));
            value.set("fov", static_cast<double>(camera.fov_degrees));
            value.set("near", static_cast<double>(camera.near_plane));
            value.set("far", static_cast<double>(camera.far_plane));
            return value;
        }

        bool read_render_state(const Json* value, RenderState& state, std::string& error)
        {
            if (!value)
            {
                return true;
            }
            if (!value->is_object())
            {
                error = "render must be an object";
                return false;
            }
            state.blend = blend_from_name(lowercase(value->get_string("blend", blend_name(state.blend))));
            state.cull = cull_from_name(lowercase(value->get_string("cull", cull_name(state.cull))));
            state.depth_test = read_bool(*value, "depth_test", state.depth_test);
            state.depth_write = read_bool(*value, "depth_write", state.depth_write);
            state.wireframe = read_bool(*value, "wireframe", state.wireframe);
            state.clear_color = read_vec3(value->find("clear_color"), state.clear_color);
            return true;
        }

        Json write_render_state(const RenderState& state)
        {
            Json value;
            value.set("blend", blend_name(state.blend));
            value.set("cull", cull_name(state.cull));
            value.set("depth_test", state.depth_test);
            value.set("depth_write", state.depth_write);
            value.set("wireframe", state.wireframe);
            value.set("clear_color", write_vec3(state.clear_color));
            return value;
        }

        void read_surface_params(const Json* value, SurfaceParams& params)
        {
            if (!value || !value->is_object())
            {
                return;
            }
            params.size = read_float(*value, "size", params.size);
            params.grid = read_int(*value, "grid", params.grid);
            params.height_amplitude = read_float(*value, "height_amplitude", params.height_amplitude);
            params.height_frequency = read_float(*value, "height_frequency", params.height_frequency);
            params.height_seed = read_int(*value, "height_seed", params.height_seed);
            params.amount = read_float(*value, "amount", params.amount);
            params.amount_variation = read_float(*value, "amount_variation", params.amount_variation);
            params.cover = read_float(*value, "cover", params.cover);
            params.depth = read_float(*value, "depth", params.depth);
            params.vertex_light = read_bool(*value, "vertex_light", params.vertex_light);
            params.sun_direction = read_vec3(value->find("sun_direction"), params.sun_direction);
            params.sun_color = read_vec3(value->find("sun_color"), params.sun_color);
            params.sun_intensity = read_float(*value, "sun_intensity", params.sun_intensity);
            params.ambient_color = read_vec3(value->find("ambient_color"), params.ambient_color);
            params.model_translation = read_vec3(value->find("model_translation"), params.model_translation);
            params.auto_model_translation = read_bool(*value, "auto_model_translation", params.auto_model_translation);
            params.sky_radius = read_float(*value, "sky_radius", params.sky_radius);
            params.sky_height = read_float(*value, "sky_height", params.sky_height);
            params.sky_tile = read_float(*value, "sky_tile", params.sky_tile);
            params.sky_scroll_u = read_float(*value, "sky_scroll_u", params.sky_scroll_u);
            params.sky_scroll_v = read_float(*value, "sky_scroll_v", params.sky_scroll_v);
            params.sky_segments = read_int(*value, "sky_segments", params.sky_segments);
            params.sky_rings = read_int(*value, "sky_rings", params.sky_rings);
            params.sky_elevation_limit = read_bool(*value, "sky_elevation_limit", params.sky_elevation_limit);
            params.box_size = read_vec3(value->find("box_size"), params.box_size);
            params.box_subdivisions = read_int(*value, "box_subdivisions", params.box_subdivisions);
        }

        Json write_surface_params(const SurfaceParams& params)
        {
            Json value;
            value.set("size", static_cast<double>(params.size));
            value.set("grid", params.grid);
            value.set("height_amplitude", static_cast<double>(params.height_amplitude));
            value.set("height_frequency", static_cast<double>(params.height_frequency));
            value.set("height_seed", params.height_seed);
            value.set("amount", static_cast<double>(params.amount));
            value.set("amount_variation", static_cast<double>(params.amount_variation));
            value.set("cover", static_cast<double>(params.cover));
            value.set("depth", static_cast<double>(params.depth));
            value.set("vertex_light", params.vertex_light);
            value.set("sun_direction", write_vec3(params.sun_direction));
            value.set("sun_color", write_vec3(params.sun_color));
            value.set("sun_intensity", static_cast<double>(params.sun_intensity));
            value.set("ambient_color", write_vec3(params.ambient_color));
            value.set("model_translation", write_vec3(params.model_translation));
            value.set("auto_model_translation", params.auto_model_translation);
            value.set("sky_radius", static_cast<double>(params.sky_radius));
            value.set("sky_height", static_cast<double>(params.sky_height));
            value.set("sky_tile", static_cast<double>(params.sky_tile));
            value.set("sky_scroll_u", static_cast<double>(params.sky_scroll_u));
            value.set("sky_scroll_v", static_cast<double>(params.sky_scroll_v));
            value.set("sky_segments", params.sky_segments);
            value.set("sky_rings", params.sky_rings);
            value.set("sky_elevation_limit", params.sky_elevation_limit);
            value.set("box_size", write_vec3(params.box_size));
            value.set("box_subdivisions", params.box_subdivisions);
            return value;
        }

        Json write_registers(const std::map<int, Vec4>& registers)
        {
            Json value = Json(Json::Object{});
            for (const auto& [index, register_value] : registers)
            {
                value.set(std::to_string(index), write_vec4(register_value));
            }
            return value;
        }

        Json write_sampler_entry(const std::string& texture, const SamplerState& state)
        {
            Json value;
            value.set("texture", texture);
            value.set("filter", texture_filter_name(state.filter));
            value.set("address_u", texture_address_name(state.address_u));
            value.set("address_v", texture_address_name(state.address_v));
            value.set("address_w", texture_address_name(state.address_w));
            value.set("min_lod", static_cast<double>(state.min_lod));
            value.set("max_lod", static_cast<double>(state.max_lod));
            value.set("lod_bias", static_cast<double>(state.lod_bias));
            value.set("max_anisotropy", state.max_anisotropy);
            value.set("srgb", state.srgb);
            Json border = Json::Array{};
            for (float component : state.border_color)
            {
                border.push(static_cast<double>(component));
            }
            value.set("border_color", border);
            return value;
        }

        Json write_sampler_map(const std::map<int, std::string>& samplers, const std::map<int, SamplerState>& states)
        {
            Json value = Json(Json::Object{});
            for (const auto& [index, id] : samplers)
            {
                auto state = states.find(index);
                if (state == states.end())
                {
                    value.set(std::to_string(index), id);
                }
                else
                {
                    value.set(std::to_string(index), write_sampler_entry(id, state->second));
                }
            }
            return value;
        }

        Json write_int_registers(const std::map<int, std::array<int, 4>>& registers)
        {
            Json value = Json(Json::Object{});
            for (const auto& [index, data] : registers)
            {
                Json array = Json::Array{};
                for (int item : data)
                {
                    array.push(item);
                }
                value.set(std::to_string(index), array);
            }
            return value;
        }

        Json write_bool_registers(const std::map<int, std::array<int, 4>>& registers)
        {
            Json value = Json(Json::Object{});
            for (const auto& [index, data] : registers)
            {
                Json array = Json::Array{};
                for (int item : data)
                {
                    array.push(item != 0);
                }
                value.set(std::to_string(index), array);
            }
            return value;
        }

        Json write_animations(const std::vector<RegisterAnimation>& animations)
        {
            Json value = Json::Array{};
            for (const RegisterAnimation& animation : animations)
            {
                Json item;
                item.set("stage", animation.stage);
                item.set("register", animation.index);
                item.set("component", animation.component);
                item.set("source", animation_source_name(animation.source));
                item.set("scale", animation.scale);
                item.set("offset", animation.offset);
                item.set("wrap", animation.wrap);
                value.push(std::move(item));
            }
            return value;
        }

        bool preset_from_json(const Json& document, Preset& preset, std::string& error)
        {
            if (!document.is_object())
            {
                error = "the scenario must be a JSON object";
                return false;
            }

            preset.id = document.get_string("id");
            preset.label = document.get_string("label", preset.id);
            preset.pixel = document.get_string("pixel");
            preset.vertex = document.get_string("vertex");

            std::string surface = document.get_string("surface", "object");
            if (!known_surface(surface))
            {
                error = "unknown surface type: " + surface;
                return false;
            }
            preset.surface = surface_from_name(lowercase(surface));

            if (!read_camera(document.find("camera"), preset.camera, error))
            {
                return false;
            }
            if (!read_render_state(document.find("render"), preset.render_state, error))
            {
                return false;
            }
            read_surface_params(document.find("surface_params"), preset.surface_params);

            if (!read_animations(document.find("animations"), preset.animations, error))
            {
                return false;
            }

            if (!read_register_map(document.find("pixel_registers"), preset.pixel_registers, 224, error))
            {
                return false;
            }
            if (!read_register_map(document.find("vertex_registers"), preset.vertex_registers, 256, error))
            {
                return false;
            }
            if (!read_sampler_map(document.find("samplers"), "samplers", preset.samplers, preset.sampler_states, error))
            {
                return false;
            }
            if (!read_sampler_map(document.find("vertex_samplers"), "vertex_samplers", preset.vertex_samplers, preset.vertex_sampler_states, error))
            {
                return false;
            }
            if (!read_int_register_map(document.find("pixel_int_registers"), "pixel_int_registers", preset.pixel_int_registers, false, error))
            {
                return false;
            }
            if (!read_int_register_map(document.find("pixel_bool_registers"), "pixel_bool_registers", preset.pixel_bool_registers, true, error))
            {
                return false;
            }
            if (!read_int_register_map(document.find("vertex_int_registers"), "vertex_int_registers", preset.vertex_int_registers, false, error))
            {
                return false;
            }
            if (!read_int_register_map(document.find("vertex_bool_registers"), "vertex_bool_registers", preset.vertex_bool_registers, true, error))
            {
                return false;
            }

            if (preset.id.empty())
            {
                error = "the scenario is missing its id";
                return false;
            }
            if (preset.label.empty())
            {
                preset.label = preset.id;
            }
            return true;
        }

        Json preset_to_json(const Preset& preset)
        {
            Json document;
            document.set("id", preset.id);
            document.set("label", preset.label);
            document.set("pixel", preset.pixel);
            document.set("vertex", preset.vertex);
            document.set("surface", surface_name(preset.surface));
            document.set("camera", write_camera(preset.camera));
            document.set("render", write_render_state(preset.render_state));
            document.set("surface_params", write_surface_params(preset.surface_params));
            document.set("pixel_registers", write_registers(preset.pixel_registers));
            document.set("vertex_registers", write_registers(preset.vertex_registers));
            document.set("samplers", write_sampler_map(preset.samplers, preset.sampler_states));
            if (!preset.vertex_samplers.empty() || !preset.vertex_sampler_states.empty())
            {
                document.set("vertex_samplers", write_sampler_map(preset.vertex_samplers, preset.vertex_sampler_states));
            }
            if (!preset.pixel_int_registers.empty())
            {
                document.set("pixel_int_registers", write_int_registers(preset.pixel_int_registers));
            }
            if (!preset.pixel_bool_registers.empty())
            {
                document.set("pixel_bool_registers", write_bool_registers(preset.pixel_bool_registers));
            }
            if (!preset.vertex_int_registers.empty())
            {
                document.set("vertex_int_registers", write_int_registers(preset.vertex_int_registers));
            }
            if (!preset.vertex_bool_registers.empty())
            {
                document.set("vertex_bool_registers", write_bool_registers(preset.vertex_bool_registers));
            }
            document.set("animations", write_animations(preset.animations));
            return document;
        }
    } // namespace

    bool ScenarioLibrary::load(const std::vector<std::string>& paths, std::string& error)
    {
        clear();
        for (const std::string& path : paths)
        {
            Preset preset;
            std::string load_error;
            if (!load_scenario_file(path, preset, load_error))
            {
                error = load_error;
                clear();
                return false;
            }
            auto existing = std::find_if(presets_.begin(), presets_.end(), [&](const Preset& item) { return item.id == preset.id; });
            if (existing != presets_.end())
            {
                error = path + ": duplicate scenario id \"" + preset.id + "\"";
                clear();
                return false;
            }
            presets_.push_back(std::move(preset));
        }
        return true;
    }

    void ScenarioLibrary::clear()
    {
        presets_.clear();
    }

    const std::vector<Preset>& ScenarioLibrary::all() const
    {
        return presets_;
    }

    const Preset* ScenarioLibrary::find(const std::string& id) const
    {
        for (const Preset& preset : presets_)
        {
            if (preset.id == id)
            {
                return &preset;
            }
        }
        return nullptr;
    }

    const Preset* ScenarioLibrary::find_for_pixel(const std::string& pixel) const
    {
        if (pixel.empty())
        {
            return nullptr;
        }
        for (const Preset& preset : presets_)
        {
            if (preset.pixel == pixel)
            {
                return &preset;
            }
        }
        return nullptr;
    }

    std::vector<std::string> ScenarioLibrary::ids() const
    {
        std::vector<std::string> result;
        result.reserve(presets_.size());
        for (const Preset& preset : presets_)
        {
            result.push_back(preset.id);
        }
        return result;
    }

    bool ScenarioLibrary::empty() const
    {
        return presets_.empty();
    }

    bool load_scenario_file(const std::string& path, Preset& preset, std::string& error)
    {
        Json document;
        if (!Json::load_file(path, document, error))
        {
            return false;
        }
        if (!preset_from_json(document, preset, error))
        {
            error = path + ": " + error;
            return false;
        }
        if (preset.id.empty())
        {
            preset.id = fs::path(path).stem().string();
        }
        if (preset.label.empty())
        {
            preset.label = preset.id;
        }
        preset.source_path = normalized_path(path);
        return true;
    }

    bool save_scenario_file(const std::string& path, const Preset& preset, std::string& error)
    {
        return Json::save_file(path, preset_to_json(preset), error, 2);
    }
} // namespace psl
