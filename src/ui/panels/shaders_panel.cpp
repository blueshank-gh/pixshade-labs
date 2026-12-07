#include "imgui.h"
#include "panels.h"
#include "ui/ui_common.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace psl
{
    namespace
    {
        struct ShaderContext
        {
            std::string name;
            bool pixel = true;
        };

        bool shader_is_selected(const App& app, const std::string& name)
        {
            return std::find(app.shader_selections.begin(), app.shader_selections.end(), name) != app.shader_selections.end();
        }

        void shader_add_selection(App& app, const std::string& name)
        {
            if (!shader_is_selected(app, name))
            {
                app.shader_selections.push_back(name);
            }
        }

        void shader_clear_selection(App& app)
        {
            app.shader_selections.clear();
            app.shader_selection_anchor.clear();
        }

        void shader_toggle_selection(App& app, const std::string& name)
        {
            auto it = std::find(app.shader_selections.begin(), app.shader_selections.end(), name);
            if (it == app.shader_selections.end())
            {
                app.shader_selections.push_back(name);
            }
            else
            {
                app.shader_selections.erase(it);
            }
        }

        void shader_select_range(App& app, const std::vector<std::string>& order, const std::string& name)
        {
            auto anchor = std::find(order.begin(), order.end(), app.shader_selection_anchor);
            auto target = std::find(order.begin(), order.end(), name);
            if (anchor == order.end() || target == order.end())
            {
                shader_clear_selection(app);
                shader_add_selection(app, name);
                app.shader_selection_anchor = name;
                return;
            }
            if (anchor > target)
            {
                std::swap(anchor, target);
            }
            app.shader_selections.assign(anchor, target + 1);
        }

        std::vector<std::string> selected_shader_names(const App& app, const std::string& fallback)
        {
            if (app.shader_selections.empty())
            {
                return fallback.empty() ? std::vector<std::string>() : std::vector<std::string>{ fallback };
            }
            return app.shader_selections;
        }

        void draw_shader_context_menu(App& app, const ShaderContext& context)
        {
            const ShaderEntry* entry = app.library.find(context.name);
            if (!entry || entry->path.empty())
            {
                ImGui::MenuItem("No source file", nullptr, false, false);
                return;
            }

            const std::vector<std::string> names = selected_shader_names(app, context.name);
            if (ImGui::MenuItem("Open in external editor"))
            {
                app.open_source_external(entry->path, 1, 1);
            }
            if (ImGui::MenuItem("Quick edit in PSL"))
            {
                if (context.pixel)
                {
                    app.select_pixel(context.name);
                }
                else
                {
                    app.select_vertex(context.name);
                }
                app.open_source_at(entry->path, 1, 1);
            }
            ImGui::Separator();
            if (ImGui::MenuItem(names.size() > 1 ? "Compile selected" : "Compile"))
            {
                app.compile_shaders(names);
            }
            if (ImGui::BeginMenu("Export compiled"))
            {
                if (ImGui::MenuItem("D3D bytecode (.cso)"))
                {
                    export_shaders_dialog(app, names, ShaderExportFormat::Cso);
                }
                if (ImGui::MenuItem("Valve shader (.vcs)"))
                {
                    export_shaders_dialog(app, names, ShaderExportFormat::Vcs);
                }
                if (ImGui::MenuItem("Disassembly (.asm)"))
                {
                    export_shaders_dialog(app, names, ShaderExportFormat::Asm);
                }
                ImGui::EndMenu();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Copy logical name"))
            {
                ImGui::SetClipboardText(context.name.c_str());
            }
            if (ImGui::MenuItem("Copy path"))
            {
                ImGui::SetClipboardText(entry->path.c_str());
            }
            if (ImGui::MenuItem("Reveal in Explorer"))
            {
                app.reveal_in_explorer(entry->path);
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Select all shaders"))
            {
                app.shader_selections = app.library.all_shaders();
                app.shader_selection_anchor.clear();
            }
            if (ImGui::MenuItem("Clear selection"))
            {
                shader_clear_selection(app);
            }
        }

        void draw_shader_list(
            App& app, bool pixel, const std::vector<std::string>& names, const char* id, float height, ShaderContext& context, bool& open_context)
        {
            ImGui::BeginChild(id, ImVec2(0.0f, height), ImGuiChildFlags_None);
            if (names.empty())
            {
                ImGui::TextDisabled(pixel ? "No pixel shaders found." : "No vertex shaders found.");
            }
            for (const std::string& name : names)
            {
                ShaderEntry* entry = app.library.find(name);
                const bool active = pixel ? name == app.ps_name : name == app.vs_name;
                const bool in_selection = shader_is_selected(app, name);
                std::string label = std::string(shader_marker(entry)) + "  " + name;
                ImGui::PushID(name.c_str());
                if (active)
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_CheckMark));
                }
                const bool clicked = ImGui::Selectable(label.c_str(), in_selection);
                if (active)
                {
                    ImGui::PopStyleColor();
                }
                if (clicked)
                {
                    const ImGuiIO& io = ImGui::GetIO();
                    if (io.KeyCtrl)
                    {
                        shader_toggle_selection(app, name);
                        app.shader_selection_anchor = name;
                    }
                    else if (io.KeyShift)
                    {
                        shader_select_range(app, names, name);
                    }
                    else
                    {
                        shader_clear_selection(app);
                        shader_add_selection(app, name);
                        app.shader_selection_anchor = name;
                        if (active)
                        {
                            if (entry && (!entry->compiled || entry->stale))
                            {
                                app.compile_shader(name);
                            }
                        }
                        else if (pixel)
                        {
                            app.select_pixel(name);
                        }
                        else
                        {
                            app.select_vertex(name);
                        }
                    }
                }
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                {
                    if (!in_selection)
                    {
                        shader_clear_selection(app);
                        shader_add_selection(app, name);
                        app.shader_selection_anchor = name;
                    }
                    context.name = name;
                    context.pixel = pixel;
                    open_context = true;
                }
                ImGui::PopID();
            }
            ImGui::EndChild();
        }
    } // namespace

    void draw_shaders_panel(PanelContext& context)
    {
        App& app = context.app;
        static ShaderContext shader_context;
        bool open_context = false;

        const float available_height = ImGui::GetContentRegionAvail().y;
        const float list_height = std::max(60.0f, (available_height - 50.0f) * 0.5f);
        ImGui::TextUnformatted("Pixel shaders");
        draw_shader_list(app, true, app.library.pixel_shaders(), "##pixel_list", list_height, shader_context, open_context);
        ImGui::Separator();
        ImGui::TextUnformatted("Vertex shaders");
        draw_shader_list(app, false, app.library.vertex_shaders(), "##vertex_list", list_height, shader_context, open_context);

        if (open_context)
        {
            ImGui::OpenPopup("##shader_context");
        }
        if (ImGui::BeginPopup("##shader_context"))
        {
            draw_shader_context_menu(app, shader_context);
            ImGui::EndPopup();
        }
    }
} // namespace psl
