#include "ui_common.h"

#include "data/util.h"

#include <algorithm>
#include <commdlg.h>
#include <string>
#include <windows.h>

namespace psl
{
    namespace
    {
        const char* export_extension(ShaderExportFormat format)
        {
            switch (format)
            {
                case ShaderExportFormat::Vcs:
                    return ".vcs";
                case ShaderExportFormat::Asm:
                    return ".asm";
                default:
                    return ".cso";
            }
        }

        const wchar_t* export_filter(ShaderExportFormat format)
        {
            switch (format)
            {
                case ShaderExportFormat::Vcs:
                    return L"Valve compiled shader (*.vcs)\0*.vcs\0All files\0*.*\0";
                case ShaderExportFormat::Asm:
                    return L"Shader assembly (*.asm)\0*.asm\0All files\0*.*\0";
                default:
                    return L"D3D shader bytecode (*.cso)\0*.cso\0All files\0*.*\0";
            }
        }

        bool choose_export_path(App& app, const std::string& name, const char* extension, const wchar_t* filter, std::string& path)
        {
            wchar_t selected_file[MAX_PATH * 4]{};
            const std::wstring default_name = utf8_to_widen(name + extension);
            wcsncpy_s(selected_file, default_name.c_str(), _TRUNCATE);

            const std::wstring initial_dir = app.project_loaded ? utf8_to_widen(app.project_root) : std::wstring();
            const std::wstring default_ext = utf8_to_widen(extension + 1);

            OPENFILENAMEW dialog{};
            dialog.lStructSize = sizeof(dialog);
            dialog.hwndOwner = app.window;
            dialog.lpstrFilter = filter;
            dialog.lpstrFile = selected_file;
            dialog.nMaxFile = static_cast<DWORD>(sizeof(selected_file) / sizeof(selected_file[0]));
            dialog.lpstrInitialDir = initial_dir.empty() ? nullptr : initial_dir.c_str();
            dialog.lpstrDefExt = default_ext.c_str();
            dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

            if (!GetSaveFileNameW(&dialog))
            {
                return false;
            }
            path = widen_to_utf8(selected_file);
            return !path.empty();
        }
    } // namespace

    const SurfaceType kSurfaces[] = {
        SurfaceType::Terrain, SurfaceType::Object, SurfaceType::Sky, SurfaceType::SkyDome, SurfaceType::Screen,
    };

    const char* const kSurfaceLabels[] = {
        "Terrain mesh", "Object cube", "Sky quad", "Sky dome", "Screen quad",
    };

    const char* shader_marker(const ShaderEntry* entry)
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
        return "ok";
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

    void export_shaders_dialog(App& app, const std::vector<std::string>& names, ShaderExportFormat format)
    {
        std::vector<std::string> unique;
        for (const std::string& name : names)
        {
            if (std::find(unique.begin(), unique.end(), name) == unique.end())
            {
                unique.push_back(name);
            }
        }
        if (unique.empty())
        {
            return;
        }

        const char* extension = export_extension(format);
        const wchar_t* filter = export_filter(format);

        if (unique.size() == 1)
        {
            std::string path;
            if (!choose_export_path(app, unique.front(), extension, filter, path))
            {
                return;
            }
            std::string error;
            if (app.library.export_compiled(unique.front(), format, path, error))
            {
                app.status = "exported " + file_name(path);
            }
            else
            {
                app.status = error;
            }
            return;
        }

        std::string directory;
        if (!app.choose_directory(directory))
        {
            return;
        }

        int exported = 0;
        int failed = 0;
        for (const std::string& name : unique)
        {
            std::string error;
            if (app.library.export_compiled(name, format, path_join(directory, name + extension), error))
            {
                ++exported;
            }
            else
            {
                ++failed;
            }
        }
        app.status = "exported " + std::to_string(exported) + " of " + std::to_string(unique.size()) + " shader(s)";
        if (failed > 0)
        {
            app.status += ", " + std::to_string(failed) + " failed";
        }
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