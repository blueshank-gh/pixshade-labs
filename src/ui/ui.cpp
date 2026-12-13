#include "app/app.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "panel_registry.h"
#include "ui_common.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace psl
{
    namespace
    {
        bool preset_available(const Preset& preset, const ShaderLibrary& library)
        {
            if (!preset.pixel.empty() && !library.find(preset.pixel))
            {
                return false;
            }
            if (!preset.vertex.empty() && !library.find(preset.vertex))
            {
                return false;
            }
            return true;
        }

        ImVec2 brand_mark_size(App& app, float max_width, float max_height)
        {
            if (app.brand_logo && app.brand_logo_width > 0 && app.brand_logo_height > 0)
            {
                const float logo_scale = std::min(
                    { 1.0f, max_width / static_cast<float>(app.brand_logo_width), max_height / static_cast<float>(app.brand_logo_height) });
                return ImVec2(static_cast<float>(app.brand_logo_width) * logo_scale, static_cast<float>(app.brand_logo_height) * logo_scale);
            }
            ImFont* font = app.title_font ? app.title_font : ImGui::GetFont();
            ImGui::PushFont(font);
            ImVec2 title_size = ImGui::CalcTextSize("PixShade LABS");
            ImGui::PopFont();
            return title_size;
        }

        void draw_brand_mark(App& app, ImDrawList* draw, const ImGuiViewport* viewport, float center_y, float max_width, float max_height, int alpha)
        {
            alpha = std::clamp(alpha, 0, 255);
            if (alpha == 0)
            {
                return;
            }
            const float center_x = viewport->WorkPos.x + viewport->WorkSize.x * 0.5f;
            if (app.brand_logo && app.brand_logo_width > 0 && app.brand_logo_height > 0)
            {
                const float logo_scale = std::min(
                    { 1.0f, max_width / static_cast<float>(app.brand_logo_width), max_height / static_cast<float>(app.brand_logo_height) });
                ImVec2 logo_size(static_cast<float>(app.brand_logo_width) * logo_scale, static_cast<float>(app.brand_logo_height) * logo_scale);
                ImVec2 logo_pos(center_x - logo_size.x * 0.5f, center_y - logo_size.y * 0.5f);
                draw->AddImage(
                    static_cast<ImTextureID>(reinterpret_cast<intptr_t>(app.brand_logo.Get())), logo_pos,
                    ImVec2(logo_pos.x + logo_size.x, logo_pos.y + logo_size.y), ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                    IM_COL32(255, 255, 255, alpha));
            }
            else
            {
                ImFont* font = app.title_font ? app.title_font : ImGui::GetFont();
                ImGui::PushFont(font);
                ImVec2 title_size = ImGui::CalcTextSize("PixShade LABS");
                ImGui::PopFont();
                ImVec2 title_pos(center_x - title_size.x * 0.5f, center_y - title_size.y * 0.5f);
                draw->AddText(
                    font, font->FontSize, ImVec2(title_pos.x + 2.0f, title_pos.y + 2.0f), IM_COL32(0, 0, 0, alpha * 150 / 255), "PixShade LABS");
                draw->AddText(font, font->FontSize, title_pos, IM_COL32(232, 244, 255, alpha), "PixShade LABS");
            }
        }
    } // namespace

    void App::draw_ui()
    {
        sync_editor_diagnostics();
        draw_new_project_dialog();
        draw_graph_dialog();
        draw_scenario_dialog();
        draw_close_confirm();
        draw_help_dialog();
        draw_project_error_dialog();
        draw_shader_import_dialog();
        draw_new_shader_dialog();
        draw_new_explorer_dialog();
        draw_texture_preview();
        if (project_closing)
        {
            project_close_time += std::min(ImGui::GetIO().DeltaTime, 0.1f);
            if (project_close_time >= 0.6f && project_loaded)
            {
                close_project();
                start_menu_hidden = false;
                start_menu_intro_delay = 0.18f;
                start_menu_reveal = 0.0f;
            }
            if (project_close_time >= 1.15f)
            {
                project_closing = false;
            }
        }
        if (!project_loaded)
        {
            draw_start_screen();
            draw_project_close_overlay();
            return;
        }

        ImGuiIO& keyboard_io = ImGui::GetIO();
        if (!keyboard_io.WantTextInput && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S))
        {
            std::string error;
            if (save_project(error))
            {
                project_error.clear();
                status = "project saved";
            }
            else
            {
                project_error = error;
                status = error;
            }
        }

        ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
        ImGui::Begin(
            "PixShade Labs", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse
                | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoDocking);
        ImGui::PopStyleVar();

        if (ImGui::BeginMenuBar())
        {
            if (ImGui::BeginMenu("File"))
            {
                if (ImGui::MenuItem("New Project..."))
                {
                    open_new_project_dialog();
                }
                if (ImGui::MenuItem("Open Project..."))
                {
                    open_project_dialog();
                }
                if (ImGui::BeginMenu("Open Recent"))
                {
                    if (recent_projects.empty())
                    {
                        ImGui::MenuItem("(none)", nullptr, false, false);
                    }
                    for (const std::string& recent : recent_projects)
                    {
                        if (ImGui::MenuItem(recent.c_str()))
                        {
                            std::string error;
                            if (!open_project(recent, error))
                            {
                                project_error = error;
                            }
                        }
                    }
                    ImGui::EndMenu();
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Save Project", "Ctrl+S"))
                {
                    std::string error;
                    if (save_project(error))
                    {
                        project_error.clear();
                        status = "project saved";
                    }
                    else
                    {
                        project_error = error;
                        status = error;
                    }
                }
                if (ImGui::MenuItem("Save Project As..."))
                {
                    save_project_as_dialog();
                }
                if (ImGui::MenuItem("Close Project"))
                {
                    request_close_project();
                }
                if (ImGui::MenuItem("Exit"))
                {
                    request_exit();
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Project"))
            {
                if (ImGui::MenuItem("New Scenario..."))
                {
                    open_scenario_dialog(ScenarioDialogAction::New);
                }
                const bool has_scenario = !preset_id.empty() && scenarios.find(preset_id) != nullptr;
                ImGui::BeginDisabled(!has_scenario);
                if (ImGui::MenuItem("Save Current Scenario"))
                {
                    std::string error;
                    if (!save_current_scenario(error))
                    {
                        project_error = error;
                        status = error;
                    }
                }
                if (ImGui::MenuItem("Duplicate Scenario..."))
                {
                    open_scenario_dialog(ScenarioDialogAction::Duplicate);
                }
                if (ImGui::MenuItem("Rename Scenario..."))
                {
                    open_scenario_dialog(ScenarioDialogAction::Rename);
                }
                if (ImGui::MenuItem("Delete Scenario..."))
                {
                    open_scenario_dialog(ScenarioDialogAction::Delete);
                }
                ImGui::EndDisabled();
                ImGui::Separator();
                if (ImGui::MenuItem("New Shader..."))
                {
                    open_new_shader_dialog();
                }
                if (ImGui::MenuItem("Reload Shaders"))
                {
                    reload_shaders();
                }
                if (ImGui::MenuItem("Refresh Templates"))
                {
                    refresh_templates();
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Engine"))
            {
                if (ImGui::BeginMenu("DirectX Target"))
                {
                    const GraphicsApi api_options[] = { GraphicsApi::D3d9, GraphicsApi::D3d11, GraphicsApi::D3d12 };
                    for (GraphicsApi option : api_options)
                    {
                        std::string label = graphics_api_label(option);
                        if (ImGui::MenuItem(label.c_str(), nullptr, option == graphics_api))
                        {
                            set_graphics_api(option);
                        }
                    }
                    ImGui::EndMenu();
                }
                ImGui::Separator();
                ShaderCompileOptions compile_options = project.manifest().compile_options;
                bool options_changed = false;
                const char* const optimization_labels[] = { "0 (none)", "1", "2", "3" };
                int optimization = std::clamp(compile_options.optimization, 0, 3);
                if (ImGui::Combo("Optimization", &optimization, optimization_labels, 4))
                {
                    compile_options.optimization = optimization;
                    options_changed = true;
                }
                options_changed = ImGui::Checkbox("Column-major matrices", &compile_options.column_major) || options_changed;
                options_changed = ImGui::Checkbox("Debug info", &compile_options.debug_info) || options_changed;
                options_changed = ImGui::Checkbox("Warnings as errors", &compile_options.warnings_as_errors) || options_changed;
                options_changed = ImGui::Checkbox("IEEE strict", &compile_options.ieee_strict) || options_changed;
                ImGui::Separator();
                options_changed = ImGui::Checkbox("Avoid flow control (SM1-3)", &compile_options.avoid_flow_control) || options_changed;
                options_changed = ImGui::Checkbox("Prefer flow control (SM1-3)", &compile_options.prefer_flow_control) || options_changed;
                options_changed = ImGui::Checkbox("Partial precision (SM1-3)", &compile_options.partial_precision) || options_changed;
                ImGui::Separator();
                bool dx9_compat = project.manifest().dx9_compatibility;
                if (ImGui::Checkbox("DX9 compatibility (SM4+)", &dx9_compat))
                {
                    set_dx9_compatibility(dx9_compat);
                }
                if (options_changed)
                {
                    set_compile_options(compile_options);
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Graph"))
            {
                if (ImGui::MenuItem("New Scene Graph..."))
                {
                    open_graph_dialog(GraphDialogAction::NewScene);
                }
                if (ImGui::MenuItem("New Shader Graph..."))
                {
                    open_graph_dialog(GraphDialogAction::NewShader);
                }
                if (ImGui::MenuItem("New Mesh Graph..."))
                {
                    open_graph_dialog(GraphDialogAction::NewMeshGraph);
                }
                ImGui::Separator();
                GraphDocument* menu_document = workflow_kind == GraphKind::Scene ? (scene_graph.loaded ? &scene_graph : nullptr)
                                                                                 : active_shader_document();
                bool can_paste = graph_clipboard.valid && graph_clipboard.kind == workflow_kind && menu_document && menu_document->loaded;
                ImGui::BeginDisabled(!menu_document || !menu_document->loaded);
                if (ImGui::MenuItem("Copy Nodes", "Ctrl+C"))
                {
                    graph_copy_requested = true;
                }
                ImGui::EndDisabled();
                ImGui::BeginDisabled(!can_paste);
                if (ImGui::MenuItem("Paste Nodes", "Ctrl+V"))
                {
                    graph_paste_requested = true;
                }
                ImGui::EndDisabled();
                ImGui::Separator();
                if (ImGui::MenuItem("Duplicate Current Graph..."))
                {
                    open_graph_dialog(GraphDialogAction::Duplicate);
                }
                if (ImGui::MenuItem("Rename Current Graph..."))
                {
                    open_graph_dialog(GraphDialogAction::Rename);
                }
                if (ImGui::MenuItem("Delete Current Graph..."))
                {
                    open_graph_dialog(GraphDialogAction::Delete);
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Save Current Graph"))
                {
                    GraphDocument* document = workflow_kind == GraphKind::Scene ? (scene_graph.loaded ? &scene_graph : nullptr)
                                                                                : active_shader_document();
                    if (document)
                    {
                        std::string error;
                        if (!save_graph(*document, &error))
                        {
                            status = error;
                        }
                    }
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("View"))
            {
                if (ImGui::MenuItem("Code Editor"))
                {
                    editor.toggle_visible();
                }
                if (ImGui::MenuItem("Frame Graph", "F"))
                {
                    graph_frame_requested = true;
                }
                if (ImGui::BeginMenu("Frame Rate"))
                {
                    struct FrameRateOption
                    {
                        const char* label;
                        bool vsync;
                        int limit;
                    };

                    static const FrameRateOption frame_rate_options[] = {
                        { "VSync", true, 0 },      { "Unlimited", false, 0 }, { "30 FPS", false, 30 },   { "60 FPS", false, 60 },
                        { "120 FPS", false, 120 }, { "144 FPS", false, 144 }, { "240 FPS", false, 240 },
                    };
                    for (const FrameRateOption& option : frame_rate_options)
                    {
                        if (ImGui::MenuItem(option.label, nullptr, vsync == option.vsync && frame_rate_limit == option.limit))
                        {
                            set_frame_rate(option.vsync, option.limit);
                        }
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("Resolution"))
                {
                    struct ResolutionOption
                    {
                        const char* label;
                        int width;
                        int height;
                    };

                    static const ResolutionOption resolution_options[] = {
                        { "1280 x 720 (720p)", 1280, 720 },    { "1366 x 768", 1366, 768 },           { "1600 x 900", 1600, 900 },
                        { "1920 x 1080 (1080p)", 1920, 1080 }, { "2560 x 1440 (1440p)", 2560, 1440 }, { "3840 x 2160 (4K)", 3840, 2160 },
                    };
                    for (const ResolutionOption& option : resolution_options)
                    {
                        const bool selected = pending_scene_width == option.width && pending_scene_height == option.height;
                        if (ImGui::MenuItem(option.label, nullptr, selected))
                        {
                            pending_scene_width = option.width;
                            pending_scene_height = option.height;
                            mark_state_dirty();
                        }
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::MenuItem("Reset Layout"))
                {
                    reset_layout();
                    mark_state_dirty();
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Help"))
            {
                if (ImGui::MenuItem("Quick Start"))
                {
                    help_dialog_open = true;
                }
                ImGui::EndMenu();
            }
            ImGui::TextDisabled("%s%s", project.name().c_str(), has_unsaved_changes() ? " *" : "");
            char fps_text[64]{};
            std::snprintf(fps_text, sizeof(fps_text), "%.0f fps", fps);
            const float fps_width = ImGui::CalcTextSize(fps_text).x;
            ImGui::SameLine(ImGui::GetWindowWidth() - fps_width - 16.0f);
            ImGui::TextDisabled("%s", fps_text);
            ImGui::EndMenuBar();
        }

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 3.0f));
        const float toolbar_height = std::max(
            44.0f, ImGui::GetTextLineHeight() + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y + ImGui::GetStyle().WindowPadding.y + 2.0f);
        ImGui::BeginChild("##toolbar", ImVec2(0.0f, toolbar_height), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);

        const float row_top = ImGui::GetCursorPosY();
        const float start_x = ImGui::GetCursorPosX();
        const float gap = 8.0f;
        const float weights[] = { 1.3f, 0.7f, 0.8f, 1.0f };
        const float total_weight = 3.8f;
        const float usable_width = std::max(ImGui::GetContentRegionAvail().x - gap * 4.0f, 200.0f);
        float widths[5]{};
        const float action_width = std::max(156.0f, usable_width * 0.10f);
        const float field_width = std::max(usable_width - action_width - gap * 1.0f, 200.0f);
        for (int index = 0; index < 4; ++index)
        {
            widths[index] = field_width * weights[index] / total_weight;
        }
        widths[4] = action_width;
        float column_x = start_x;
        auto begin_column = [&](const char* label) {
            ImGui::SetCursorPos(ImVec2(column_x, row_top));
            ImGui::BeginGroup();
            ImGui::TextDisabled("%s", label);
        };

        begin_column("Scenario (project)");
        ImGui::SetNextItemWidth(widths[0]);
        std::string preset_label = "(custom)";
        if (const Preset* current = scenarios.find(preset_id))
        {
            preset_label = current->label;
        }
        if (ImGui::BeginCombo("##preset", preset_label.c_str()))
        {
            ImGui::TextDisabled("Project scenarios");
            ImGui::Separator();
            for (const Preset& preset : scenarios.all())
            {
                if (!preset_available(preset, library))
                {
                    continue;
                }
                bool selected = preset.id == preset_id;
                if (ImGui::Selectable(preset.label.c_str(), selected))
                {
                    apply_preset(preset);
                }
                if (ImGui::IsItemHovered() && !preset.source_path.empty())
                {
                    ImGui::SetTooltip("%s", preset.source_path.c_str());
                }
                if (selected)
                {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered())
        {
            const Preset* current = scenarios.find(preset_id);
            if (current && !current->source_path.empty())
            {
                ImGui::SetTooltip("Project scenario:\n%s\n\nManage scenarios from Project > Scenario.", current->source_path.c_str());
            }
            else
            {
                ImGui::SetTooltip("Scenarios are loaded from the opened project. Create one from Project > Scenario.");
            }
        }
        ImGui::EndGroup();
        column_x += widths[0] + gap;

        begin_column("DirectX");
        ImGui::SetNextItemWidth(widths[1]);
        std::string api_label = graphics_api_label(graphics_api);
        if (ImGui::BeginCombo("##graphics_api", api_label.c_str()))
        {
            const GraphicsApi api_options[] = { GraphicsApi::D3d9, GraphicsApi::D3d11, GraphicsApi::D3d12 };
            for (GraphicsApi option : api_options)
            {
                std::string label = graphics_api_label(option);
                const bool selected = option == graphics_api;
                if (ImGui::Selectable(label.c_str(), selected))
                {
                    set_graphics_api(option);
                }
                if (selected)
                {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip(
                "Renderer target stored in the project file.\nDirectX 9 previews live. DirectX 11 and DirectX 12 preview the material shader.");
        }
        ImGui::EndGroup();
        column_x += widths[1] + gap;

        begin_column("Time");
        ImGui::SetNextItemWidth(widths[2]);
        if (ImGui::DragScalar("##time", ImGuiDataType_Double, &play_time, 0.05f, nullptr, nullptr, "%.2f"))
        {
            mark_state_dirty();
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Animation time in seconds");
        }
        ImGui::EndGroup();
        column_x += widths[2] + gap;

        char time_scale_label[64]{};
        std::snprintf(time_scale_label, sizeof(time_scale_label), "Time scale %.2fx", time_scale);
        begin_column(time_scale_label);
        ImGui::SetNextItemWidth(std::max(widths[3] - 100.0f, 80.0f));
        if (ImGui::SliderFloat("##time_scale", &time_scale, 0.0f, 4.0f, ""))
        {
            mark_state_dirty();
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Scales animation time. 0 holds time still.");
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (ImGui::Button("1x", ImVec2(32.0f, 0.0f)))
        {
            if (time_scale != 1.0f)
            {
                time_scale = 1.0f;
                mark_state_dirty();
            }
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (ImGui::Button(playing ? "Pause" : "Play", ImVec2(58.0f, 0.0f)))
        {
            playing = !playing;
            mark_state_dirty();
        }
        ImGui::EndGroup();
        column_x += widths[3] + gap;

        begin_column("Actions");
        if (ImGui::Button("Recompile"))
        {
            reload_shaders();
        }
        ImGui::SameLine();
        if (ImGui::Button("Capture"))
        {
            std::string capture_error;
            std::string path = default_capture_path();
            if (!capture_now(path, capture_error))
            {
                status = capture_error;
            }
        }
        ImGui::EndGroup();
        ImGui::EndChild();
        ImGui::PopStyleVar();

        const std::vector<Problem> problems = collect_problems();
        int problem_errors = 0;
        int problem_warnings = 0;
        for (const Problem& problem : problems)
        {
            if (problem.severity == ProblemSeverity::Error)
            {
                ++problem_errors;
            }
            else if (problem.severity == ProblemSeverity::Warning)
            {
                ++problem_warnings;
            }
        }

        const float footer_height = ImGui::GetFrameHeightWithSpacing() + 6.0f;
        ImGuiID dockspace_id = 0;
        ImGui::BeginChild("##workspace", ImVec2(0.0f, -footer_height), ImGuiChildFlags_None);
        {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetStyle().WindowPadding.x * 0.5f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));
            ImGui::BeginChild("##panel_rail", ImVec2(42.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
            draw_panel_rail(*this);
            ImGui::EndChild();
            ImGui::PopStyleVar();

            ImGui::SameLine(0.0f, 0.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
            ImGui::BeginChild("##dock_host", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
            dockspace_id = ImGui::GetID("##psl_dockspace");
            if (layout_default_pending)
            {
                build_default_layout(*this, dockspace_id, ImGui::GetContentRegionAvail());
                layout_default_pending = false;
            }
            ImGui::DockSpace(dockspace_id, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_None);
            ImGui::EndChild();
            ImGui::PopStyleVar();
        }
        ImGui::EndChild();
        ImGui::Separator();
        ImGui::TextDisabled(
            "project: %s | compiled %d/%zu | last %s %.1f ms | textures %.0f ms | %s", project.name().c_str(), library.compiled_count(),
            library.all_shaders().size(), last_compile_name.c_str(), last_compile_ms, texture_generation_ms, status.c_str());
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", shaders_directory.c_str());
        }

        ImGui::End();

        draw_workspace_panels(*this, problems, problem_errors, problem_warnings);
        draw_dock_outlines(dockspace_id);
        update_window_title();
        if (project_closing)
        {
            draw_project_close_overlay();
        }
        else
        {
            draw_project_intro();
        }
    }

    void App::draw_shader_import_dialog()
    {
        if (!shader_import_dialog_open)
        {
            if (!pending_shader_imports.empty())
            {
                pending_shader_imports.clear();
            }
            return;
        }
        if (!ImGui::IsPopupOpen("Import Shaders"))
        {
            ImGui::OpenPopup("Import Shaders");
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(900.0f, 0.0f), ImVec2(900.0f, FLT_MAX));
        if (ImGui::BeginPopupModal("Import Shaders", &shader_import_dialog_open, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextDisabled("Destination");
            std::vector<std::string> import_roots = shader_import_roots();
            std::string selected_root = shader_import_destination.empty() ? shader_import_root() : shader_import_destination;
            auto root_label = [&](const std::string& root) {
                if (root.rfind(project.root(), 0) == 0 && root.size() > project.root().size())
                {
                    return "." + root.substr(project.root().size());
                }
                return root;
            };
            ImGui::SetNextItemWidth(420.0f);
            if (ImGui::BeginCombo("##import_root", root_label(selected_root).c_str()))
            {
                for (const std::string& root : import_roots)
                {
                    bool selected = normalized_path(root) == normalized_path(selected_root);
                    if (ImGui::Selectable(root_label(root).c_str(), selected))
                    {
                        shader_import_destination = root;
                    }
                    if (ImGui::IsItemHovered())
                    {
                        ImGui::SetTooltip("%s", root.c_str());
                    }
                    if (selected)
                    {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::Spacing();
            int remove_index = -1;
            const char* stage_labels[] = { "Pixel", "Vertex" };
            const std::vector<std::string>& pixel_profiles = graphics_api_pixel_profiles(graphics_api);
            const std::vector<std::string>& vertex_profiles = graphics_api_vertex_profiles(graphics_api);
            if (ImGui::BeginTable(
                    "##shader_import_table", 6, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY,
                    ImVec2(0.0f, 300.0f)))
            {
                ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthStretch, 2.0f);
                ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.5f);
                ImGui::TableSetupColumn("Stage", ImGuiTableColumnFlags_WidthFixed, 90.0f);
                ImGui::TableSetupColumn("Profile", ImGuiTableColumnFlags_WidthFixed, 100.0f);
                ImGui::TableSetupColumn("Entry", ImGuiTableColumnFlags_WidthFixed, 100.0f);
                ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 70.0f);
                ImGui::TableHeadersRow();
                for (int index = 0; index < static_cast<int>(pending_shader_imports.size()); ++index)
                {
                    PendingShaderImport& item = pending_shader_imports[index];
                    ImGui::PushID(index);
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(file_name(item.source).c_str());
                    if (ImGui::IsItemHovered())
                    {
                        ImGui::SetTooltip("%s", item.source.c_str());
                    }

                    ImGui::TableSetColumnIndex(1);
                    char name_buffer[128]{};
                    std::snprintf(name_buffer, sizeof(name_buffer), "%s", item.logical.c_str());
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::InputText("##name", name_buffer, sizeof(name_buffer)))
                    {
                        item.logical = name_buffer;
                    }

                    ImGui::TableSetColumnIndex(2);
                    int stage = item.stage == ShaderStage::Pixel ? 0 : 1;
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::Combo("##stage", &stage, stage_labels, static_cast<int>(std::size(stage_labels))))
                    {
                        item.stage = stage == 0 ? ShaderStage::Pixel : ShaderStage::Vertex;
                        item.profile = item.stage == ShaderStage::Pixel ? graphics_api_default_pixel_profile(graphics_api)
                                                                        : graphics_api_default_vertex_profile(graphics_api);
                    }

                    ImGui::TableSetColumnIndex(3);
                    const std::vector<std::string>& profiles = item.stage == ShaderStage::Pixel ? pixel_profiles : vertex_profiles;
                    int profile_index = 0;
                    bool profile_found = false;
                    for (int profile = 0; profile < static_cast<int>(profiles.size()); ++profile)
                    {
                        if (item.profile == profiles[profile])
                        {
                            profile_index = profile;
                            profile_found = true;
                        }
                    }
                    if (!profile_found && !profiles.empty())
                    {
                        item.profile = profiles.front();
                    }
                    std::vector<const char*> profile_items;
                    profile_items.reserve(profiles.size());
                    for (const std::string& profile_name : profiles)
                    {
                        profile_items.push_back(profile_name.c_str());
                    }
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (!profile_items.empty()
                        && ImGui::Combo("##profile", &profile_index, profile_items.data(), static_cast<int>(profile_items.size())))
                    {
                        item.profile = profiles[profile_index];
                    }

                    ImGui::TableSetColumnIndex(4);
                    char entry_buffer[64]{};
                    std::snprintf(entry_buffer, sizeof(entry_buffer), "%s", item.entry.c_str());
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::InputText("##entry", entry_buffer, sizeof(entry_buffer)))
                    {
                        item.entry = entry_buffer;
                    }

                    ImGui::TableSetColumnIndex(5);
                    if (ImGui::SmallButton("Remove"))
                    {
                        remove_index = index;
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            if (remove_index >= 0)
            {
                pending_shader_imports.erase(pending_shader_imports.begin() + remove_index);
            }
            if (!shader_import_error.empty())
            {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.38f, 1.0f), "%s", shader_import_error.c_str());
            }
            ImGui::Spacing();
            ImGui::BeginDisabled(pending_shader_imports.empty());
            if (ImGui::Button("Import", ImVec2(120.0f, 0.0f)))
            {
                commit_shader_import();
                if (!shader_import_dialog_open)
                {
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f)))
            {
                shader_import_dialog_open = false;
                pending_shader_imports.clear();
                shader_import_error.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    void App::draw_project_close_overlay()
    {
        if (!project_closing || capture_mode)
        {
            return;
        }
        const auto smooth = [](float value) {
            value = std::clamp(value, 0.0f, 1.0f);
            return value * value * (3.0f - 2.0f * value);
        };
        const float fade = project_loaded ? smooth(std::clamp(project_close_time / 0.35f, 0.0f, 1.0f))
                                          : 1.0f - smooth(std::clamp((project_close_time - 0.6f) / 0.55f, 0.0f, 1.0f));
        ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImDrawList* draw = ImGui::GetForegroundDrawList();
        const ImVec2 end_pos(viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y);
        if (IDirect3DTexture9* snapshot = renderer.intro_texture())
        {
            draw->AddImage(
                static_cast<ImTextureID>(reinterpret_cast<intptr_t>(snapshot)), viewport->Pos, end_pos, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                IM_COL32(255, 255, 255, static_cast<int>(255.0f * fade)));
        }
        else
        {
            draw->AddRectFilled(viewport->Pos, end_pos, IM_COL32(4, 7, 10, static_cast<int>(225.0f * fade)));
        }
        if (project_loaded)
        {
            const float center_x = viewport->WorkPos.x + viewport->WorkSize.x * 0.5f;
            const float center_y = viewport->WorkPos.y + viewport->WorkSize.y * 0.5f;
            const float max_width = std::min(460.0f, viewport->WorkSize.x - 80.0f);
            const float max_height = viewport->WorkSize.y * 0.3f;
            ImVec2 mark_size = brand_mark_size(*this, max_width, max_height);
            const ImVec2 padding(30.0f, 22.0f);
            draw->AddRectFilled(
                ImVec2(center_x - mark_size.x * 0.5f - padding.x, center_y - mark_size.y * 0.5f - padding.y),
                ImVec2(center_x + mark_size.x * 0.5f + padding.x, center_y + mark_size.y * 0.5f + padding.y),
                IM_COL32(0, 0, 0, static_cast<int>(115.0f * fade)), 6.0f);
            draw_brand_mark(*this, draw, viewport, center_y, max_width, max_height, static_cast<int>(255.0f * fade));
        }
    }

    void App::draw_project_intro()
    {
        constexpr float duration = 1.4f;
        if (capture_mode || project_intro_time >= duration)
        {
            return;
        }
        project_intro_time = std::min(duration, project_intro_time + std::min(ImGui::GetIO().DeltaTime, 0.1f));
        const float t = std::clamp(project_intro_time / duration, 0.0f, 1.0f);
        const auto smooth = [](float value) {
            value = std::clamp(value, 0.0f, 1.0f);
            return value * value * (3.0f - 2.0f * value);
        };
        const float fade = 1.0f - smooth(std::clamp((t - 0.85f) / 0.55f, 0.0f, 1.0f));
        ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImDrawList* draw = ImGui::GetForegroundDrawList();
        const ImVec2 end_pos(viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y);
        if (IDirect3DTexture9* snapshot = renderer.intro_texture())
        {
            draw->AddImage(
                static_cast<ImTextureID>(reinterpret_cast<intptr_t>(snapshot)), viewport->Pos, end_pos, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                IM_COL32(255, 255, 255, static_cast<int>(255.0f * fade)));
        }
        else
        {
            draw->AddRectFilled(viewport->Pos, end_pos, IM_COL32(4, 7, 10, static_cast<int>(225.0f * fade)));
        }

        const float center_y = viewport->WorkPos.y + viewport->WorkSize.y * 0.5f;
        const float start_y = (project_intro_from_start && start_logo_center_y > 0.0f) ? start_logo_center_y : center_y;
        const float move = smooth(std::min(1.0f, t / 0.32f));
        const float logo_y = start_y + (center_y - start_y) * move;
        draw_brand_mark(
            *this, draw, viewport, logo_y, std::min(460.0f, viewport->WorkSize.x - 80.0f), viewport->WorkSize.y * 0.3f,
            static_cast<int>(255.0f * fade));
    }

    void App::draw_texture_preview()
    {
        if (!texture_preview_open)
        {
            return;
        }
        if (!ImGui::IsPopupOpen("Texture Preview"))
        {
            ImGui::OpenPopup("Texture Preview");
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(600.0f, 0.0f), ImVec2(600.0f, FLT_MAX));
        if (ImGui::BeginPopupModal("Texture Preview", &texture_preview_open, ImGuiWindowFlags_AlwaysAutoResize))
        {
            const TextureInfo* info = textures.find(texture_preview_id);
            IDirect3DTexture9* texture = textures.get(texture_preview_id);
            if (info && texture)
            {
                float max_size = 420.0f;
                float aspect = info->height > 0 ? static_cast<float>(info->width) / static_cast<float>(info->height) : 1.0f;
                ImVec2 image_size = aspect >= 1.0f ? ImVec2(max_size, max_size / aspect) : ImVec2(max_size * aspect, max_size);
                ImGui::Image(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(texture)), image_size);
                ImGui::Spacing();
                ImGui::TextUnformatted(info->label.c_str());
                ImGui::TextDisabled("%d x %d  |  %s", info->width, info->height, info->builtin ? "procedural" : "imported");
                if (!info->description.empty())
                {
                    ImGui::TextWrapped("%s", info->description.c_str());
                }
                if (info->id == "cloud_noise")
                {
                    ImGui::TextDisabled("Channel data: R detail, G base, B warp.");
                }
                ImGui::Spacing();
                if (ImGui::Button("Copy ID", ImVec2(100.0f, 0.0f)))
                {
                    ImGui::SetClipboardText(info->id.c_str());
                }
                ImGui::SameLine();
                if (ImGui::Button("Close", ImVec2(100.0f, 0.0f)))
                {
                    texture_preview_open = false;
                    ImGui::CloseCurrentPopup();
                }
            }
            else
            {
                ImGui::TextDisabled("The selected texture is unavailable.");
                if (ImGui::Button("Close", ImVec2(100.0f, 0.0f)))
                {
                    texture_preview_open = false;
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }
    }

    void App::draw_help_dialog()
    {
        if (!help_dialog_open)
        {
            return;
        }
        if (!ImGui::IsPopupOpen("Quick Start"))
        {
            ImGui::OpenPopup("Quick Start");
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(560.0f, 0.0f), ImVec2(560.0f, FLT_MAX));
        if (ImGui::BeginPopupModal("Quick Start", &help_dialog_open, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted("1. Open an example or create a project. A valid scene graph previews automatically on first open.");
            ImGui::TextUnformatted("2. Right-click the Project tab to create folders and files, add shader sources, or open New Shader...");
            ImGui::TextUnformatted("3. New Shader sets the logical name, stage, profile, entry point, and optional NAME=VALUE macros.");
            ImGui::TextUnformatted("4. Create a scene or shader graph with Graph > New Scene Graph... or New Shader Graph...");
            ImGui::TextUnformatted("5. The graph previews automatically. Scene Object nodes name the shader graph used by the scene.");
            ImGui::TextUnformatted("6. Add comments and groups from the graph canvas, and drag selected nodes into a group.");
            ImGui::TextUnformatted(
                "7. The Compiler tab lists shader, Lua, graph, and project problems. Click a problem to open its source at the reported line.");
            ImGui::TextUnformatted("8. The Code Editor is multi-tab and supports HLSL, HLSI, and Lua with save, save all, and close.");
            ImGui::TextUnformatted("9. Save writes the project state, graphs, manifest, and open editor tabs. Ctrl+S saves the whole project.");
            ImGui::TextUnformatted(
                "10. In the viewport, WASD moves the camera, Q/E lowers or raises it, Shift boosts speed, and the left mouse button looks.");
            ImGui::TextUnformatted("11. Sun Light and Ambient Light are scene nodes. Connect them to Scene Output.");
            ImGui::TextUnformatted("Scenarios are managed from the Project menu. Shader errors stay in the compile log.");
            ImGui::Separator();
            ImGui::TextDisabled("Shortcuts: Ctrl+S saves the project including open editor tabs. Drag the panel dividers to resize.");
            ImGui::Spacing();
            if (ImGui::Button("Close", ImVec2(100.0f, 0.0f)))
            {
                help_dialog_open = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    void App::draw_project_error_dialog()
    {
        if (project_error.empty() || !project_loaded)
        {
            project_error_dialog_open = false;
            return;
        }
        if (!project_error_dialog_open)
        {
            project_error_dialog_open = true;
            ImGui::OpenPopup("Project Error");
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(520.0f, 0.0f), ImVec2(520.0f, FLT_MAX));
        if (ImGui::BeginPopupModal("Project Error", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextWrapped("%s", project_error.c_str());
            ImGui::Spacing();
            if (ImGui::Button("Close", ImVec2(100.0f, 0.0f)))
            {
                project_error.clear();
                project_error_dialog_open = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    void App::draw_close_confirm()
    {
        if (!close_confirm_open)
        {
            return;
        }
        if (!ImGui::IsPopupOpen("Unsaved Changes"))
        {
            ImGui::OpenPopup("Unsaved Changes");
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(480.0f, 0.0f), ImVec2(480.0f, FLT_MAX));
        if (ImGui::BeginPopupModal("Unsaved Changes", &close_confirm_open, ImGuiWindowFlags_AlwaysAutoResize))
        {
            if (pending_close == PendingClose::OpenProject)
            {
                ImGui::TextWrapped("Save changes to \"%s\" before opening another project?", project.name().c_str());
            }
            else
            {
                ImGui::TextWrapped("Save changes to \"%s\" before closing?", project.name().c_str());
            }
            if (!close_confirm_error.empty())
            {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.38f, 1.0f), "%s", close_confirm_error.c_str());
            }
            ImGui::Spacing();
            if (ImGui::Button("Save", ImVec2(100.0f, 0.0f)))
            {
                std::string error;
                if (save_project(error))
                {
                    PendingClose pending = pending_close;
                    close_confirm_open = false;
                    pending_close = PendingClose::None;
                    close_confirm_error.clear();
                    ImGui::CloseCurrentPopup();
                    if (pending == PendingClose::CloseProject)
                    {
                        start_project_close_transition();
                    }
                    else if (pending == PendingClose::Exit)
                    {
                        running = false;
                    }
                    else if (pending == PendingClose::OpenProject)
                    {
                        std::string path = pending_open_path;
                        pending_open_path.clear();
                        close_project();
                        std::string open_error;
                        if (!open_project(path, open_error))
                        {
                            project_error = open_error;
                        }
                    }
                }
                else
                {
                    close_confirm_error = error;
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Discard", ImVec2(100.0f, 0.0f)))
            {
                PendingClose pending = pending_close;
                close_confirm_open = false;
                pending_close = PendingClose::None;
                close_confirm_error.clear();
                ImGui::CloseCurrentPopup();
                if (pending == PendingClose::CloseProject)
                {
                    start_project_close_transition();
                }
                else if (pending == PendingClose::Exit)
                {
                    skip_save_on_shutdown = true;
                    running = false;
                }
                else if (pending == PendingClose::OpenProject)
                {
                    std::string path = pending_open_path;
                    pending_open_path.clear();
                    close_project();
                    std::string open_error;
                    if (!open_project(path, open_error))
                    {
                        project_error = open_error;
                    }
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f)))
            {
                close_confirm_open = false;
                pending_close = PendingClose::None;
                pending_open_path.clear();
                close_confirm_error.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    void App::draw_new_project_dialog()
    {
        if (!new_project_dialog_open)
        {
            return;
        }
        if (!ImGui::IsPopupOpen("New Project"))
        {
            ImGui::OpenPopup("New Project");
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(560.0f, 0.0f), ImVec2(560.0f, FLT_MAX));
        if (ImGui::BeginPopupModal("New Project", &new_project_dialog_open, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextDisabled("Create a self-contained project with starter shaders and graphs.");
            ImGui::Spacing();
            ImGui::TextDisabled("Name");
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputText("##project_name", new_project_name, sizeof(new_project_name));
            ImGui::TextDisabled("Location");
            ImGui::SetNextItemWidth(-90.0f);
            ImGui::InputText("##project_location", new_project_location, sizeof(new_project_location));
            ImGui::SameLine();
            if (ImGui::Button("Browse...", ImVec2(84.0f, 0.0f)))
            {
                std::string directory;
                if (choose_directory(directory))
                {
                    std::snprintf(new_project_location, sizeof(new_project_location), "%s", directory.c_str());
                }
            }
            ImGui::Checkbox("Create starter scene and shader graphs", &new_project_starter_graphs);
            ImGui::Spacing();
            if (new_project_error[0])
            {
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.38f, 1.0f), "%s", new_project_error);
            }
            ImGui::Spacing();
            if (ImGui::Button("Create Project", ImVec2(140.0f, 0.0f)))
            {
                std::string error;
                new_project_error[0] = 0;
                if (create_project(new_project_location, new_project_name, error))
                {
                    new_project_dialog_open = false;
                    ImGui::CloseCurrentPopup();
                }
                else
                {
                    std::snprintf(new_project_error, sizeof(new_project_error), "%s", error.c_str());
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(90.0f, 0.0f)))
            {
                new_project_dialog_open = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    void App::draw_graph_dialog()
    {
        if (!graph_dialog_open)
        {
            return;
        }
        if (!ImGui::IsPopupOpen("###GraphDialog"))
        {
            ImGui::OpenPopup("###GraphDialog");
        }
        const char* title = "Graph###GraphDialog";
        const char* action = "Create";
        switch (graph_dialog_action)
        {
            case GraphDialogAction::NewScene:
                title = "New Scene Graph###GraphDialog";
                break;
            case GraphDialogAction::NewShader:
                title = "New Shader Graph###GraphDialog";
                break;
            case GraphDialogAction::NewMeshGraph:
                title = "New Mesh Graph###GraphDialog";
                break;
            case GraphDialogAction::Duplicate:
                title = "Duplicate Graph###GraphDialog";
                action = "Duplicate";
                break;
            case GraphDialogAction::Rename:
                title = "Rename Graph###GraphDialog";
                action = "Rename";
                break;
            case GraphDialogAction::Delete:
                title = "Delete Graph###GraphDialog";
                action = "Delete";
                break;
            default:
                break;
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(460.0f, 0.0f), ImVec2(460.0f, FLT_MAX));
        if (ImGui::BeginPopupModal(title, &graph_dialog_open, ImGuiWindowFlags_AlwaysAutoResize))
        {
            if (graph_dialog_action == GraphDialogAction::Delete)
            {
                GraphDocument* document = workflow_kind == GraphKind::Scene ? (scene_graph.loaded ? &scene_graph : nullptr)
                                                                            : active_shader_document();
                ImGui::TextWrapped("Delete \"%s\"? The graph file will be removed.", document ? document->graph.name.c_str() : "(none)");
                if (document && document->graph.kind == GraphKind::Shader && scene_graph.loaded)
                {
                    std::string material;
                    for (const Node& node : scene_graph.graph.nodes)
                    {
                        if (node.type == "scene.object")
                        {
                            material = node.params.get_string("material");
                            break;
                        }
                    }
                    if (material == document->graph.name || material == file_stem(document->path))
                    {
                        ImGui::Spacing();
                        ImGui::TextColored(
                            ImVec4(1.0f, 0.72f, 0.35f, 1.0f), "This graph is assigned to the scene. The scene material will be cleared.");
                    }
                }
            }
            else
            {
                if (graph_dialog_action == GraphDialogAction::NewScene && scene_graph.loaded)
                {
                    ImGui::TextWrapped("A scene graph already exists. Creating a new one replaces it in the project. The old file is kept on disk.");
                    ImGui::Spacing();
                }
                ImGui::TextDisabled("Name");
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::InputText("##graph_name", graph_name_buffer, sizeof(graph_name_buffer));
            }
            if (!graph_dialog_error.empty())
            {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.38f, 1.0f), "%s", graph_dialog_error.c_str());
            }
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.72f, 0.28f, 0.22f, 1.0f));
            if (ImGui::Button(action, ImVec2(120.0f, 0.0f)))
            {
                std::string error;
                bool ok = false;
                switch (graph_dialog_action)
                {
                    case GraphDialogAction::NewScene:
                        ok = create_scene_graph(graph_name_buffer, error);
                        break;
                    case GraphDialogAction::NewShader:
                        ok = create_shader_graph(graph_name_buffer, error);
                        break;
                    case GraphDialogAction::NewMeshGraph:
                        ok = create_shader_graph(graph_name_buffer, error, true);
                        break;
                    case GraphDialogAction::Duplicate:
                        ok = duplicate_current_graph(graph_name_buffer, error);
                        break;
                    case GraphDialogAction::Rename:
                        ok = rename_current_graph(graph_name_buffer, error);
                        break;
                    case GraphDialogAction::Delete:
                        ok = delete_current_graph(error);
                        break;
                    default:
                        break;
                }
                if (ok)
                {
                    graph_dialog_open = false;
                    graph_dialog_error.clear();
                    ImGui::CloseCurrentPopup();
                }
                else
                {
                    graph_dialog_error = error;
                }
            }
            ImGui::PopStyleColor();
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(90.0f, 0.0f)))
            {
                graph_dialog_open = false;
                graph_dialog_error.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    void App::draw_scenario_dialog()
    {
        if (!scenario_dialog_open)
        {
            return;
        }
        if (!ImGui::IsPopupOpen("###ScenarioDialog"))
        {
            ImGui::OpenPopup("###ScenarioDialog");
        }
        const char* title = "New Scenario###ScenarioDialog";
        const char* action = "Create";
        switch (scenario_dialog_action)
        {
            case ScenarioDialogAction::Duplicate:
                title = "Duplicate Scenario###ScenarioDialog";
                action = "Duplicate";
                break;
            case ScenarioDialogAction::Rename:
                title = "Rename Scenario###ScenarioDialog";
                action = "Rename";
                break;
            case ScenarioDialogAction::Delete:
                title = "Delete Scenario###ScenarioDialog";
                action = "Delete";
                break;
            default:
                break;
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(480.0f, 0.0f), ImVec2(480.0f, FLT_MAX));
        if (ImGui::BeginPopupModal(title, &scenario_dialog_open, ImGuiWindowFlags_AlwaysAutoResize))
        {
            bool submit = false;
            if (scenario_dialog_action == ScenarioDialogAction::Delete)
            {
                const Preset* current = scenarios.find(preset_id);
                ImGui::TextWrapped("Delete \"%s\"? The scenario file will be removed.", current ? current->label.c_str() : "(none)");
                if (current && project.manifest().default_scenario == current->id)
                {
                    ImGui::Spacing();
                    ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.35f, 1.0f), "This is the project's default scenario.");
                }
            }
            else
            {
                if (scenario_dialog_action == ScenarioDialogAction::New)
                {
                    ImGui::TextWrapped("Creates a scenario from the current shader, surface, camera, render state, registers, and samplers.");
                    ImGui::Spacing();
                }
                else if (scenario_dialog_action == ScenarioDialogAction::Duplicate)
                {
                    ImGui::TextWrapped("Copies the selected scenario.");
                    ImGui::Spacing();
                }
                else if (scenario_dialog_action == ScenarioDialogAction::Rename)
                {
                    ImGui::TextWrapped("Changes the display label. The scenario id and file stay the same.");
                    ImGui::Spacing();
                }
                ImGui::TextDisabled("Name");
                ImGui::SetNextItemWidth(-1.0f);
                submit = ImGui::InputText(
                    "##scenario_name", scenario_name_buffer, sizeof(scenario_name_buffer), ImGuiInputTextFlags_EnterReturnsTrue);
            }
            if (!scenario_dialog_error.empty())
            {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.38f, 1.0f), "%s", scenario_dialog_error.c_str());
            }
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.72f, 0.28f, 0.22f, 1.0f));
            bool action_pressed = ImGui::Button(action, ImVec2(120.0f, 0.0f));
            if (submit || action_pressed)
            {
                std::string error;
                bool ok = false;
                switch (scenario_dialog_action)
                {
                    case ScenarioDialogAction::New:
                        ok = create_scenario(scenario_name_buffer, error);
                        break;
                    case ScenarioDialogAction::Duplicate:
                        ok = duplicate_current_scenario(scenario_name_buffer, error);
                        break;
                    case ScenarioDialogAction::Rename:
                        ok = rename_current_scenario(scenario_name_buffer, error);
                        break;
                    case ScenarioDialogAction::Delete:
                        ok = delete_current_scenario(error);
                        break;
                    default:
                        break;
                }
                if (ok)
                {
                    scenario_dialog_open = false;
                    scenario_dialog_error.clear();
                    ImGui::CloseCurrentPopup();
                }
                else
                {
                    scenario_dialog_error = error;
                }
            }
            ImGui::PopStyleColor();
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(90.0f, 0.0f)))
            {
                scenario_dialog_open = false;
                scenario_dialog_error.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    void App::draw_start_screen()
    {
        ImGuiViewport* viewport = ImGui::GetMainViewport();
        if (renderer.scene_texture())
        {
            ImGui::GetBackgroundDrawList()->AddImage(
                static_cast<ImTextureID>(reinterpret_cast<intptr_t>(renderer.scene_texture())), viewport->Pos,
                ImVec2(viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y));
        }

        bool any_key = false;
        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key)
        {
            if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(key), false))
            {
                any_key = true;
                break;
            }
        }
        if (start_menu_hidden && any_key && GetForegroundWindow() == window)
        {
            start_menu_hidden = false;
        }

        const float delta_time = std::min(ImGui::GetIO().DeltaTime, 0.1f);
        if (start_menu_intro_delay > 0.0f && !start_menu_hidden)
        {
            start_menu_intro_delay = std::max(0.0f, start_menu_intro_delay - delta_time);
        }
        const float target_reveal = (start_menu_hidden || start_menu_intro_delay > 0.0f) ? 0.0f : 1.0f;
        start_menu_reveal += (target_reveal - start_menu_reveal) * (1.0f - std::exp(-delta_time * 4.0f));
        if (std::abs(target_reveal - start_menu_reveal) < 0.001f)
        {
            start_menu_reveal = target_reveal;
        }
        const float reveal = std::clamp(start_menu_reveal, 0.0f, 1.0f);
        const auto smooth = [](float value) {
            value = std::clamp(value, 0.0f, 1.0f);
            return value * value * (3.0f - 2.0f * value);
        };
        const float logo_progress = smooth(std::min(1.0f, reveal / 0.70f));
        const float menu_alpha = smooth(std::clamp((reveal - 0.55f) / 0.45f, 0.0f, 1.0f));

        ImVec2 size(
            std::min(780.0f, std::max(360.0f, viewport->WorkSize.x - 40.0f)), std::min(560.0f, std::max(300.0f, viewport->WorkSize.y - 180.0f)));
        const float dialog_y = viewport->WorkPos.y + std::max(160.0f, (viewport->WorkSize.y - size.y) * 0.58f);

        if (menu_alpha > 0.01f)
        {
            ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + (viewport->WorkSize.x - size.x) * 0.5f, dialog_y));
            ImGui::SetNextWindowSize(size);
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.045f, 0.050f, 0.058f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.035f, 0.040f, 0.048f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 14.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, menu_alpha);
            ImGui::Begin(
                "##start", nullptr,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
                    | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

            ImGui::TextDisabled("Create a project, open one, or start from an example.");
            ImGui::SameLine(ImGui::GetWindowWidth() - 82.0f);
            if (ImGui::Button("Hide menu"))
            {
                start_menu_hidden = true;
            }
            ImGui::Spacing();
            if (ImGui::Button("New Project...", ImVec2(170.0f, 0.0f)))
            {
                open_new_project_dialog();
            }
            ImGui::SameLine();
            if (ImGui::Button("Open Project...", ImVec2(170.0f, 0.0f)))
            {
                open_project_dialog();
            }
            ImGui::SameLine();
            if (ImGui::Button("Refresh", ImVec2(90.0f, 0.0f)))
            {
                refresh_templates();
                load_recent_projects();
            }
            ImGui::SameLine();
            if (ImGui::Button("Quit", ImVec2(70.0f, 0.0f)))
            {
                request_exit();
            }

            if (!project_error.empty())
            {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(1.0f, 0.42f, 0.36f, 1.0f), "%s", project_error.c_str());
            }

            ImGui::Separator();
            const float template_height = std::clamp(size.y - 300.0f, 120.0f, 200.0f);
            if (ImGui::BeginChild("##templates", ImVec2(0.0f, template_height), ImGuiChildFlags_Borders))
            {
                ImGui::TextUnformatted("Examples");
                for (const TemplateInfo& info : templates)
                {
                    ImGui::PushID(info.path.c_str());
                    if (ImGui::Selectable(info.name.c_str()))
                    {
                        open_example_as_copy(info.path);
                    }
                    if (ImGui::IsItemHovered())
                    {
                        ImGui::SetTooltip("Opens a writable copy in Documents\\PixShade Labs\\Examples\n%s", info.path.c_str());
                    }
                    ImGui::PopID();
                }
                if (templates.empty())
                {
                    ImGui::TextDisabled("No example projects found.");
                }
            }
            ImGui::EndChild();

            if (ImGui::BeginChild("##recent", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders))
            {
                ImGui::TextUnformatted("Recent projects");
                std::string remove_recent;
                for (const std::string& path : recent_projects)
                {
                    ImGui::PushID(path.c_str());
                    std::string label = file_name(path);
                    if (ImGui::Selectable(label.c_str()))
                    {
                        std::string error;
                        if (!open_project(path, error))
                        {
                            project_error = error;
                        }
                    }
                    if (ImGui::BeginPopupContextItem("##recent_options"))
                    {
                        Json document;
                        std::string load_error;
                        std::string project_name;
                        if (Json::load_file(path_join(path, "psl.project.json"), document, load_error))
                        {
                            project_name = document.get_string("name");
                        }
                        if (project_name.empty())
                        {
                            project_name = label;
                        }
                        ImGui::TextDisabled("Project: %s", project_name.c_str());
                        ImGui::TextDisabled("Folder: %s", label.c_str());
                        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 620.0f);
                        ImGui::TextWrapped("Location: %s", path.c_str());
                        ImGui::PopTextWrapPos();
                        ImGui::PopStyleColor();
                        ImGui::Separator();
                        if (ImGui::MenuItem("Open"))
                        {
                            std::string error;
                            if (!open_project(path, error))
                            {
                                project_error = error;
                            }
                        }
                        if (ImGui::MenuItem("Remove from recent"))
                        {
                            remove_recent = path;
                        }
                        ImGui::EndPopup();
                    }
                    ImGui::PopID();
                }
                if (!remove_recent.empty())
                {
                    remove_recent_project(remove_recent);
                }
                if (recent_projects.empty())
                {
                    ImGui::TextDisabled("No recent projects.");
                }
            }
            ImGui::EndChild();

            ImGui::End();
            ImGui::PopStyleVar(3);
            ImGui::PopStyleColor(2);
        }

        ImDrawList* foreground = ImGui::GetForegroundDrawList();
        const float rest_center_y = (viewport->WorkPos.y + dialog_y - 18.0f) * 0.5f;
        const float hidden_center_y = viewport->WorkPos.y + viewport->WorkSize.y * 0.5f;
        const float logo_center_y = hidden_center_y + (rest_center_y - hidden_center_y) * logo_progress;
        const float rest_height = std::max(80.0f, dialog_y - viewport->WorkPos.y - 32.0f);
        start_logo_center_y = logo_center_y;
        draw_brand_mark(*this, foreground, viewport, logo_center_y, std::min(460.0f, viewport->WorkSize.x - 80.0f), rest_height, 255);
    }
} // namespace psl
