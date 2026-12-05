#include "imgui.h"
#include "panels.h"
#include "ui/ui_common.h"

#include <algorithm>
#include <string>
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

        void draw_shader_context_menu(App& app, const ShaderContext& context)
        {
            const ShaderEntry* entry = app.library.find(context.name);
            if (!entry || entry->path.empty())
            {
                ImGui::MenuItem("No source file", nullptr, false, false);
                return;
            }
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
                std::string label = std::string(shader_marker(entry, active)) + "  " + name;
                ImGui::PushID(name.c_str());
                if (ImGui::Selectable(label.c_str(), active))
                {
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
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                {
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
