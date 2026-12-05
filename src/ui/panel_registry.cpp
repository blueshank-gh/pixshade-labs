#include "panel_registry.h"

#include "imgui.h"
#include "imgui_internal.h"
#include "panels/panels.h"
#include "ui_common.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace psl
{
    namespace
    {
        void draw_dock_outline_node(ImDrawList* draw, ImGuiDockNode* node, ImU32 color)
        {
            if (!node || !node->IsVisible)
            {
                return;
            }
            if (node->IsLeafNode())
            {
                if (node->Windows.Size == 0)
                {
                    return;
                }
                const ImVec2 min(node->Pos.x + 0.5f, node->Pos.y + 0.5f);
                const ImVec2 max(node->Pos.x + node->Size.x - 0.5f, node->Pos.y + node->Size.y - 0.5f);
                draw->AddRect(min, max, color, 0.0f, 0, 1.0f);
                return;
            }
            draw_dock_outline_node(draw, node->ChildNodes[0], color);
            draw_dock_outline_node(draw, node->ChildNodes[1], color);
        }

        const PanelDescriptor kPanels[] = {
            { PanelId::Project, panel_window_name(PanelId::Project), 0, draw_project_panel, false, false },
            { PanelId::Shaders, panel_window_name(PanelId::Shaders), 0, draw_shaders_panel, false, false },
            { PanelId::Compiler, panel_window_name(PanelId::Compiler), 0, draw_compiler_panel, false, true },
            { PanelId::Viewport, panel_window_name(PanelId::Viewport), ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse,
              draw_viewport_panel, false, false },
            { PanelId::Inspector, panel_window_name(PanelId::Inspector), 0, draw_inspector_panel, false, false },
            { PanelId::Workflow, panel_window_name(PanelId::Workflow), 0, draw_workflow_panel, false, false },
            { PanelId::Profiler, panel_window_name(PanelId::Profiler), 0, draw_profiler_panel, false, false },
            { PanelId::CodeEditor, panel_window_name(PanelId::CodeEditor), 0, draw_code_editor_panel, true, false },
        };

        void draw_panel_window(PanelContext& context, const PanelDescriptor& panel)
        {
            App& app = context.app;
            const int index = static_cast<int>(panel.id);
            if (!app.panel_visible[index])
            {
                return;
            }
            const char* name = panel.window_name;
            char compiler_name[64]{};
            if (panel.title_with_errors)
            {
                std::snprintf(compiler_name, sizeof(compiler_name), "Compiler (%d)###compiler", context.errors);
                name = compiler_name;
            }
            bool* open = &app.panel_visible[index];
            if (ImGui::Begin(name, open, panel.flags | ImGuiWindowFlags_NoCollapse))
            {
                if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
                {
                    app.last_focused_panel = panel.id;
                    int next_tab = app.library_tab;
                    if (panel.id == PanelId::Project)
                    {
                        next_tab = 0;
                    }
                    else if (panel.id == PanelId::Shaders)
                    {
                        next_tab = 1;
                    }
                    else if (panel.id == PanelId::Compiler)
                    {
                        next_tab = 2;
                    }
                    if (next_tab != app.library_tab)
                    {
                        app.library_tab = next_tab;
                        app.mark_state_dirty();
                    }
                }
                panel.draw(context);
            }
            ImGui::End();
        }
    } // namespace

    void build_default_layout(App& app, ImGuiID dockspace_id, ImVec2 size)
    {
        const float width = std::max(size.x, 1.0f);
        const float height = std::max(size.y, 1.0f);
        const float left_ratio = std::clamp(app.library_width / width, 0.14f, 0.32f);
        const float right_ratio = std::clamp(app.inspector_width / width, 0.18f, 0.36f);
        const float bottom_ratio = std::clamp(app.workflow_height / height, 0.18f, 0.45f);

        ImGui::DockBuilderRemoveNode(dockspace_id);
        ImGui::DockBuilderAddNode(dockspace_id, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspace_id, size);

        ImGuiID center = dockspace_id;
        ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, left_ratio, nullptr, &center);
        ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, right_ratio, nullptr, &center);
        ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, bottom_ratio, nullptr, &center);

        ImGui::DockBuilderDockWindow(panel_window_name(PanelId::Project), left);
        ImGui::DockBuilderDockWindow(panel_window_name(PanelId::Shaders), left);
        ImGui::DockBuilderDockWindow(panel_window_name(PanelId::Compiler), left);
        ImGui::DockBuilderDockWindow(panel_window_name(PanelId::Viewport), center);
        ImGui::DockBuilderDockWindow(panel_window_name(PanelId::CodeEditor), center);
        ImGui::DockBuilderDockWindow(panel_window_name(PanelId::Inspector), right);
        ImGui::DockBuilderDockWindow(panel_window_name(PanelId::Workflow), bottom);
        ImGui::DockBuilderDockWindow(panel_window_name(PanelId::Profiler), bottom);
        ImGui::DockBuilderFinish(dockspace_id);

        app.panel_focus[static_cast<int>(PanelId::Project)] = true;
    }

    void draw_dock_outlines(ImGuiID dockspace_id)
    {
        ImGuiDockNode* root = ImGui::DockBuilderGetNode(dockspace_id);
        if (!root)
        {
            return;
        }
        draw_dock_outline_node(ImGui::GetForegroundDrawList(), root, ImGui::GetColorU32(ImGuiCol_Border));
    }

    void draw_workspace_panels(App& app, const std::vector<App::Problem>& problems, int errors, int warnings)
    {
        PanelContext context{ app, problems, errors, warnings };
        for (const PanelDescriptor& panel : kPanels)
        {
            if (!panel.external)
            {
                draw_panel_window(context, panel);
            }
        }
        for (int index = 0; index < kPanelCount; ++index)
        {
            if (!app.panel_focus[index] || !app.panel_visible[index] || index == static_cast<int>(PanelId::CodeEditor))
            {
                continue;
            }
            ImGui::SetWindowFocus(panel_window_name(static_cast<PanelId>(index)));
            app.panel_focus[index] = false;
        }
        for (const PanelDescriptor& panel : kPanels)
        {
            if (panel.external)
            {
                panel.draw(context);
            }
        }
    }
} // namespace psl