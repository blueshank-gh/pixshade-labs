#include "ui_common.h"

#include <string>

namespace psl
{
    const SurfaceType kSurfaces[] = {
        SurfaceType::Terrain, SurfaceType::Object, SurfaceType::Sky, SurfaceType::SkyDome, SurfaceType::Screen,
    };

    const char* const kSurfaceLabels[] = {
        "Terrain mesh", "Object cube", "Sky quad", "Sky dome", "Screen quad",
    };

    const char* shader_marker(const ShaderEntry* entry, bool active)
    {
        if (!entry)
        {
            return "--";
        }
        if (!entry->error.empty())
        {
            return "!!";
        }
        if (!entry->compiled)
        {
            return "..";
        }
        if (entry->stale)
        {
            return "**";
        }
        return active ? ">>" : "ok";
    }

    std::string problem_summary(int errors, int warnings, const char* fallback)
    {
        std::string note;
        if (errors > 0)
        {
            note += std::to_string(errors) + (errors == 1 ? " error" : " errors");
        }
        if (warnings > 0)
        {
            if (!note.empty())
            {
                note += " and ";
            }
            note += std::to_string(warnings) + (warnings == 1 ? " warning" : " warnings");
        }
        return note.empty() ? std::string(fallback) : note;
    }

    const char* panel_label(PanelId id)
    {
        switch (id)
        {
            case PanelId::Project:
                return "Project";
            case PanelId::Shaders:
                return "Shaders";
            case PanelId::Compiler:
                return "Compiler";
            case PanelId::Viewport:
                return "Viewport";
            case PanelId::Inspector:
                return "Inspector";
            case PanelId::Workflow:
                return "Workflow";
            case PanelId::Profiler:
                return "Profiler";
            case PanelId::CodeEditor:
                return "Code Editor";
            default:
                return "";
        }
    }

    const char* panel_window_name(PanelId id)
    {
        switch (id)
        {
            case PanelId::Project:
                return "Project###project";
            case PanelId::Shaders:
                return "Shaders###shaders";
            case PanelId::Compiler:
                return "Compiler###compiler";
            case PanelId::Viewport:
                return "Viewport###viewport";
            case PanelId::Inspector:
                return "Inspector###inspector";
            case PanelId::Workflow:
                return "Workflow###workflow";
            case PanelId::Profiler:
                return "Profiler###profiler";
            case PanelId::CodeEditor:
                return "Code Editor###code_editor";
            default:
                return "";
        }
    }
} // namespace psl