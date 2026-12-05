#pragma once

#include "ui/ui_common.h"

namespace psl
{
    void draw_project_panel(PanelContext& context);
    void draw_shaders_panel(PanelContext& context);
    void draw_compiler_panel(PanelContext& context);
    void draw_viewport_panel(PanelContext& context);
    void draw_inspector_panel(PanelContext& context);
    void draw_workflow_panel(PanelContext& context);
    void draw_profiler_panel(PanelContext& context);
    void draw_code_editor_panel(PanelContext& context);
} // namespace psl
