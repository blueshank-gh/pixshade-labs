#include "app_internal.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace psl
{
    using namespace app_detail;

    bool App::save_state(std::string* error)
    {
        if (state_path.empty())
        {
            return true;
        }
        return save_state_to(state_path, error);
    }

    bool App::save_state_to(const std::string& path, std::string* error)
    {
        Ini ini;
        ini.set("general", "preset", preset_id);
        ini.set("general", "pixel", ps_name);
        ini.set("general", "vertex", vs_name);
        ini.set("general", "surface", surface_name(surface));
        ini.set_bool("general", "animate", animate);
        ini.set_bool("general", "playing", playing);
        ini.set_float("general", "play_time", static_cast<float>(play_time));
        ini.set("general", "blend", blend_name(render_state.blend));
        ini.set("general", "cull", cull_name(render_state.cull));
        ini.set_bool("general", "depth_test", render_state.depth_test);
        ini.set_bool("general", "depth_write", render_state.depth_write);
        ini.set_bool("general", "wireframe", render_state.wireframe);
        ini.set_bool("general", "gradient_background", gradient_background);
        ini.set("general", "clear_color", vec3_text(render_state.clear_color));
        ini.set_int("general", "scene_width", scene_width);
        ini.set_int("general", "scene_height", scene_height);
        ini.set_bool("general", "sync_sky_radius", sync_sky_radius);
        ini.set_int("general", "library_tab", std::clamp(library_tab, 0, 2));
        ini.set_int("layout", "version", 1);
        static const char* const panel_keys[kPanelCount] = {
            "project", "shaders", "compiler", "viewport", "inspector", "workflow", "profiler", "code_editor",
        };
        for (int index = 0; index < kPanelCount; ++index)
        {
            ini.set_bool("panels", panel_keys[index], panel_visible[index]);
        }
        ini.set_bool("panels", "code_editor", editor.visible());
        ini.set_bool("general", "vsync", vsync);
        ini.set_int("general", "frame_rate_limit", std::clamp(frame_rate_limit, 0, 1000));
        ini.set_float("playback", "time_scale", time_scale);
        ini.set("workflow", "kind", workflow_kind == GraphKind::Scene ? "scene" : "shader");
        ini.set_int("workflow", "graph", active_shader_graph);
        ini.set_float("workflow", "height", workflow_height);
        ini.set_float("workflow", "library_width", library_width);
        ini.set_float("workflow", "inspector_width", inspector_width);

        ini.set("camera", "target", vec3_text(camera.target));
        ini.set_float("camera", "yaw", camera.yaw_degrees);
        ini.set_float("camera", "pitch", camera.pitch_degrees);
        ini.set_float("camera", "distance", camera.distance);
        ini.set_float("camera", "fov", camera.fov_degrees);
        ini.set_float("camera", "near", camera.near_plane);
        ini.set_float("camera", "far", camera.far_plane);

        ini.set_float("surface", "size", surface_params.size);
        ini.set_int("surface", "grid", surface_params.grid);
        ini.set_float("surface", "height_amplitude", surface_params.height_amplitude);
        ini.set_float("surface", "height_frequency", surface_params.height_frequency);
        ini.set_int("surface", "height_seed", surface_params.height_seed);
        ini.set_float("surface", "amount", surface_params.amount);
        ini.set_float("surface", "amount_variation", surface_params.amount_variation);
        ini.set_float("surface", "cover", surface_params.cover);
        ini.set_float("surface", "depth", surface_params.depth);
        ini.set_bool("surface", "vertex_light", surface_params.vertex_light);
        ini.set("surface", "sun_direction", vec3_text(surface_params.sun_direction));
        ini.set("surface", "sun_color", vec3_text(surface_params.sun_color));
        ini.set_float("surface", "sun_intensity", surface_params.sun_intensity);
        ini.set("surface", "ambient_color", vec3_text(surface_params.ambient_color));
        ini.set_bool("surface", "auto_model_translation", surface_params.auto_model_translation);
        ini.set("surface", "model_translation", vec3_text(surface_params.model_translation));
        ini.set_float("surface", "sky_radius", surface_params.sky_radius);
        ini.set_float("surface", "sky_height", surface_params.sky_height);
        ini.set_float("surface", "sky_tile", surface_params.sky_tile);
        ini.set_float("surface", "sky_scroll_u", surface_params.sky_scroll_u);
        ini.set_float("surface", "sky_scroll_v", surface_params.sky_scroll_v);
        ini.set_int("surface", "sky_segments", surface_params.sky_segments);
        ini.set_int("surface", "sky_rings", surface_params.sky_rings);
        ini.set_bool("surface", "sky_elevation_limit", surface_params.sky_elevation_limit);
        ini.set("surface", "box_size", vec3_text(surface_params.box_size));
        ini.set_int("surface", "box_subdivisions", surface_params.box_subdivisions);

        save_register_sections(ini, "ps", ps_edits, false);
        save_register_sections(ini, "vs", vs_edits, false);
        save_register_sections(ini, "over.ps", ps_edits, true);
        save_register_sections(ini, "over.vs", vs_edits, true);

        for (const auto& [name, choices] : sampler_choices)
        {
            for (const auto& [index, id] : choices)
            {
                ini.set("samplers." + name, std::to_string(index), id);
            }
        }

        for (const auto& [name, states] : sampler_states)
        {
            if (name.empty())
            {
                continue;
            }
            for (const auto& [index, state] : states)
            {
                if (index >= 0 && index < 16 && !(state == SamplerState{}))
                {
                    ini.set("samplerstates." + name, std::to_string(index), sampler_state_text(state));
                }
            }
        }

        for (const auto& [index, id] : vertex_sampler_choices)
        {
            if (index >= 0 && index < 4 && !id.empty())
            {
                ini.set("vertexsamplers", std::to_string(index), id);
            }
        }
        for (const auto& [index, state] : vertex_sampler_states)
        {
            if (index >= 0 && index < 4 && !(state == SamplerState{}))
            {
                ini.set("vertexsamplerstates", std::to_string(index), sampler_state_text(state));
            }
        }

        auto save_int_bool_sections = [&ini](const char* prefix, const std::map<std::string, std::map<int, std::array<int, 4>>>& maps) {
            for (const auto& [name, registers] : maps)
            {
                if (name.empty())
                {
                    continue;
                }
                std::string section = std::string(prefix) + "." + name;
                for (const auto& [index, values] : registers)
                {
                    if (index < 0 || index >= 16)
                    {
                        continue;
                    }
                    if (values[0] == 0 && values[1] == 0 && values[2] == 0 && values[3] == 0)
                    {
                        continue;
                    }
                    ini.set(section, std::to_string(index), int4_text(values));
                }
            }
        };
        save_int_bool_sections("pixelint", ps_int_registers);
        save_int_bool_sections("pixelbool", ps_bool_registers);
        save_int_bool_sections("vertexint", vs_int_registers);
        save_int_bool_sections("vertexbool", vs_bool_registers);

        std::string save_error;
        if (!ini.save(path, save_error))
        {
            status = save_error;
            if (error)
            {
                *error = save_error;
            }
            return false;
        }
        state_dirty = false;
        return true;
    }

    void App::save_register_sections(Ini& ini, const std::string& prefix, const std::map<std::string, StageEdit>& edits, bool overrides) const
    {
        int limit = prefix.find("vs") != std::string::npos || prefix.find("ps") == std::string::npos ? 256 : 224;
        for (const auto& [name, edit] : edits)
        {
            if (name.empty())
            {
                continue;
            }
            std::string section = prefix + "." + name;
            if (overrides)
            {
                for (const auto& [index, value] : edit.overrides)
                {
                    ini.set(section, register_key(index), vec4_text(value));
                }
            }
            else
            {
                for (int index = 0; index < limit; ++index)
                {
                    if (any_nonzero(edit.base[index]))
                    {
                        ini.set(section, register_key(index), vec4_text(edit.base[index]));
                    }
                }
            }
        }
    }

    bool App::load_state_from(const std::string& path)
    {
        Ini ini;
        std::string error;
        if (!ini.load(path, error))
        {
            return false;
        }

        preset_id = ini.get("general", "preset");
        ps_name = ini.get("general", "pixel");
        vs_name = ini.get("general", "vertex");
        surface = surface_from_name(ini.get("general", "surface", "sky"));
        animate = ini.get_bool("general", "animate", true);
        playing = ini.get_bool("general", "playing", true);
        play_time = ini.get_float("general", "play_time", 0.0f);
        render_state.blend = blend_from_name(ini.get("general", "blend", "opaque"));
        render_state.cull = cull_from_name(ini.get("general", "cull", "none"));
        render_state.depth_test = ini.get_bool("general", "depth_test", true);
        render_state.depth_write = ini.get_bool("general", "depth_write", true);
        render_state.wireframe = ini.get_bool("general", "wireframe", false);
        gradient_background = ini.get_bool("general", "gradient_background", true);
        render_state.clear_color = parse_vec3(ini.get("general", "clear_color"), render_state.clear_color);
        scene_width = ini.get_int("general", "scene_width", scene_width);
        scene_height = ini.get_int("general", "scene_height", scene_height);
        pending_scene_width = scene_width;
        pending_scene_height = scene_height;
        sync_sky_radius = ini.get_bool("general", "sync_sky_radius", false);
        library_tab = std::clamp(ini.get_int("general", "library_tab", 0), 0, 2);
        static const char* const panel_keys[kPanelCount] = {
            "project", "shaders", "compiler", "viewport", "inspector", "workflow", "profiler", "code_editor",
        };
        for (int index = 0; index < kPanelCount; ++index)
        {
            const bool default_visible = index != static_cast<int>(PanelId::CodeEditor);
            panel_visible[index] = ini.get_bool("panels", panel_keys[index], default_visible);
        }
        editor.set_visible(panel_visible[static_cast<int>(PanelId::CodeEditor)]);
        vsync = ini.get_bool("general", "vsync", true);
        frame_rate_limit = std::clamp(ini.get_int("general", "frame_rate_limit", 0), 0, 1000);
        time_scale = std::clamp(ini.get_float("playback", "time_scale", 1.0f), 0.0f, 4.0f);
        workflow_kind = lowercase(ini.get("workflow", "kind", "scene")) == "shader" ? GraphKind::Shader : GraphKind::Scene;
        active_shader_graph = ini.get_int("workflow", "graph", 0);
        workflow_height = ini.get_float("workflow", "height", workflow_height);
        library_width = ini.get_float("workflow", "library_width", library_width);
        inspector_width = ini.get_float("workflow", "inspector_width", inspector_width);

        camera.target = parse_vec3(ini.get("camera", "target"), camera.target);
        camera.yaw_degrees = ini.get_float("camera", "yaw", camera.yaw_degrees);
        camera.pitch_degrees = ini.get_float("camera", "pitch", camera.pitch_degrees);
        camera.distance = ini.get_float("camera", "distance", camera.distance);
        camera.fov_degrees = ini.get_float("camera", "fov", camera.fov_degrees);
        camera.near_plane = ini.get_float("camera", "near", camera.near_plane);
        camera.far_plane = ini.get_float("camera", "far", camera.far_plane);

        surface_params.size = ini.get_float("surface", "size", surface_params.size);
        surface_params.grid = ini.get_int("surface", "grid", surface_params.grid);
        surface_params.height_amplitude = ini.get_float("surface", "height_amplitude", surface_params.height_amplitude);
        surface_params.height_frequency = ini.get_float("surface", "height_frequency", surface_params.height_frequency);
        surface_params.height_seed = ini.get_int("surface", "height_seed", surface_params.height_seed);
        surface_params.amount = ini.get_float("surface", "amount", surface_params.amount);
        surface_params.amount_variation = ini.get_float("surface", "amount_variation", surface_params.amount_variation);
        surface_params.cover = ini.get_float("surface", "cover", surface_params.cover);
        surface_params.depth = ini.get_float("surface", "depth", surface_params.depth);
        surface_params.vertex_light = ini.get_bool("surface", "vertex_light", surface_params.vertex_light);
        surface_params.sun_direction = parse_vec3(ini.get("surface", "sun_direction"), surface_params.sun_direction);
        surface_params.sun_color = parse_vec3(ini.get("surface", "sun_color"), surface_params.sun_color);
        surface_params.sun_intensity = ini.get_float("surface", "sun_intensity", surface_params.sun_intensity);
        surface_params.ambient_color = parse_vec3(ini.get("surface", "ambient_color"), surface_params.ambient_color);
        surface_params.auto_model_translation = ini.get_bool("surface", "auto_model_translation", surface_params.auto_model_translation);
        surface_params.model_translation = parse_vec3(ini.get("surface", "model_translation"), surface_params.model_translation);
        surface_params.sky_radius = ini.get_float("surface", "sky_radius", surface_params.sky_radius);
        surface_params.sky_height = ini.get_float("surface", "sky_height", surface_params.sky_height);
        surface_params.sky_tile = ini.get_float("surface", "sky_tile", surface_params.sky_tile);
        surface_params.sky_scroll_u = ini.get_float("surface", "sky_scroll_u", surface_params.sky_scroll_u);
        surface_params.sky_scroll_v = ini.get_float("surface", "sky_scroll_v", surface_params.sky_scroll_v);
        surface_params.sky_segments = ini.get_int("surface", "sky_segments", surface_params.sky_segments);
        surface_params.sky_rings = ini.get_int("surface", "sky_rings", surface_params.sky_rings);
        surface_params.sky_elevation_limit = ini.get_bool("surface", "sky_elevation_limit", surface_params.sky_elevation_limit);
        surface_params.box_size = parse_vec3(ini.get("surface", "box_size"), surface_params.box_size);
        surface_params.box_subdivisions = ini.get_int("surface", "box_subdivisions", surface_params.box_subdivisions);

        ps_edits.clear();
        vs_edits.clear();
        sampler_choices.clear();
        sampler_states.clear();
        vertex_sampler_choices.clear();
        vertex_sampler_states.clear();
        ps_int_registers.clear();
        ps_bool_registers.clear();
        vs_int_registers.clear();
        vs_bool_registers.clear();

        auto load_sections = [&](const std::string& prefix, std::map<std::string, StageEdit>& target, bool overrides) {
            for (const auto& [section, values] : ini.sections)
            {
                if (section.rfind(prefix + ".", 0) != 0)
                {
                    continue;
                }
                std::string name = section.substr(prefix.size() + 1);
                StageEdit& edit = target[name];
                for (const auto& [key, value] : values)
                {
                    int index = parse_register_key(key);
                    if (index < 0 || index >= 256)
                    {
                        continue;
                    }
                    if (overrides)
                    {
                        edit.overrides[index] = parse_vec4(value, Vec4());
                    }
                    else
                    {
                        edit.base[index] = parse_vec4(value, Vec4());
                    }
                }
            }
        };

        load_sections("ps", ps_edits, false);
        load_sections("vs", vs_edits, false);
        load_sections("over.ps", ps_edits, true);
        load_sections("over.vs", vs_edits, true);

        for (const auto& [section, values] : ini.sections)
        {
            if (section.rfind("samplers.", 0) != 0)
            {
                continue;
            }
            std::string name = section.substr(9);
            for (const auto& [key, value] : values)
            {
                try
                {
                    int index = std::stoi(key);
                    sampler_choices[name][index] = value;
                }
                catch (...)
                {
                }
            }
        }

        for (const auto& [section, values] : ini.sections)
        {
            const std::string sampler_prefix = "samplerstates.";
            if (section.rfind(sampler_prefix, 0) == 0)
            {
                std::string name = section.substr(sampler_prefix.size());
                for (const auto& [key, value] : values)
                {
                    try
                    {
                        int index = std::stoi(key);
                        if (index >= 0 && index < 16)
                        {
                            sampler_states[name][index] = parse_sampler_state_text(value, SamplerState{});
                        }
                    }
                    catch (...)
                    {
                    }
                }
            }
            else if (section == "vertexsamplers" || section == "vertexsamplerstates")
            {
                bool states = section == "vertexsamplerstates";
                for (const auto& [key, value] : values)
                {
                    try
                    {
                        int index = std::stoi(key);
                        if (index >= 0 && index < 4)
                        {
                            if (states)
                            {
                                vertex_sampler_states[index] = parse_sampler_state_text(value, SamplerState{});
                            }
                            else if (!value.empty())
                            {
                                vertex_sampler_choices[index] = value;
                            }
                        }
                    }
                    catch (...)
                    {
                    }
                }
            }
        }

        auto load_int_bool_sections = [&](const std::string& prefix, std::map<std::string, std::map<int, std::array<int, 4>>>& maps) {
            std::string section_prefix = prefix + ".";
            for (const auto& [section, values] : ini.sections)
            {
                if (section.rfind(section_prefix, 0) != 0)
                {
                    continue;
                }
                std::string name = section.substr(section_prefix.size());
                for (const auto& [key, value] : values)
                {
                    try
                    {
                        int index = std::stoi(key);
                        if (index >= 0 && index < 16)
                        {
                            maps[name][index] = parse_int4_text(value, std::array<int, 4>{});
                        }
                    }
                    catch (...)
                    {
                    }
                }
            }
        };
        load_int_bool_sections("pixelint", ps_int_registers);
        load_int_bool_sections("pixelbool", ps_bool_registers);
        load_int_bool_sections("vertexint", vs_int_registers);
        load_int_bool_sections("vertexbool", vs_bool_registers);

        ensure_edits(ps_name);
        ensure_edits(vs_name);
        mark_mesh_dirty();
        return true;
    }
} // namespace psl