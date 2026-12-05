#include "app_internal.h"
#include "imgui.h"

#include <algorithm>
#include <commdlg.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <shellapi.h>
#include <shlobj.h>
#include <string>
#include <vector>

namespace psl
{
    namespace
    {
        std::wstring existing_file(const std::wstring& path)
        {
            const DWORD attributes = GetFileAttributesW(path.c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
            {
                return path;
            }
            return {};
        }

        std::wstring find_code_command()
        {
            wchar_t root[MAX_PATH * 4]{};
            const auto read_root = [&](const wchar_t* name) -> std::wstring {
                const DWORD length = GetEnvironmentVariableW(name, root, static_cast<DWORD>(std::size(root)));
                if (length == 0 || length >= std::size(root))
                {
                    return {};
                }
                return std::wstring(root, length);
            };

            if (const std::wstring local = read_root(L"LOCALAPPDATA"); !local.empty())
            {
                std::wstring candidate = (std::filesystem::path(local) / L"Programs" / L"Microsoft VS Code" / L"bin" / L"code.cmd").wstring();
                if (!existing_file(candidate).empty())
                {
                    return candidate;
                }
            }
            for (const wchar_t* name : { L"ProgramFiles", L"ProgramFiles(x86)" })
            {
                if (const std::wstring base = read_root(name); !base.empty())
                {
                    std::wstring candidate = (std::filesystem::path(base) / L"Microsoft VS Code" / L"bin" / L"code.cmd").wstring();
                    if (!existing_file(candidate).empty())
                    {
                        return candidate;
                    }
                }
            }

            wchar_t path_env[32767]{};
            const DWORD path_length = GetEnvironmentVariableW(L"PATH", path_env, static_cast<DWORD>(std::size(path_env)));
            if (path_length == 0 || path_length >= std::size(path_env))
            {
                return {};
            }
            for (const wchar_t* name : { L"code.cmd", L"code.exe" })
            {
                wchar_t found[MAX_PATH * 4]{};
                const DWORD length = SearchPathW(path_env, name, nullptr, static_cast<DWORD>(std::size(found)), found, nullptr);
                if (length > 0 && length < std::size(found) && std::filesystem::path(found).is_absolute())
                {
                    return std::wstring(found, length);
                }
            }
            return {};
        }
    } // namespace

    using namespace app_detail;

    void App::open_new_folder_dialog(const std::string& parent)
    {
        if (!project_loaded || project.is_scratch())
        {
            status = "New Folder requires an open project";
            return;
        }
        new_explorer_dialog_open = true;
        new_explorer_is_folder = true;
        new_explorer_lua = false;
        new_explorer_parent = parent.empty() ? project.root() : parent;
        new_explorer_name[0] = 0;
        new_explorer_error.clear();
    }

    void App::open_new_file_dialog(const std::string& parent, const std::string& default_name)
    {
        if (!project_loaded || project.is_scratch())
        {
            status = "New File requires an open project";
            return;
        }
        new_explorer_dialog_open = true;
        new_explorer_is_folder = false;
        new_explorer_lua = false;
        new_explorer_parent = parent.empty() ? project.root() : parent;
        const std::string name = default_name.empty() ? std::string("untitled.txt") : default_name;
        std::snprintf(new_explorer_name, sizeof(new_explorer_name), "%s", name.c_str());
        new_explorer_error.clear();
    }

    void App::open_new_lua_dialog(const std::string& parent)
    {
        if (!project_loaded || project.is_scratch())
        {
            status = "New Lua Script requires an open project";
            return;
        }
        new_explorer_dialog_open = true;
        new_explorer_is_folder = false;
        new_explorer_lua = true;
        new_explorer_parent = parent.empty() ? project.root() : parent;
        std::snprintf(new_explorer_name, sizeof(new_explorer_name), "%s", "script.lua");
        new_explorer_error.clear();
    }

    void App::draw_new_explorer_dialog()
    {
        if (!new_explorer_dialog_open)
        {
            return;
        }
        const char* title = new_explorer_is_folder ? "New Folder" : (new_explorer_lua ? "New Lua Script" : "New File");
        if (!ImGui::IsPopupOpen(title))
        {
            ImGui::OpenPopup(title);
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(540.0f, 0.0f), ImVec2(640.0f, FLT_MAX));
        if (ImGui::BeginPopupModal(title, &new_explorer_dialog_open, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextDisabled("Parent: %s", new_explorer_parent.c_str());
            ImGui::Spacing();
            ImGui::TextDisabled(
                new_explorer_is_folder ? "Folder name or relative path"
                                       : (new_explorer_lua ? "Lua script name or relative path" : "File name or relative path"));
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputText("##new_explorer_name", new_explorer_name, sizeof(new_explorer_name));
            ImGui::TextDisabled("Use forward slashes to create subfolders, for example lua/my_script.lua.");
            if (!new_explorer_is_folder && new_explorer_lua)
            {
                ImGui::TextDisabled("A starter evaluate(ctx) function is written into the new script.");
            }
            else if (!new_explorer_is_folder)
            {
                ImGui::TextDisabled("The file is created empty and opened in the Code Editor.");
            }
            if (!new_explorer_error.empty())
            {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.38f, 1.0f), "%s", new_explorer_error.c_str());
            }
            ImGui::Spacing();
            if (ImGui::Button(new_explorer_is_folder ? "Create Folder" : "Create File", ImVec2(140.0f, 0.0f)))
            {
                static const char* kLuaTemplate = R"(function evaluate(ctx)
    local t = ctx.time
    return {
        x = 0.5 + 0.5 * math.sin(t),
        y = 0.5 + 0.5 * math.cos(t),
        z = 0.5,
        w = 1.0,
    }
end
)";
                const std::string content = new_explorer_lua ? std::string(kLuaTemplate) : std::string();
                std::string error;
                if (create_explorer_entry(new_explorer_is_folder, new_explorer_parent, new_explorer_name, content, error))
                {
                    new_explorer_dialog_open = false;
                    new_explorer_error.clear();
                    ImGui::CloseCurrentPopup();
                }
                else
                {
                    new_explorer_error = error;
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f)))
            {
                new_explorer_dialog_open = false;
                new_explorer_error.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    bool App::create_explorer_entry(bool folder, const std::string& parent, const std::string& name, const std::string& content, std::string& error)
    {
        if (!project_loaded || project.is_scratch())
        {
            error = "creating files requires an open project";
            return false;
        }
        const std::string clean_name = trim_string(name);
        if (clean_name.empty())
        {
            error = "the name cannot be empty";
            return false;
        }
        const std::filesystem::path name_path(clean_name);
        if (name_path.is_absolute() || clean_name.find(':') != std::string::npos)
        {
            error = "use a relative name, not an absolute path";
            return false;
        }
        for (const std::filesystem::path& part : name_path)
        {
            if (part == "..")
            {
                error = "the path must stay inside the project";
                return false;
            }
        }
        std::error_code code;
        const std::filesystem::path parent_path(parent);
        if (!std::filesystem::is_directory(parent_path, code) || code)
        {
            error = "the parent folder does not exist";
            return false;
        }
        const std::filesystem::path target = (parent_path / name_path).lexically_normal();
        const std::filesystem::path root_canonical = std::filesystem::weakly_canonical(std::filesystem::path(project.root()), code);
        if (code)
        {
            error = "could not resolve the project folder";
            return false;
        }
        const std::filesystem::path target_canonical = std::filesystem::weakly_canonical(target, code);
        if (code)
        {
            error = "could not resolve the target path";
            return false;
        }
        const std::filesystem::path relative = std::filesystem::relative(target_canonical, root_canonical, code);
        const std::string relative_text = code ? std::string() : relative.generic_string();
        if (code || relative_text.empty() || relative_text == ".." || relative_text.rfind("../", 0) == 0)
        {
            error = "the path must stay inside the project";
            return false;
        }
        if (std::filesystem::exists(target, code) && !code)
        {
            error = "an item with that name already exists";
            return false;
        }
        if (folder)
        {
            std::filesystem::create_directories(target, code);
            if (code)
            {
                error = "could not create the folder: " + code.message();
                return false;
            }
            status = "created folder " + relative_text;
        }
        else
        {
            std::filesystem::create_directories(target.parent_path(), code);
            if (code)
            {
                error = "could not create the parent folder: " + code.message();
                return false;
            }
            if (!write_text_file(target.string(), content, error))
            {
                return false;
            }
            status = "created file " + relative_text;
        }
        explorer_loaded = false;
        refresh_explorer();
        if (!folder && EditorTabs::is_text_file(target.string()))
        {
            std::string editor_error;
            if (!editor.open(target.string(), editor_error))
            {
                status = "created " + relative_text + " but could not open the editor: " + editor_error;
            }
        }
        else if (!folder)
        {
            reveal_in_explorer(target.string());
        }
        return true;
    }

    void App::open_lua_editor(const std::string& path)
    {
        if (path.empty())
        {
            status = "the Lua node has no script path";
            return;
        }
        std::filesystem::path candidate(path);
        std::string resolved = candidate.is_absolute() ? path : path_join(project_loaded ? project.root() : current_directory(), path);
        std::string error;
        if (!editor.open(resolved, error))
        {
            status = error;
            project_error = error;
            return;
        }
        status = "opened " + file_name(resolved);
    }

    void App::save_lua_editor()
    {
        std::string path;
        std::string error;
        if (!editor.save_active(&path, error))
        {
            status = error;
            return;
        }
        status = path.empty() ? std::string() : "saved " + file_name(path);
    }

    void App::draw_lua_editor()
    {
        editor.draw();
        std::vector<std::string> saved_paths = editor.take_saved_paths();
        apply_editor_saved_paths(saved_paths);
    }

    void App::apply_editor_saved_paths(const std::vector<std::string>& saved_paths)
    {
        if (!project_loaded || saved_paths.empty())
        {
            return;
        }
        std::string root = normalized_path(project.root());
        bool shader_saved = false;
        for (const std::string& path : saved_paths)
        {
            if (path.empty())
            {
                continue;
            }
            std::string normalized = normalized_path(path);
            bool under_project = !root.empty() && (normalized == root || normalized.rfind(root + "\\", 0) == 0);
            if (!under_project)
            {
                continue;
            }
            std::string extension = lowercase(std::filesystem::path(path).extension().string());
            if (extension == ".hlsl" || extension == ".hlsli" || extension == ".fx")
            {
                shader_saved = true;
                break;
            }
        }
        if (!shader_saved)
        {
            return;
        }
        library.rescan();
        compile_active();
        sync_editor_diagnostics();
        explorer_loaded = false;
        if (library_tab == 0)
        {
            refresh_explorer();
        }
    }

    void App::open_source_at(const std::string& path, int line, int column)
    {
        if (path.empty())
        {
            status = "no source file is available";
            return;
        }
        const std::string resolved = resolve_source_path(path);
        if (resolved.empty())
        {
            status = "source file not found: " + path;
            return;
        }
        if (EditorTabs::is_text_file(resolved))
        {
            std::string error;
            if (!editor.open_at(resolved, std::max(line, 1), std::max(column, 1), error))
            {
                status = error;
            }
            return;
        }
        open_source_external(resolved, line, column);
    }

    void App::open_source_external(const std::string& path, int line, int column)
    {
        if (path.empty())
        {
            status = "no source file is available";
            return;
        }
        const std::string resolved = resolve_source_path(path);
        if (resolved.empty())
        {
            status = "source file not found: " + path;
            return;
        }
        line = std::max(line, 1);
        column = std::max(column, 1);
        const std::wstring code_path = find_code_command();
        if (code_path.empty())
        {
            status = "Visual Studio Code was not found";
            return;
        }
        const std::wstring wide_path = utf8_to_widen(normalized_path(resolved));
        const std::wstring target = wide_path + L":" + std::to_wstring(line) + L":" + std::to_wstring(column);
        const std::wstring parameters = L"--goto \"" + target + L"\"";
        HINSTANCE launched = ShellExecuteW(window, L"open", code_path.c_str(), parameters.c_str(), nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(launched) <= 32)
        {
            status = "could not open " + path;
            return;
        }
        status = "opened " + file_name(resolved) + " at line " + std::to_string(line);
    }

    void App::open_path_default(const std::string& path)
    {
        const std::string resolved = resolve_source_path(path);
        if (resolved.empty())
        {
            status = "source file not found: " + path;
            return;
        }
        static constexpr const char* kSafeExtensions[] = { ".png", ".jpg", ".jpeg", ".bmp", ".gif", ".tif", ".tiff", ".ico" };
        const std::string extension = lowercase(std::filesystem::path(resolved).extension().string());
        bool safe = false;
        for (const char* candidate : kSafeExtensions)
        {
            if (extension == candidate)
            {
                safe = true;
                break;
            }
        }
        if (!safe)
        {
            status = "unsupported external file type: " + extension;
            return;
        }
        const std::wstring wide_path = utf8_to_widen(normalized_path(resolved));
        HINSTANCE launched = ShellExecuteW(window, L"open", wide_path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(launched) <= 32)
        {
            status = "could not open " + path;
            return;
        }
        status = "opened " + file_name(resolved);
    }

    void App::open_active_shader_source()
    {
        std::string name = last_compile_name;
        if (name.empty() || !library.find(name))
        {
            name = ps_name;
        }
        if (name.empty() || !library.find(name))
        {
            name = vs_name;
        }
        const ShaderEntry* entry = library.find(name);
        if (!entry || entry->path.empty())
        {
            status = "no shader source is selected";
            return;
        }
        open_source_external(entry->path, 1, 1);
    }

    void App::refresh_explorer()
    {
        explorer = ProjectExplorer{};
        if (!project_loaded)
        {
            explorer_loaded = false;
            return;
        }
        std::string error;
        if (!project.build_explorer(explorer, error))
        {
            explorer_loaded = true;
            project_error = error;
            status = error;
            return;
        }
        explorer_loaded = true;
    }

    void App::reveal_in_explorer(const std::string& path)
    {
        if (path.empty())
        {
            return;
        }
        std::string resolved = path;
        if (project_loaded && !file_exists(resolved) && !directory_exists(resolved) && !std::filesystem::path(path).is_absolute())
        {
            std::string candidate = project.resolve(path);
            if (file_exists(candidate) || directory_exists(candidate))
            {
                resolved = candidate;
            }
        }
        if (!file_exists(resolved) && !directory_exists(resolved))
        {
            resolved = resolve_source_path(path);
            if (resolved.empty())
            {
                return;
            }
        }
        std::wstring wide_path = utf8_to_widen(normalized_path(resolved));
        std::wstring parameters = L"/select,\"" + wide_path + L"\"";
        HINSTANCE launched = ShellExecuteW(window, L"open", L"explorer.exe", parameters.c_str(), nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(launched) <= 32)
        {
            status = "could not reveal " + path;
        }
    }

    void App::open_texture_dialog(int sampler_index)
    {
        wchar_t selected_file[MAX_PATH * 4]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = window;
        dialog.lpstrFilter = L"Images (*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff)\0*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff\0All files\0*.*\0";
        dialog.lpstrFile = selected_file;
        dialog.nMaxFile = static_cast<DWORD>(std::size(selected_file));
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

        if (!GetOpenFileNameW(&dialog))
        {
            return;
        }

        std::string path = widen_to_utf8(selected_file);
        std::string error;
        if (!textures.load_image(renderer.device(), path, error))
        {
            status = error;
            return;
        }
        sampler_choices[ps_name][sampler_index] = "file:" + normalized_path(path);
        state_dirty = true;
        status = "loaded texture " + file_name(path);
    }
} // namespace psl