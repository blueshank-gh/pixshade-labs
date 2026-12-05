#include "imgui.h"
#include "panel_registry.h"
#include "ui_common.h"

#include <algorithm>
#include <string>

namespace psl
{
    namespace
    {
        void draw_panel_icon(PanelId id, ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color)
        {
            const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
            const float thickness = 1.5f;
            switch (id)
            {
                case PanelId::Project:
                    draw->AddRect(ImVec2(center.x - 7.0f, center.y - 4.0f), ImVec2(center.x + 7.0f, center.y + 6.0f), color, 1.5f, 0, thickness);
                    draw->AddRectFilled(ImVec2(center.x - 7.0f, center.y - 7.0f), ImVec2(center.x - 1.0f, center.y - 3.0f), color, 1.0f);
                    break;
                case PanelId::Shaders:
                    for (int row = -1; row <= 1; ++row)
                    {
                        const float y = center.y + static_cast<float>(row) * 5.0f;
                        const float knob = center.x + (row == -1 ? -3.0f : row == 0 ? 3.0f : -1.5f);
                        draw->AddLine(ImVec2(center.x - 7.0f, y), ImVec2(center.x + 7.0f, y), color, thickness);
                        draw->AddCircleFilled(ImVec2(knob, y), 2.0f, color);
                    }
                    break;
                case PanelId::Compiler:
                    draw->AddCircle(center, 7.0f, color, 16, thickness);
                    draw->AddLine(ImVec2(center.x, center.y - 4.0f), ImVec2(center.x, center.y + 2.0f), color, thickness);
                    draw->AddCircleFilled(ImVec2(center.x, center.y + 5.0f), 1.2f, color);
                    break;
                case PanelId::Viewport:
                    draw->AddRect(ImVec2(center.x - 8.0f, center.y - 6.0f), ImVec2(center.x + 8.0f, center.y + 4.0f), color, 1.5f, 0, thickness);
                    draw->AddLine(ImVec2(center.x, center.y + 4.0f), ImVec2(center.x, center.y + 7.0f), color, thickness);
                    draw->AddLine(ImVec2(center.x - 4.0f, center.y + 7.0f), ImVec2(center.x + 4.0f, center.y + 7.0f), color, thickness);
                    break;
                case PanelId::Inspector:
                    draw->AddRect(ImVec2(center.x - 7.0f, center.y - 7.0f), ImVec2(center.x + 7.0f, center.y + 7.0f), color, 1.0f, 0, thickness);
                    draw->AddLine(ImVec2(center.x - 2.0f, center.y - 7.0f), ImVec2(center.x - 2.0f, center.y + 7.0f), color, thickness);
                    draw->AddLine(ImVec2(center.x + 1.0f, center.y - 3.0f), ImVec2(center.x + 5.0f, center.y - 3.0f), color, 1.2f);
                    draw->AddLine(ImVec2(center.x + 1.0f, center.y), ImVec2(center.x + 5.0f, center.y), color, 1.2f);
                    draw->AddLine(ImVec2(center.x + 1.0f, center.y + 3.0f), ImVec2(center.x + 5.0f, center.y + 3.0f), color, 1.2f);
                    break;
                case PanelId::Workflow:
                    draw->AddCircleFilled(ImVec2(center.x - 6.0f, center.y - 5.0f), 2.5f, color);
                    draw->AddCircleFilled(ImVec2(center.x + 6.0f, center.y - 5.0f), 2.5f, color);
                    draw->AddCircleFilled(ImVec2(center.x, center.y + 6.0f), 2.5f, color);
                    draw->AddLine(ImVec2(center.x - 4.0f, center.y - 4.0f), ImVec2(center.x + 4.0f, center.y - 4.0f), color, thickness);
                    draw->AddLine(ImVec2(center.x - 4.0f, center.y - 3.0f), ImVec2(center.x - 1.0f, center.y + 4.0f), color, thickness);
                    draw->AddLine(ImVec2(center.x + 4.0f, center.y - 3.0f), ImVec2(center.x + 1.0f, center.y + 4.0f), color, thickness);
                    break;
                case PanelId::Profiler:
                    draw->AddLine(ImVec2(center.x - 8.0f, center.y + 7.0f), ImVec2(center.x + 8.0f, center.y + 7.0f), color, thickness);
                    draw->AddRectFilled(ImVec2(center.x - 6.0f, center.y + 1.0f), ImVec2(center.x - 2.0f, center.y + 7.0f), color);
                    draw->AddRectFilled(ImVec2(center.x - 1.0f, center.y - 4.0f), ImVec2(center.x + 3.0f, center.y + 7.0f), color);
                    draw->AddRectFilled(ImVec2(center.x + 4.0f, center.y - 1.0f), ImVec2(center.x + 8.0f, center.y + 7.0f), color);
                    break;
                case PanelId::CodeEditor:
                    draw->AddLine(ImVec2(center.x - 4.0f, center.y - 5.0f), ImVec2(center.x - 8.0f, center.y), color, thickness);
                    draw->AddLine(ImVec2(center.x - 8.0f, center.y), ImVec2(center.x - 4.0f, center.y + 5.0f), color, thickness);
                    draw->AddLine(ImVec2(center.x + 4.0f, center.y - 5.0f), ImVec2(center.x + 8.0f, center.y), color, thickness);
                    draw->AddLine(ImVec2(center.x + 8.0f, center.y), ImVec2(center.x + 4.0f, center.y + 5.0f), color, thickness);
                    draw->AddLine(ImVec2(center.x + 2.0f, center.y - 6.0f), ImVec2(center.x - 2.0f, center.y + 6.0f), color, thickness);
                    break;
                default:
                    break;
            }
        }

        void draw_reset_icon(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color)
        {
            const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
            const float cell = 5.5f;
            const float gap = 2.0f;
            const float origin_x = center.x - cell - gap * 0.5f;
            const float origin_y = center.y - cell - gap * 0.5f;
            for (int row = 0; row < 2; ++row)
            {
                for (int column = 0; column < 2; ++column)
                {
                    const ImVec2 start(origin_x + static_cast<float>(column) * (cell + gap), origin_y + static_cast<float>(row) * (cell + gap));
                    draw->AddRect(start, ImVec2(start.x + cell, start.y + cell), color, 1.0f, 0, 1.3f);
                }
            }
        }

        std::string rail_tooltip(PanelId id, bool visible, bool focused)
        {
            std::string label = panel_label(id);
            if (!visible)
            {
                return "Show " + label;
            }
            if (focused)
            {
                return "Hide " + label;
            }
            return "Focus " + label;
        }

        constexpr float kRailButtonSize = 30.0f;

        bool rail_button(const char* id, bool active, bool focused, const char* tooltip, PanelId icon, bool reset = false)
        {
            ImGui::PushID(id);
            const float size = kRailButtonSize;
            ImGui::InvisibleButton("##button", ImVec2(size, size));
            const bool hovered = ImGui::IsItemHovered();
            const bool clicked = ImGui::IsItemClicked();
            const ImVec2 min = ImGui::GetItemRectMin();
            const ImVec2 max = ImGui::GetItemRectMax();
            ImDrawList* draw = ImGui::GetWindowDrawList();
            if (active || hovered)
            {
                draw->AddRectFilled(min, max, active ? IM_COL32(100, 160, 255, 34) : IM_COL32(255, 255, 255, 16), 5.0f);
            }
            if (active && focused)
            {
                draw->AddRectFilled(ImVec2(min.x, min.y + 5.0f), ImVec2(min.x + 2.0f, max.y - 5.0f), IM_COL32(100, 160, 255, 230), 1.0f);
            }
            const ImU32 color = active ? IM_COL32(220, 232, 248, 255) : IM_COL32(145, 156, 172, 255);
            if (reset)
            {
                draw_reset_icon(draw, min, max, color);
            }
            else
            {
                draw_panel_icon(icon, draw, min, max, color);
            }
            if (hovered)
            {
                ImGui::SetTooltip("%s", tooltip);
            }
            ImGui::PopID();
            return clicked;
        }

        void draw_rail_separator()
        {
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(0.0f, 4.0f));
            const ImVec2 line_pos = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddLine(
                ImVec2(pos.x, line_pos.y), ImVec2(pos.x + kRailButtonSize, line_pos.y), ImGui::GetColorU32(ImGuiCol_Separator), 1.0f);
            ImGui::Dummy(ImVec2(0.0f, 4.0f));
        }
    } // namespace

    void draw_panel_rail(App& app)
    {
        const PanelId left_panels[] = { PanelId::Project, PanelId::Shaders, PanelId::Compiler };
        for (PanelId id : left_panels)
        {
            const int index = static_cast<int>(id);
            const bool visible = app.panel_visible[index];
            const bool focused = app.last_focused_panel == id;
            const std::string tooltip = rail_tooltip(id, visible, focused);
            if (rail_button(panel_label(id), visible, focused, tooltip.c_str(), id))
            {
                if (!visible)
                {
                    app.panel_visible[index] = true;
                    app.panel_focus[index] = true;
                }
                else if (focused)
                {
                    app.panel_visible[index] = false;
                }
                else
                {
                    app.panel_focus[index] = true;
                }
                app.mark_state_dirty();
            }
        }

        draw_rail_separator();

        const PanelId view_panels[] = {
            PanelId::Viewport,
            PanelId::Inspector,
            PanelId::Workflow,
            PanelId::Profiler,
        };
        for (PanelId id : view_panels)
        {
            const int index = static_cast<int>(id);
            const bool visible = app.panel_visible[index];
            const bool focused = app.last_focused_panel == id;
            const std::string tooltip = rail_tooltip(id, visible, focused);
            if (rail_button(panel_label(id), visible, focused, tooltip.c_str(), id))
            {
                if (!visible)
                {
                    app.panel_visible[index] = true;
                    app.panel_focus[index] = true;
                }
                else if (focused)
                {
                    app.panel_visible[index] = false;
                }
                else
                {
                    app.panel_focus[index] = true;
                }
                app.mark_state_dirty();
            }
        }

        draw_rail_separator();

        const bool editor_visible = app.editor.visible();
        const bool editor_focused = app.editor.focused();
        const std::string editor_tooltip = rail_tooltip(PanelId::CodeEditor, editor_visible, editor_focused);
        if (rail_button("Code Editor", editor_visible, editor_focused, editor_tooltip.c_str(), PanelId::CodeEditor))
        {
            if (!editor_visible)
            {
                app.editor.focus_window();
            }
            else if (editor_focused)
            {
                app.editor.set_visible(false);
            }
            else
            {
                app.editor.focus_window();
            }
            app.mark_state_dirty();
        }

        const float reset_y = std::max(ImGui::GetCursorPosY(), ImGui::GetWindowHeight() - 40.0f);
        ImGui::SetCursorPosY(reset_y);
        if (rail_button("Reset Layout", false, false, "Reset Layout", PanelId::Count, true))
        {
            app.reset_layout();
        }
    }
} // namespace psl