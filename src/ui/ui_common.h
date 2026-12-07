#pragma once

#include "app/app.h"
#include "imgui.h"

#include <string>
#include <vector>

namespace psl
{
    struct PanelContext
    {
        App& app;
        const std::vector<App::Problem>& problems;
        int errors = 0;
        int warnings = 0;
    };

    extern const SurfaceType kSurfaces[5];
    extern const char* const kSurfaceLabels[5];

    const char* shader_marker(const ShaderEntry* entry);
    void export_shaders_dialog(App& app, const std::vector<std::string>& names, ShaderExportFormat format);
    std::string problem_summary(int errors, int warnings, const char* fallback);
    const char* panel_label(PanelId id);
    const char* panel_window_name(PanelId id);
} // namespace psl
