#include "app_internal.h"
#include "data/json.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <string>
#include <vector>

namespace psl
{
    using namespace app_detail;

    bool App::open_project(const std::string& path, std::string& error)
    {
        const bool from_start_screen = !project_loaded;
        const bool workflow_requested = options.workflow;
        project_closing = false;
        if (project_loaded && !capture_mode && initialized)
        {
            std::string save_error;
            if (!save_project(save_error))
            {
                error = "could not save the current project: " + save_error;
                project_error = error;
                return false;
            }
        }

        Project next_project;
        std::string next_error;
        if (!next_project.open(path, next_error))
        {
            project_error = next_error;
            error = next_error;
            show_start_screen = true;
            return false;
        }

        ShaderLibrary next_library;
        if (!next_library.initialize(next_project.shader_config(), next_error))
        {
            project_error = next_error;
            error = next_error;
            show_start_screen = true;
            return false;
        }

        ScenarioLibrary next_scenarios;
        std::vector<std::string> scenario_paths = next_project.scenario_paths();
        if (!scenario_paths.empty() && !next_scenarios.load(scenario_paths, next_error))
        {
            project_error = next_error;
            error = next_error;
            show_start_screen = true;
            return false;
        }

        bool show_intro = initialized && !capture_mode;
        if (show_intro)
        {
            std::string snapshot_error;
            show_intro = renderer.snapshot_scene(snapshot_error);
        }
        project_intro_from_start = show_intro && from_start_screen && start_logo_center_y > 0.0f;
        project_intro_time = show_intro ? 0.0f : 1.0f;

        if (project_loaded)
        {
            close_project();
        }
        project = std::move(next_project);
        library = std::move(next_library);
        graphics_api = GraphicsApi::D3d9;
        graphics_api_from_name(lowercase(project.manifest().target_api), graphics_api);
        scenarios = std::move(next_scenarios);
        project_loaded = true;
        show_start_screen = false;
        project_error.clear();

        project_root = project.root();
        editor.set_project_root(project_root);
        shaders_directory = library.roots_summary();
        captures_directory = project.captures_directory();
        state_path = options.state_path.empty() ? project.state_path() : options.state_path;
        layout_path = (std::filesystem::path(state_path).parent_path() / "layout.ini").string();
        layout_load_pending = false;
        layout_default_pending = false;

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
        ps_name.clear();
        vs_name.clear();
        preset_id.clear();
        animations.clear();
        explorer = ProjectExplorer{};
        explorer_loaded = false;
        explorer_selection.clear();
        explorer_selections.clear();
        shader_selections.clear();
        shader_selection_anchor.clear();
        library_tab = 0;
        panel_visible.fill(true);
        panel_visible[static_cast<int>(PanelId::CodeEditor)] = false;
        panel_focus.fill(false);
        last_focused_panel = PanelId::Count;
        editor.set_visible(false);
        compile_error.clear();
        workflow_enabled = false;
        workflow_preview_material.clear();
        workflow_error.clear();
        workflow_kind = GraphKind::Scene;

        std::string graph_error;
        reset_graph_ui();
        clear_graph_history();
        load_graphs(graph_error);
        active_shader_graph = std::clamp(active_shader_graph, 0, std::max(0, static_cast<int>(shader_graphs.size()) - 1));
        graph_frame_requested = true;

        bool loaded_state = false;
        if (file_exists(state_path))
        {
            loaded_state = load_state_from(state_path);
        }
        if (loaded_state && !preset_id.empty())
        {
            if (const Preset* selected = scenarios.find(preset_id))
            {
                animations = selected->animations;
            }
            else
            {
                preset_id.clear();
            }
        }
        active_shader_graph = std::clamp(active_shader_graph, 0, std::max(0, static_cast<int>(shader_graphs.size()) - 1));

        if (renderer.device())
        {
            const int loaded_width = scene_width;
            const int loaded_height = scene_height;
            scene_width = renderer.scene_width();
            scene_height = renderer.scene_height();
            pending_scene_width = loaded_width;
            pending_scene_height = loaded_height;
        }

        std::error_code layout_code;
        const std::uintmax_t layout_size = std::filesystem::file_size(layout_path, layout_code);
        if (!layout_code && layout_size > 0)
        {
            layout_load_pending = true;
        }
        else
        {
            layout_default_pending = true;
        }

        if (!ps_name.empty() && !library.find(ps_name))
        {
            status = "saved pixel shader is missing: " + ps_name;
            ps_name.clear();
            preset_id.clear();
        }
        if (!vs_name.empty() && !library.find(vs_name))
        {
            status = "saved vertex shader is missing: " + vs_name;
            vs_name.clear();
        }

        auto preset_available = [&](const Preset& preset) {
            if (!preset.pixel.empty() && !library.find(preset.pixel))
            {
                return false;
            }
            if (!preset.vertex.empty() && !library.find(preset.vertex))
            {
                return false;
            }
            return true;
        };

        bool applied_preset = false;
        if (!options.preset.empty())
        {
            const Preset* preset = scenarios.find(options.preset);
            if (!preset || !preset_available(*preset))
            {
                error = "unknown or unavailable scenario: " + options.preset;
                project_loaded = false;
                close_project();
                project_error = error;
                return false;
            }
            apply_preset(*preset);
            applied_preset = true;
        }
        else if (!options.pixel.empty() || !options.vertex.empty())
        {
            apply_preset(make_default_preset(options.pixel, options.vertex));
            applied_preset = true;
        }
        else if (!loaded_state || ps_name.empty())
        {
            const Preset* initial = nullptr;
            if (!project.manifest().default_scenario.empty())
            {
                const Preset* candidate = scenarios.find(project.manifest().default_scenario);
                if (candidate && preset_available(*candidate))
                {
                    initial = candidate;
                }
            }
            if (!initial)
            {
                for (const Preset& preset : scenarios.all())
                {
                    if (preset_available(preset))
                    {
                        initial = &preset;
                        break;
                    }
                }
            }
            if (initial)
            {
                apply_preset(*initial);
                applied_preset = true;
            }
        }

        if (!options.surface.empty())
        {
            set_surface(surface_from_name(lowercase(options.surface)));
        }
        if (!options.pixel.empty())
        {
            select_pixel(options.pixel);
        }
        if (!options.vertex.empty())
        {
            select_vertex(options.vertex);
        }

        if (ps_name.empty())
        {
            std::vector<std::string> pixels = library.pixel_shaders();
            if (!pixels.empty())
            {
                select_pixel(pixels.front());
            }
        }
        if (vs_name.empty() && surface != SurfaceType::Screen)
        {
            std::vector<std::string> vertices = library.vertex_shaders();
            if (!vertices.empty())
            {
                select_vertex(vertices.front());
            }
        }

        if (ps_name.empty())
        {
            error = "the project has no pixel shaders";
            project_loaded = false;
            close_project();
            project_error = error;
            return false;
        }
        if (vs_name.empty() && surface != SurfaceType::Screen)
        {
            error = "the project has no vertex shaders";
            project_loaded = false;
            close_project();
            project_error = error;
            return false;
        }

        if (!applied_preset && !loaded_state)
        {
            surface = SurfaceType::Object;
            surface_params = SurfaceParams{};
            surface_params.auto_model_translation = false;
            camera = Camera{};
            render_state = RenderState{};
            render_state.cull = CullMode::None;
            animations.clear();
            mark_mesh_dirty();
        }

        ensure_edits(ps_name);
        ensure_edits(vs_name);
        ensure_sampler_defaults(ps_name);
        ensure_sampler_defaults(vs_name);

        camera.update();
        compile_active();
        if (!ps_name.empty())
        {
            last_compile_name = ps_name;
        }
        rebuild_registers();
        mark_mesh_dirty();

        workflow_enabled = false;
        if (scene_graph.loaded)
        {
            std::string workflow_failure;
            if (!enable_workflow(workflow_failure))
            {
                workflow_preview_material.clear();
                workflow_enabled = false;
                workflow_error = workflow_failure;
                status = "preview error: see Compiler tab";
            }
        }

        if (workflow_requested && !workflow_error.empty())
        {
            error = "workflow error: " + workflow_error;
            project_loaded = false;
            close_project();
            project_error = error;
            return false;
        }

        add_recent_project(path);
        save_recent_projects();
        frame_rate_pending = true;
        state_dirty = false;
        project_error.clear();
        project_error_dialog_open = false;
        shader_import_report.clear();
        shader_import_dialog_open = false;
        pending_shader_imports.clear();
        shader_import_error.clear();
        shader_import_destination.clear();
        new_shader_dialog_open = false;
        new_shader_error.clear();
        new_explorer_dialog_open = false;
        new_explorer_error.clear();
        update_window_title();
        status = workflow_error.empty() ? "project " + project.name() + " opened" : "preview error: see Compiler tab";
        options.preset.clear();
        options.surface.clear();
        options.pixel.clear();
        options.vertex.clear();
        options.workflow = false;
        options.state_path.clear();
        initialized = true;
        return true;
    }

    void App::request_close_project()
    {
        if (!project_loaded || !has_unsaved_changes())
        {
            start_project_close_transition();
            return;
        }
        pending_close = PendingClose::CloseProject;
        close_confirm_open = true;
        close_confirm_error.clear();
    }

    void App::start_project_close_transition()
    {
        if (!project_loaded || capture_mode)
        {
            close_project();
            return;
        }
        std::string error;
        bool snapped = false;
        if (graphics_api == GraphicsApi::D3d11 && d3d11_preview.available())
        {
            std::vector<uint8_t> pixels;
            int width = 0;
            int height = 0;
            if (d3d11_preview.capture(pixels, width, height, error))
            {
                snapped = renderer.snapshot_bgra(pixels, width, height, error);
            }
        }
        else if (graphics_api == GraphicsApi::D3d12 && d3d12_preview.available())
        {
            std::vector<uint8_t> pixels;
            int width = 0;
            int height = 0;
            if (d3d12_preview.capture(pixels, width, height, error))
            {
                snapped = renderer.snapshot_bgra(pixels, width, height, error);
            }
        }
        if (!snapped && !renderer.snapshot_scene(error))
        {
            close_project();
            return;
        }
        project_intro_time = 1.0f;
        project_closing = true;
        project_close_time = 0.0f;
    }

    void App::request_exit()
    {
        if (!capture_mode && project_loaded && has_unsaved_changes())
        {
            pending_close = PendingClose::Exit;
            close_confirm_open = true;
            close_confirm_error.clear();
            return;
        }
        running = false;
    }

    void App::close_project()
    {
        reset_graph_ui();
        clear_graph_history();
        save_layout();
        layout_path.clear();
        layout_load_pending = false;
        layout_default_pending = false;
        scripts.shutdown();
        editor.clear();
        explorer = ProjectExplorer{};
        explorer_loaded = false;
        explorer_selection.clear();
        explorer_selections.clear();
        shader_selections.clear();
        shader_selection_anchor.clear();
        library_tab = 0;
        project.close();
        graphics_api = GraphicsApi::D3d9;
        scenarios.clear();
        library = ShaderLibrary();
        project_loaded = false;
        show_start_screen = true;
        project_root.clear();
        shaders_directory.clear();
        captures_directory.clear();
        ps_name.clear();
        vs_name.clear();
        preset_id.clear();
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
        scene_graph = GraphDocument{};
        shader_graphs.clear();
        active_shader_graph = 0;
        selected_node = 0;
        workflow_enabled = false;
        workflow_preview_material.clear();
        workflow_error.clear();
        state_dirty = false;
        project_error.clear();
        project_error_dialog_open = false;
        shader_import_report.clear();
        shader_import_dialog_open = false;
        pending_shader_imports.clear();
        shader_import_error.clear();
        shader_import_destination.clear();
        new_shader_dialog_open = false;
        new_shader_error.clear();
        new_explorer_dialog_open = false;
        new_explorer_error.clear();
        compile_error.clear();
        status.clear();
        update_window_title();
    }

    void App::load_recent_projects()
    {
        recent_projects.clear();
        Ini ini;
        std::string error;
        if (!ini.load(config_path(), error))
        {
            return;
        }
        for (int index = 0; index < 10; ++index)
        {
            std::string path = ini.get("recent", std::to_string(index));
            if (path.empty() || !directory_exists(path) || !file_exists(path_join(path, "psl.project.json")))
            {
                continue;
            }
            if (std::find(recent_projects.begin(), recent_projects.end(), path) == recent_projects.end())
            {
                recent_projects.push_back(path);
            }
        }
    }

    void App::save_recent_projects()
    {
        Ini ini;
        for (std::size_t index = 0; index < recent_projects.size(); ++index)
        {
            ini.set("recent", std::to_string(index), recent_projects[index]);
        }
        std::string error;
        if (!ini.save(config_path(), error))
        {
            project_error = error;
        }
    }

    void App::remove_recent_project(const std::string& path)
    {
        std::string target = normalized_path(absolute_path(path));
        auto it = std::find(recent_projects.begin(), recent_projects.end(), target);
        if (it == recent_projects.end())
        {
            return;
        }
        recent_projects.erase(it);
        save_recent_projects();
        status = "removed " + file_name(target) + " from recent projects";
    }

    void App::add_recent_project(const std::string& path)
    {
        std::string normalized = normalized_path(absolute_path(path));
        recent_projects.erase(std::remove(recent_projects.begin(), recent_projects.end(), normalized), recent_projects.end());
        recent_projects.insert(recent_projects.begin(), normalized);
        if (recent_projects.size() > 10)
        {
            recent_projects.resize(10);
        }
    }

    bool App::open_template(const std::string& path)
    {
        std::string error;
        if (!open_project(path, error))
        {
            project_error = error;
            return false;
        }
        return true;
    }

    bool App::choose_directory(std::string& path)
    {
        Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        {
            project_error = "could not open the folder picker";
            return false;
        }
        DWORD dialog_options = 0;
        dialog->GetOptions(&dialog_options);
        dialog->SetOptions(dialog_options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        if (FAILED(dialog->Show(window)))
        {
            return false;
        }
        Microsoft::WRL::ComPtr<IShellItem> item;
        if (FAILED(dialog->GetResult(&item)))
        {
            return false;
        }
        PWSTR selected = nullptr;
        if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &selected)))
        {
            return false;
        }
        path = widen_to_utf8(selected);
        CoTaskMemFree(selected);
        return !path.empty();
    }

    bool App::request_open_project(const std::string& path, std::string& error)
    {
        if (project_loaded && has_unsaved_changes())
        {
            pending_close = PendingClose::OpenProject;
            pending_open_path = path;
            close_confirm_open = true;
            close_confirm_error.clear();
            return true;
        }
        return open_project(path, error);
    }

    void App::open_project_dialog()
    {
        std::string path;
        if (!choose_directory(path))
        {
            return;
        }
        std::string error;
        if (!request_open_project(path, error))
        {
            project_error = error;
        }
    }

    void App::open_new_project_dialog()
    {
        new_project_dialog_open = true;
        new_project_starter_graphs = true;
        new_project_error[0] = 0;
        std::snprintf(new_project_name, sizeof(new_project_name), "%s", "My Shader Project");
        std::string base = path_join(documents_directory(), "PixShade Labs");
        std::snprintf(new_project_location, sizeof(new_project_location), "%s", base.c_str());
    }

    bool App::create_project(const std::string& directory, const std::string& name, std::string& error)
    {
        ProjectCreateOptions create_options;
        create_options.directory = path_join(directory, name);
        create_options.name = name;
        create_options.starter_graphs = new_project_starter_graphs;
        Project created;
        if (!created.create(create_options, error))
        {
            return false;
        }
        if (!open_project(create_options.directory, error))
        {
            return false;
        }
        status = "created project " + name;
        return true;
    }

    bool App::open_example_as_copy(const std::string& path)
    {
        Project example;
        std::string error;
        if (!example.open(path, error))
        {
            project_error = error;
            return false;
        }
        std::string base = path_join(path_join(documents_directory(), "PixShade Labs"), "Examples");
        std::string destination = unique_path(base, slugify(example.name()), "");
        if (destination.empty())
        {
            project_error = "could not choose a destination for the example";
            return false;
        }
        if (!example.copy_to(destination, error))
        {
            project_error = error;
            return false;
        }
        if (!open_project(destination, error))
        {
            project_error = error;
            return false;
        }
        status = "opened example copy " + file_name(destination);
        return true;
    }

    bool App::has_unsaved_changes() const
    {
        if (state_dirty)
        {
            return true;
        }
        if (scene_graph.dirty)
        {
            return true;
        }
        for (const GraphDocument& document : shader_graphs)
        {
            if (document.dirty)
            {
                return true;
            }
        }
        return editor.has_dirty();
    }

    bool App::save_project(std::string& error)
    {
        if (!project_loaded)
        {
            error = "no project is open";
            return false;
        }
        std::vector<std::string> editor_saved_paths;
        if (!editor.save_all(editor_saved_paths, error))
        {
            return false;
        }
        editor.take_saved_paths();
        apply_editor_saved_paths(editor_saved_paths);
        if (!save_state(&error))
        {
            return false;
        }
        save_layout();
        if (!save_graphs(&error))
        {
            return false;
        }
        if (!project.is_scratch() && !project.save_manifest(error))
        {
            return false;
        }
        state_dirty = false;
        update_window_title();
        return true;
    }

    bool App::save_project_as(const std::string& destination, std::string& error)
    {
        if (!project_loaded || project.is_scratch())
        {
            error = "save as requires a manifest-based project";
            return false;
        }
        if (!save_project(error))
        {
            return false;
        }
        Project copy = project;
        if (!copy.copy_to(destination, error))
        {
            return false;
        }
        if (!open_project(destination, error))
        {
            return false;
        }
        status = "saved project as " + file_name(destination);
        return true;
    }

    void App::save_project_as_dialog()
    {
        if (!project_loaded)
        {
            return;
        }
        std::string parent;
        if (!choose_directory(parent))
        {
            return;
        }
        std::string destination = unique_path(parent, slugify(project.name(), "project") + "-copy", "");
        std::string error;
        if (!save_project_as(destination, error))
        {
            project_error = error;
            status = error;
        }
    }
} // namespace psl