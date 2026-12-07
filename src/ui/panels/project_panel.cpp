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
        std::string explorer_shader_name(const ShaderLibrary& library, const std::string& path)
        {
            const std::string target = normalized_path(path);
            for (const std::string& name : library.all_shaders())
            {
                const ShaderEntry* entry = library.find(name);
                if (entry && !entry->path.empty() && normalized_path(entry->path) == target)
                {
                    return name;
                }
            }
            return {};
        }

        ShaderStage explorer_shader_stage(const std::string& path, const ShaderEntry* entry)
        {
            if (entry)
            {
                return entry->stage;
            }
            const std::string name = lowercase(file_name(path));
            if (name.find("_ps") != std::string::npos || name.rfind("ps_", 0) == 0 || name.rfind("ps", 0) == 0)
            {
                return ShaderStage::Pixel;
            }
            return ShaderStage::Vertex;
        }

        bool explorer_is_selected(const App& app, const std::string& path)
        {
            const std::string target = normalized_path(path);
            for (const std::string& selected : app.explorer_selections)
            {
                if (normalized_path(selected) == target)
                {
                    return true;
                }
            }
            return false;
        }

        void explorer_add_selection(App& app, const std::string& path)
        {
            if (!explorer_is_selected(app, path))
            {
                app.explorer_selections.push_back(path);
            }
        }

        void explorer_clear_selection(App& app)
        {
            app.explorer_selections.clear();
            app.explorer_selection.clear();
        }

        void explorer_toggle_selection(App& app, const std::string& path)
        {
            const std::string target = normalized_path(path);
            auto it = std::find_if(app.explorer_selections.begin(), app.explorer_selections.end(), [&](const std::string& selected) {
                return normalized_path(selected) == target;
            });
            if (it == app.explorer_selections.end())
            {
                app.explorer_selections.push_back(path);
            }
            else
            {
                app.explorer_selections.erase(it);
            }
        }

        void explorer_select_range(App& app, const std::vector<std::string>& order, const std::string& path)
        {
            const std::string anchor_path = normalized_path(app.explorer_selection);
            const std::string target_path = normalized_path(path);
            auto anchor = std::find_if(
                order.begin(), order.end(), [&](const std::string& candidate) { return normalized_path(candidate) == anchor_path; });
            auto target = std::find_if(
                order.begin(), order.end(), [&](const std::string& candidate) { return normalized_path(candidate) == target_path; });
            if (anchor == order.end() || target == order.end())
            {
                explorer_clear_selection(app);
                explorer_add_selection(app, path);
                app.explorer_selection = path;
                return;
            }
            if (anchor > target)
            {
                std::swap(anchor, target);
            }
            app.explorer_selections.assign(anchor, target + 1);
        }

        std::vector<std::string> explorer_selected_shader_names(const App& app)
        {
            std::vector<std::string> names;
            for (const std::string& path : app.explorer_selections)
            {
                std::string name = explorer_shader_name(app.library, path);
                if (name.empty())
                {
                    const std::string candidate = file_stem(path);
                    if (app.library.find(candidate))
                    {
                        name = candidate;
                    }
                }
                if (!name.empty() && std::find(names.begin(), names.end(), name) == names.end())
                {
                    names.push_back(name);
                }
            }
            return names;
        }

        void draw_explorer_file(App& app, const ProjectFileNode& node, const std::vector<std::string>& visible_order)
        {
            const bool shader_candidate = node.kind == "shader" || node.kind == "include";
            const std::string shader_name = shader_candidate ? explorer_shader_name(app.library, node.path) : std::string();
            const ShaderEntry* shader = shader_name.empty() ? nullptr : app.library.find(shader_name);
            const bool is_shader = shader_candidate || !shader_name.empty();
            std::string label;
            if (is_shader)
            {
                label = std::string(shader_marker(shader)) + "  ";
            }
            label += node.name;

            ImGui::PushID(node.path.c_str());
            const bool in_selection = explorer_is_selected(app, node.path);
            if (ImGui::Selectable(label.c_str(), in_selection))
            {
                const ImGuiIO& io = ImGui::GetIO();
                if (io.KeyCtrl)
                {
                    explorer_toggle_selection(app, node.path);
                    app.explorer_selection = node.path;
                }
                else if (io.KeyShift)
                {
                    explorer_select_range(app, visible_order, node.path);
                }
                else
                {
                    explorer_clear_selection(app);
                    explorer_add_selection(app, node.path);
                    app.explorer_selection = node.path;
                }
            }
            const bool hovered = ImGui::IsItemHovered();
            if (hovered)
            {
                ImGui::SetTooltip("%s\n%s", node.relative.c_str(), node.kind.c_str());
            }
            if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                if (node.text)
                {
                    app.open_source_at(node.path, 1, 1);
                }
                else
                {
                    app.open_path_default(node.path);
                }
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !in_selection)
            {
                explorer_clear_selection(app);
                explorer_add_selection(app, node.path);
                app.explorer_selection = node.path;
            }
            if (ImGui::BeginPopupContextItem("##explorer_file_menu"))
            {
                if (ImGui::MenuItem("Open in external editor"))
                {
                    app.open_source_external(node.path, 1, 1);
                }
                if (node.text)
                {
                    if (ImGui::MenuItem("Quick edit in PSL"))
                    {
                        app.open_source_at(node.path, 1, 1);
                    }
                }
                if (ImGui::MenuItem("Reveal in Explorer"))
                {
                    app.reveal_in_explorer(node.path);
                }
                if (ImGui::MenuItem("Copy path"))
                {
                    ImGui::SetClipboardText(node.path.c_str());
                }
                if (is_shader)
                {
                    ImGui::Separator();
                    std::string selection = shader_name;
                    if (selection.empty())
                    {
                        const std::string candidate = file_stem(node.path);
                        if (app.library.find(candidate))
                        {
                            selection = candidate;
                        }
                    }
                    const ShaderStage stage = explorer_shader_stage(node.path, shader);
                    ImGui::BeginDisabled(selection.empty());
                    if (ImGui::MenuItem("Set active shader"))
                    {
                        if (stage == ShaderStage::Pixel)
                        {
                            app.select_pixel(selection);
                        }
                        else
                        {
                            app.select_vertex(selection);
                        }
                    }
                    ImGui::EndDisabled();

                    std::vector<std::string> names = explorer_selected_shader_names(app);
                    if (names.empty() && !selection.empty())
                    {
                        names.push_back(selection);
                    }
                    ImGui::BeginDisabled(names.empty());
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
                    ImGui::EndDisabled();
                }
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }

        void draw_project_actions_menu(App& app, const std::string& parent)
        {
            if (ImGui::MenuItem("New Folder..."))
            {
                app.open_new_folder_dialog(parent);
            }
            if (ImGui::MenuItem("New File..."))
            {
                app.open_new_file_dialog(parent);
            }
            if (ImGui::MenuItem("New Lua Script..."))
            {
                app.open_new_lua_dialog(parent);
            }
            ImGui::Separator();
            if (ImGui::MenuItem("New Shader..."))
            {
                app.open_new_shader_dialog();
            }
            if (ImGui::MenuItem("Add shader files..."))
            {
                app.open_shader_import_dialog();
            }
            if (ImGui::MenuItem("Add shader folder..."))
            {
                app.open_shader_folder_dialog();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Refresh"))
            {
                app.refresh_explorer();
            }
        }

        void draw_explorer_node(
            App& app, const ProjectFileNode& node, bool is_root, const std::vector<std::string>& visible_order,
            std::vector<std::string>& current_visible)
        {
            if (!node.directory)
            {
                current_visible.push_back(node.path);
                draw_explorer_file(app, node, visible_order);
                return;
            }
            ImGui::PushID(node.path.c_str());
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow;
            if (is_root)
            {
                flags |= ImGuiTreeNodeFlags_DefaultOpen;
            }
            const bool open = ImGui::TreeNodeEx(node.name.c_str(), flags);
            if (ImGui::IsItemHovered() && !ImGui::IsItemToggledOpen())
            {
                ImGui::SetTooltip("%s", node.relative.empty() ? node.path.c_str() : node.relative.c_str());
            }
            if (ImGui::BeginPopupContextItem("##explorer_dir_menu"))
            {
                draw_project_actions_menu(app, node.path);
                ImGui::Separator();
                if (ImGui::MenuItem("Reveal in Explorer"))
                {
                    app.reveal_in_explorer(node.path);
                }
                if (ImGui::MenuItem("Copy path"))
                {
                    ImGui::SetClipboardText(node.path.c_str());
                }
                ImGui::EndPopup();
            }
            if (open)
            {
                for (const ProjectFileNode& child : node.children)
                {
                    draw_explorer_node(app, child, false, visible_order, current_visible);
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }

        void draw_explorer_tab(App& app)
        {
            if (!app.explorer_loaded)
            {
                app.refresh_explorer();
            }
            if (ImGui::Button("Refresh"))
            {
                app.refresh_explorer();
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%d files, %d folders", static_cast<int>(app.explorer.files), static_cast<int>(app.explorer.directories));
            if (!app.explorer.errors.empty())
            {
                if (ImGui::TreeNodeEx("Warnings", ImGuiTreeNodeFlags_SpanAvailWidth))
                {
                    for (const std::string& warning : app.explorer.errors)
                    {
                        ImGui::TextWrapped("%s", warning.c_str());
                    }
                    ImGui::TreePop();
                }
            }
            ImGui::Separator();
            ImGui::TextDisabled("Right-click the tree to add shaders.");
            static std::vector<std::string> previous_visible;
            std::vector<std::string> current_visible;
            ImGui::BeginChild("##explorer_tree", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
            if (!app.explorer.root.path.empty() || !app.explorer.root.name.empty())
            {
                draw_explorer_node(app, app.explorer.root, true, previous_visible, current_visible);
            }
            else
            {
                ImGui::TextDisabled("No project files were found.");
            }
            if (ImGui::BeginPopupContextWindow("##explorer_bg", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
            {
                draw_project_actions_menu(app, app.project.root());
                ImGui::EndPopup();
            }
            ImGui::EndChild();
            previous_visible = std::move(current_visible);
        }
    } // namespace

    void draw_project_panel(PanelContext& context)
    {
        draw_explorer_tab(context.app);
    }
} // namespace psl