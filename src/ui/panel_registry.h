#pragma once

#include "app/app.h"
#include "imgui.h"

#include <vector>

namespace psl
{
    struct PanelContext;

    struct PanelDescriptor
    {
        PanelId id;
        const char* window_name;
        ImGuiWindowFlags flags;
        void (*draw)(PanelContext&);
        bool external;
        bool title_with_errors;
    };

    void draw_panel_rail(App& app);
    void build_default_layout(App& app, ImGuiID dockspace_id, ImVec2 size);
    void draw_dock_outlines(ImGuiID dockspace_id);
    void draw_workspace_panels(App& app, const std::vector<App::Problem>& problems, int errors, int warnings);
} // namespace psl
