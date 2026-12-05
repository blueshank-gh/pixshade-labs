#include "app_internal.h"
#include "data/json.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace psl
{
    using namespace app_detail;

    void App::open_scenario_dialog(ScenarioDialogAction action)
    {
        scenario_dialog_action = action;
        scenario_dialog_open = true;
        scenario_dialog_error.clear();
        std::string name = "My Scenario";
        const Preset* current = scenarios.find(preset_id);
        if (current && action == ScenarioDialogAction::Duplicate)
        {
            name = current->label + " copy";
        }
        else if (current && action == ScenarioDialogAction::Rename)
        {
            name = current->label;
        }
        std::snprintf(scenario_name_buffer, sizeof(scenario_name_buffer), "%s", name.c_str());
    }

    std::string App::ensure_scenario_directory(std::string& error)
    {
        if (!project_loaded || project.is_scratch())
        {
            error = "scenario editing requires a manifest-based project";
            return {};
        }
        std::vector<std::string> roots = project.manifest().scenarios;
        std::string directory;
        for (const std::string& root : roots)
        {
            std::string resolved = project.resolve(root);
            if (directory_exists(resolved))
            {
                directory = resolved;
                break;
            }
        }
        if (directory.empty())
        {
            for (const std::string& root : roots)
            {
                std::string resolved = project.resolve(root);
                if (!file_exists(resolved) && !directory_exists(resolved))
                {
                    directory = resolved;
                    break;
                }
            }
        }
        bool changed = false;
        if (directory.empty())
        {
            directory = path_join(project.root(), "scenarios");
            roots.push_back(manifest_relative_path(project.root(), directory));
            project.set_scenarios(roots);
            changed = true;
        }
        std::error_code code;
        std::filesystem::create_directories(std::filesystem::path(directory), code);
        if (code)
        {
            error = "could not create " + directory;
            return {};
        }
        if (changed && !project.save_manifest(error))
        {
            return {};
        }
        return directory;
    }

    bool App::reload_scenarios(std::string& error)
    {
        ScenarioLibrary next;
        std::vector<std::string> paths = project.scenario_paths();
        if (!paths.empty() && !next.load(paths, error))
        {
            return false;
        }
        scenarios = std::move(next);
        if (!preset_id.empty() && !scenarios.find(preset_id))
        {
            preset_id.clear();
            state_dirty = true;
        }
        return true;
    }

    void App::capture_current_preset(Preset& preset) const
    {
        preset.pixel = ps_name;
        preset.vertex = vs_name;
        preset.surface = surface;
        preset.surface_params = surface_params;
        preset.camera = camera;
        preset.render_state = render_state;
        preset.animations = animations;
        preset.pixel_registers.clear();
        preset.vertex_registers.clear();
        preset.samplers.clear();
        preset.sampler_states.clear();
        preset.vertex_samplers.clear();
        preset.vertex_sampler_states.clear();
        preset.pixel_int_registers.clear();
        preset.pixel_bool_registers.clear();
        preset.vertex_int_registers.clear();
        preset.vertex_bool_registers.clear();

        auto capture_registers = [](std::map<int, Vec4>& out, const StageEdit& edit, int limit) {
            for (int index = 0; index < limit; ++index)
            {
                if (any_nonzero(edit.base[index]))
                {
                    out[index] = edit.base[index];
                }
            }
            for (const auto& [index, value] : edit.overrides)
            {
                if (index >= 0 && index < limit)
                {
                    out[index] = value;
                }
            }
        };

        auto pixel_edit = ps_edits.find(ps_name);
        if (pixel_edit != ps_edits.end())
        {
            capture_registers(preset.pixel_registers, pixel_edit->second, 224);
        }
        auto vertex_edit = vs_edits.find(vs_name);
        if (vertex_edit != vs_edits.end())
        {
            capture_registers(preset.vertex_registers, vertex_edit->second, 256);
        }
        auto samplers = sampler_choices.find(ps_name);
        if (samplers != sampler_choices.end())
        {
            for (const auto& [index, id] : samplers->second)
            {
                if (!id.empty())
                {
                    preset.samplers[index] = id;
                }
            }
        }

        auto pixel_states = sampler_states.find(ps_name);
        if (pixel_states != sampler_states.end())
        {
            for (const auto& [index, state] : pixel_states->second)
            {
                if (index >= 0 && index < 16)
                {
                    preset.sampler_states[index] = state;
                }
            }
        }

        for (const auto& [index, id] : vertex_sampler_choices)
        {
            if (index >= 0 && index < 4 && !id.empty())
            {
                preset.vertex_samplers[index] = id;
            }
        }
        for (const auto& [index, state] : vertex_sampler_states)
        {
            if (index >= 0 && index < 4)
            {
                preset.vertex_sampler_states[index] = state;
            }
        }

        auto capture_int_registers = [](std::map<int, std::array<int, 4>>& out, const std::map<int, std::array<int, 4>>& source) {
            for (const auto& [index, values] : source)
            {
                if (index >= 0 && index < 16)
                {
                    out[index] = values;
                }
            }
        };

        auto pixel_int = ps_int_registers.find(ps_name);
        if (pixel_int != ps_int_registers.end())
        {
            capture_int_registers(preset.pixel_int_registers, pixel_int->second);
        }
        auto pixel_bool = ps_bool_registers.find(ps_name);
        if (pixel_bool != ps_bool_registers.end())
        {
            capture_int_registers(preset.pixel_bool_registers, pixel_bool->second);
        }
        auto vertex_int = vs_int_registers.find(vs_name);
        if (vertex_int != vs_int_registers.end())
        {
            capture_int_registers(preset.vertex_int_registers, vertex_int->second);
        }
        auto vertex_bool = vs_bool_registers.find(vs_name);
        if (vertex_bool != vs_bool_registers.end())
        {
            capture_int_registers(preset.vertex_bool_registers, vertex_bool->second);
        }
    }

    bool App::save_current_scenario(std::string& error)
    {
        if (!project_loaded || project.is_scratch())
        {
            error = "scenario editing requires a manifest-based project";
            return false;
        }
        const Preset* source = scenarios.find(preset_id);
        if (!source)
        {
            error = "select a scenario to save";
            return false;
        }
        if (source->source_path.empty())
        {
            error = "the selected scenario has no file";
            return false;
        }
        if (!project.is_inside_root(source->source_path))
        {
            error = "scenario path is outside the project: " + source->source_path;
            return false;
        }
        Preset preset = *source;
        capture_current_preset(preset);
        if (!save_scenario_file(source->source_path, preset, error))
        {
            return false;
        }
        if (!reload_scenarios(error))
        {
            return false;
        }
        status = "saved scenario " + preset.label;
        return true;
    }

    bool App::create_scenario(const std::string& name, std::string& error)
    {
        if (!project_loaded || project.is_scratch())
        {
            error = "scenario editing requires a manifest-based project";
            return false;
        }
        std::string label = trim_string(name);
        if (label.empty())
        {
            error = "the scenario needs a name";
            return false;
        }
        if (ps_name.empty())
        {
            error = "select a pixel shader before creating a scenario";
            return false;
        }
        std::string id = slugify(label, "scenario");
        for (const Preset& preset : scenarios.all())
        {
            if (lowercase(preset.id) == id)
            {
                error = "a scenario with the id \"" + id + "\" already exists";
                return false;
            }
            if (lowercase(preset.label) == lowercase(label))
            {
                error = "a scenario named \"" + label + "\" already exists";
                return false;
            }
        }
        std::string directory = ensure_scenario_directory(error);
        if (directory.empty())
        {
            return false;
        }
        Preset preset;
        preset.id = id;
        preset.label = label;
        capture_current_preset(preset);
        std::string path = unique_path(directory, id, ".json");
        if (!project.is_inside_root(path))
        {
            error = "scenario path is outside the project: " + path;
            return false;
        }
        if (!save_scenario_file(path, preset, error))
        {
            return false;
        }
        bool manifest_changed = false;
        if (project.manifest().default_scenario.empty())
        {
            project.set_default_scenario(id);
            manifest_changed = true;
        }
        if (manifest_changed && !project.save_manifest(error))
        {
            std::error_code code;
            std::filesystem::remove(std::filesystem::path(path), code);
            return false;
        }
        if (!reload_scenarios(error))
        {
            return false;
        }
        preset_id = id;
        state_dirty = true;
        status = "created scenario " + label;
        return true;
    }

    bool App::duplicate_current_scenario(const std::string& name, std::string& error)
    {
        const Preset* source = scenarios.find(preset_id);
        if (!source)
        {
            error = "select a scenario to duplicate";
            return false;
        }
        std::string label = trim_string(name);
        if (label.empty())
        {
            error = "the scenario needs a name";
            return false;
        }
        std::string id = slugify(label, "scenario");
        for (const Preset& preset : scenarios.all())
        {
            if (lowercase(preset.id) == id)
            {
                error = "a scenario with the id \"" + id + "\" already exists";
                return false;
            }
            if (lowercase(preset.label) == lowercase(label))
            {
                error = "a scenario named \"" + label + "\" already exists";
                return false;
            }
        }
        std::string directory = ensure_scenario_directory(error);
        if (directory.empty())
        {
            return false;
        }
        Preset copy = *source;
        copy.id = id;
        copy.label = label;
        copy.source_path.clear();
        std::string path = unique_path(directory, id, ".json");
        if (!project.is_inside_root(path))
        {
            error = "scenario path is outside the project: " + path;
            return false;
        }
        if (!save_scenario_file(path, copy, error))
        {
            return false;
        }
        bool manifest_changed = false;
        if (project.manifest().default_scenario.empty())
        {
            project.set_default_scenario(id);
            manifest_changed = true;
        }
        if (manifest_changed && !project.save_manifest(error))
        {
            std::error_code code;
            std::filesystem::remove(std::filesystem::path(path), code);
            return false;
        }
        if (!reload_scenarios(error))
        {
            return false;
        }
        preset_id = id;
        state_dirty = true;
        status = "duplicated scenario as " + label;
        return true;
    }

    bool App::rename_current_scenario(const std::string& name, std::string& error)
    {
        const Preset* source = scenarios.find(preset_id);
        if (!source)
        {
            error = "select a scenario to rename";
            return false;
        }
        if (source->source_path.empty())
        {
            error = "the selected scenario has no file";
            return false;
        }
        if (!project.is_inside_root(source->source_path))
        {
            error = "scenario path is outside the project: " + source->source_path;
            return false;
        }
        std::string label = trim_string(name);
        if (label.empty())
        {
            error = "the scenario needs a name";
            return false;
        }
        for (const Preset& preset : scenarios.all())
        {
            if (preset.id != source->id && lowercase(preset.label) == lowercase(label))
            {
                error = "a scenario named \"" + label + "\" already exists";
                return false;
            }
        }
        Preset updated = *source;
        updated.label = label;
        if (!save_scenario_file(source->source_path, updated, error))
        {
            return false;
        }
        if (!reload_scenarios(error))
        {
            return false;
        }
        status = "renamed scenario to " + label;
        return true;
    }

    bool App::delete_current_scenario(std::string& error)
    {
        const Preset* source = scenarios.find(preset_id);
        if (!source)
        {
            error = "select a scenario to delete";
            return false;
        }
        if (source->source_path.empty())
        {
            error = "the selected scenario has no file";
            return false;
        }
        if (!project.is_inside_root(source->source_path))
        {
            error = "scenario path is outside the project: " + source->source_path;
            return false;
        }
        std::string id = source->id;
        std::string label = source->label;
        std::string path = source->source_path;
        std::error_code code;
        std::filesystem::remove(std::filesystem::path(path), code);
        if (code)
        {
            error = "could not delete " + path;
            return false;
        }
        bool manifest_changed = false;
        if (project.manifest().default_scenario == id)
        {
            project.set_default_scenario("");
            manifest_changed = true;
        }
        if (manifest_changed && !project.save_manifest(error))
        {
            return false;
        }
        if (!reload_scenarios(error))
        {
            return false;
        }
        preset_id.clear();
        state_dirty = true;
        status = "deleted scenario " + label;
        return true;
    }

    void App::reset_camera_to_preset()
    {
        if (const Preset* preset = scenarios.find(preset_id))
        {
            camera = preset->camera;
            camera.update();
            state_dirty = true;
        }
    }

    void App::fit_sky_radius_to_register()
    {
        float radius = ps_registers[3].w;
        if (radius >= 1.0f)
        {
            surface_params.sky_radius = radius;
            mark_mesh_dirty();
        }
    }
} // namespace psl