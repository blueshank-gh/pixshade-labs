#include "app_internal.h"
#include "data/json.h"
#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <commdlg.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <sstream>
#include <string>
#include <vector>

namespace psl
{
    using namespace app_detail;

    const StageEdit& App::ps_edit() const
    {
        auto it = ps_edits.find(ps_name);
        static const StageEdit empty;
        return it == ps_edits.end() ? empty : it->second;
    }

    const StageEdit& App::vs_edit() const
    {
        auto it = vs_edits.find(vs_name);
        static const StageEdit empty;
        return it == vs_edits.end() ? empty : it->second;
    }

    ShaderEntry* App::active_pixel()
    {
        return ps_name.empty() ? nullptr : library.find(ps_name);
    }

    ShaderEntry* App::active_vertex()
    {
        return vs_name.empty() ? nullptr : library.find(vs_name);
    }

    void App::open_shader_import_dialog()
    {
        Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        {
            shader_import_report = "could not open the shader picker";
            return;
        }
        COMDLG_FILTERSPEC filters[] = {
            { L"Shader sources", L"*.hlsl;*.fx;*.cg;*.glsl" },
            { L"All files", L"*.*" },
        };
        dialog->SetFileTypes(static_cast<UINT>(std::size(filters)), filters);
        DWORD dialog_options = 0;
        dialog->GetOptions(&dialog_options);
        dialog->SetOptions(dialog_options | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
        if (FAILED(dialog->Show(window)))
        {
            return;
        }
        Microsoft::WRL::ComPtr<IShellItemArray> items;
        if (FAILED(dialog->GetResults(&items)))
        {
            return;
        }
        DWORD count = 0;
        items->GetCount(&count);
        std::vector<std::string> paths;
        for (DWORD index = 0; index < count; ++index)
        {
            Microsoft::WRL::ComPtr<IShellItem> item;
            if (FAILED(items->GetItemAt(index, &item)))
            {
                continue;
            }
            PWSTR selected = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &selected)))
            {
                paths.push_back(widen_to_utf8(selected));
                CoTaskMemFree(selected);
            }
        }
        prepare_shader_import(paths);
    }

    void App::open_shader_folder_dialog()
    {
        std::string directory;
        if (!choose_directory(directory))
        {
            return;
        }
        std::vector<std::string> paths;
        std::error_code code;
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::recursive_directory_iterator(directory, std::filesystem::directory_options::skip_permission_denied, code))
        {
            if (code)
            {
                break;
            }
            if (entry.is_regular_file(code) && shader_file_extension_supported(entry.path().string()))
            {
                paths.push_back(entry.path().string());
            }
        }
        prepare_shader_import(paths);
    }

    std::vector<std::string> App::shader_import_roots() const
    {
        std::vector<std::string> roots;
        for (const std::string& root : project.manifest().shader_roots)
        {
            std::string resolved = project.resolve(root);
            std::error_code code;
            std::filesystem::path relative = std::filesystem::relative(std::filesystem::path(resolved), std::filesystem::path(project.root()), code);
            std::string text = code ? std::string() : relative.generic_string();
            if (!directory_exists(resolved) || code || relative.empty() || text == ".." || text.rfind("../", 0) == 0)
            {
                continue;
            }
            std::string normalized = normalized_path(resolved);
            if (std::find(roots.begin(), roots.end(), normalized) == roots.end())
            {
                roots.push_back(normalized);
            }
        }
        std::string fallback = normalized_path(path_join(project.root(), "shaders"));
        if (std::find(roots.begin(), roots.end(), fallback) == roots.end())
        {
            roots.push_back(fallback);
        }
        return roots;
    }

    std::string App::shader_import_root() const
    {
        std::vector<std::string> roots = shader_import_roots();
        return roots.empty() ? path_join(project.root(), "shaders") : roots.front();
    }

    void App::prepare_shader_import(const std::vector<std::string>& paths)
    {
        if (!project_loaded || project.is_scratch())
        {
            shader_import_report = "open a manifest-based project before importing shaders";
            return;
        }
        pending_shader_imports.clear();
        shader_import_error.clear();
        shader_import_destination.clear();
        shader_import_destination = shader_import_root();
        std::set<std::string> used_names;
        std::set<std::string> seen_sources;
        for (const std::string& name : library.all_shaders())
        {
            used_names.insert(lowercase(name));
        }
        int skipped = 0;
        for (const std::string& path : paths)
        {
            if (!shader_file_extension_supported(path))
            {
                ++skipped;
                continue;
            }
            std::string source = normalized_path(path);
            if (!seen_sources.insert(source).second)
            {
                ++skipped;
                continue;
            }
            PendingShaderImport item;
            item.source = source;
            item.stage = shader_stage_from_path(source);
            item.profile = shader_profile_from_path(source, item.stage);
            if (!graphics_api_supports_profile(graphics_api, item.profile))
            {
                item.profile = item.stage == ShaderStage::Pixel ? graphics_api_default_pixel_profile(graphics_api)
                                                                : graphics_api_default_vertex_profile(graphics_api);
            }
            item.logical = std::filesystem::path(source).stem().string();
            std::string base = item.logical;
            int suffix = 2;
            while (!used_names.insert(lowercase(item.logical)).second)
            {
                item.logical = base + "_" + std::to_string(suffix);
                ++suffix;
            }
            pending_shader_imports.push_back(std::move(item));
        }
        if (pending_shader_imports.empty())
        {
            shader_import_report = skipped > 0 ? "no supported shader files were selected" : "no shader files were selected";
            status = shader_import_report;
            return;
        }
        shader_import_report.clear();
        shader_import_dialog_open = true;
    }

    void App::commit_shader_import()
    {
        shader_import_error.clear();
        if (!project_loaded || project.is_scratch() || pending_shader_imports.empty())
        {
            shader_import_error = "no shader files are ready to import";
            return;
        }
        std::string root = shader_import_destination.empty() ? shader_import_root() : shader_import_destination;
        std::error_code code;
        std::filesystem::create_directories(std::filesystem::path(root), code);
        std::set<std::string> used_names;
        for (const std::string& name : library.all_shaders())
        {
            used_names.insert(lowercase(name));
        }
        std::set<std::string> existing_paths;
        for (const ShaderEntrySpec& spec : project.manifest().entries)
        {
            existing_paths.insert(normalized_path(project.resolve(spec.path)));
        }
        for (const std::string& name : library.all_shaders())
        {
            ShaderEntry* entry = library.find(name);
            if (entry)
            {
                existing_paths.insert(normalized_path(entry->path));
            }
        }

        std::vector<ShaderEntrySpec> entries;
        std::string report;
        int imported = 0;
        int skipped = 0;
        for (const PendingShaderImport& item : pending_shader_imports)
        {
            std::string logical = trim_string(item.logical);
            if (logical.empty())
            {
                shader_import_error = "every shader needs a logical name";
                return;
            }
            if (used_names.count(lowercase(logical)) > 0)
            {
                shader_import_error = "duplicate shader name: " + logical;
                return;
            }
            std::string source = normalized_path(item.source);
            if (existing_paths.count(source) > 0)
            {
                report += "skipped " + file_name(source) + ": already imported\n";
                ++skipped;
                continue;
            }
            std::string same_name = path_join(root, std::filesystem::path(source).filename().string());
            if (file_exists(same_name))
            {
                std::error_code size_error;
                auto source_size = std::filesystem::file_size(std::filesystem::path(source), size_error);
                auto target_size = std::filesystem::file_size(std::filesystem::path(same_name), size_error);
                if (!size_error && source_size == target_size)
                {
                    report += "skipped " + file_name(source) + ": already imported\n";
                    ++skipped;
                    continue;
                }
            }
            std::error_code relative_error;
            std::filesystem::path relative = std::filesystem::relative(std::filesystem::path(source), std::filesystem::path(root), relative_error);
            std::string relative_text = relative_error ? std::string() : relative.generic_string();
            bool inside_root = !relative_error && !relative.empty() && relative_text != ".." && relative_text.rfind("../", 0) != 0;
            std::string target = inside_root
                ? source
                : unique_path(root, std::filesystem::path(source).stem().string(), std::filesystem::path(source).extension().string());
            if (!inside_root)
            {
                std::filesystem::copy_file(source, target, std::filesystem::copy_options::overwrite_existing, code);
                if (code)
                {
                    report += "skipped " + file_name(source) + ": copy failed\n";
                    ++skipped;
                    code.clear();
                    continue;
                }
            }
            ShaderEntrySpec spec;
            spec.logical = logical;
            spec.path = manifest_relative_path(project.root(), target);
            spec.stage = item.stage;
            spec.profile = item.profile;
            spec.entry = item.entry.empty() ? "main" : item.entry;
            entries.push_back(spec);
            used_names.insert(lowercase(logical));
            report += "added " + logical + " (" + (item.stage == ShaderStage::Pixel ? "pixel" : "vertex") + ", " + spec.profile + ")\n";
            ++imported;
        }

        if (entries.empty())
        {
            shader_import_report = report.empty() ? "no shaders were imported" : report;
            shader_import_error = "nothing new was imported";
            return;
        }
        std::string error;
        if (!project.add_shader_entries(entries, error))
        {
            shader_import_report = report + "manifest save failed: " + error;
            shader_import_error = "could not update the project manifest";
            return;
        }
        ShaderLibrary next;
        if (!next.initialize(project.shader_config(), error))
        {
            shader_import_report = report + "shader rescan failed: " + error;
            shader_import_error = "could not rescan the shader library";
            return;
        }
        library = std::move(next);
        for (const ShaderEntrySpec& spec : entries)
        {
            compile_shader(spec.logical);
        }
        if (ps_name.empty() || !library.find(ps_name))
        {
            std::vector<std::string> pixels = library.pixel_shaders();
            if (!pixels.empty())
            {
                select_pixel(pixels.front());
            }
        }
        if (vs_name.empty() || !library.find(vs_name))
        {
            std::vector<std::string> vertices = library.vertex_shaders();
            if (!vertices.empty())
            {
                select_vertex(vertices.front());
            }
        }
        shader_import_report = report;
        status = "imported " + std::to_string(imported) + " shader" + (imported == 1 ? "" : "s");
        if (skipped > 0)
        {
            status += ", skipped " + std::to_string(skipped);
        }
        pending_shader_imports.clear();
        shader_import_error.clear();
        shader_import_destination.clear();
        shader_import_dialog_open = false;
        explorer_loaded = false;
        if (library_tab == 0)
        {
            refresh_explorer();
        }
    }

    void App::open_new_shader_dialog()
    {
        if (!project_loaded || project.is_scratch())
        {
            status = "New Shader requires a manifest-based project";
            return;
        }
        new_shader_dialog_open = true;
        new_shader_error.clear();
        std::snprintf(new_shader_name, sizeof(new_shader_name), "%s", "my_shader");
        std::snprintf(new_shader_entry, sizeof(new_shader_entry), "%s", "main");
        new_shader_macros[0] = 0;
        new_shader_stage = 0;
        new_shader_profile = project.manifest().pixel_profile.empty() ? graphics_api_default_pixel_profile(graphics_api)
                                                                      : project.manifest().pixel_profile;
    }

    void App::draw_new_shader_dialog()
    {
        if (!new_shader_dialog_open)
        {
            return;
        }
        if (!ImGui::IsPopupOpen("New Shader"))
        {
            ImGui::OpenPopup("New Shader");
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(560.0f, 0.0f), ImVec2(640.0f, FLT_MAX));
        if (ImGui::BeginPopupModal("New Shader", &new_shader_dialog_open, ImGuiWindowFlags_AlwaysAutoResize))
        {
            std::string root = project.manifest().shader_roots.empty() ? path_join(project.root(), "shaders")
                                                                       : project.resolve(project.manifest().shader_roots.front());
            ImGui::TextDisabled("Shader root: %s", root.c_str());
            ImGui::Spacing();
            ImGui::TextDisabled("Logical name");
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputText("##new_shader_name", new_shader_name, sizeof(new_shader_name));
            ImGui::TextDisabled("Stage");
            const char* stage_labels[] = { "Pixel", "Vertex" };
            ImGui::SetNextItemWidth(180.0f);
            if (ImGui::Combo("##new_shader_stage", &new_shader_stage, stage_labels, static_cast<int>(std::size(stage_labels))))
            {
                new_shader_profile = new_shader_stage == 0
                    ? (project.manifest().pixel_profile.empty() ? graphics_api_default_pixel_profile(graphics_api) : project.manifest().pixel_profile)
                    : (project.manifest().vertex_profile.empty() ? graphics_api_default_vertex_profile(graphics_api)
                                                                 : project.manifest().vertex_profile);
            }
            const std::vector<std::string>& profile_names = new_shader_stage == 0 ? graphics_api_pixel_profiles(graphics_api)
                                                                                  : graphics_api_vertex_profiles(graphics_api);
            int profile_index = 0;
            bool profile_found = false;
            for (int index = 0; index < static_cast<int>(profile_names.size()); ++index)
            {
                if (new_shader_profile == profile_names[index])
                {
                    profile_index = index;
                    profile_found = true;
                }
            }
            if (!profile_found && !profile_names.empty())
            {
                new_shader_profile = profile_names.front();
            }
            std::vector<const char*> profile_items;
            profile_items.reserve(profile_names.size());
            for (const std::string& profile_name : profile_names)
            {
                profile_items.push_back(profile_name.c_str());
            }
            ImGui::TextDisabled("Profile");
            ImGui::SetNextItemWidth(180.0f);
            if (!profile_items.empty()
                && ImGui::Combo("##new_shader_profile", &profile_index, profile_items.data(), static_cast<int>(profile_items.size())))
            {
                new_shader_profile = profile_names[profile_index];
            }
            ImGui::TextDisabled("Entry point");
            ImGui::SetNextItemWidth(180.0f);
            ImGui::InputText("##new_shader_entry", new_shader_entry, sizeof(new_shader_entry));
            ImGui::TextDisabled("Macros (NAME=VALUE per line, optional)");
            ImGui::InputTextMultiline(
                "##new_shader_macros", new_shader_macros, sizeof(new_shader_macros), ImVec2(-1.0f, 90.0f), ImGuiInputTextFlags_AllowTabInput);
            if (!new_shader_error.empty())
            {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.38f, 1.0f), "%s", new_shader_error.c_str());
            }
            ImGui::Spacing();
            if (ImGui::Button("Create Shader", ImVec2(130.0f, 0.0f)))
            {
                std::string error;
                ShaderStage stage = new_shader_stage == 0 ? ShaderStage::Pixel : ShaderStage::Vertex;
                if (create_new_shader(new_shader_name, stage, new_shader_profile, new_shader_entry, new_shader_macros, error))
                {
                    new_shader_dialog_open = false;
                    new_shader_error.clear();
                    ImGui::CloseCurrentPopup();
                }
                else
                {
                    new_shader_error = error;
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f)))
            {
                new_shader_dialog_open = false;
                new_shader_error.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    bool App::create_new_shader(
        const std::string& logical, ShaderStage stage, const std::string& profile, const std::string& entry, const std::string& macro_text,
        std::string& error)
    {
        if (!project_loaded || project.is_scratch())
        {
            error = "New Shader requires a manifest-based project";
            return false;
        }
        std::string name = trim_string(logical);
        std::string entry_point = trim_string(entry);
        if (!valid_shader_file_stem(name))
        {
            error = "the logical name must be a valid file name without path characters";
            return false;
        }
        if (!valid_identifier(entry_point))
        {
            error = "the entry point must be a valid HLSL identifier";
            return false;
        }
        std::string selected_profile = trim_string(profile);
        if (selected_profile.empty())
        {
            selected_profile = stage == ShaderStage::Pixel ? project.manifest().pixel_profile : project.manifest().vertex_profile;
        }
        if (selected_profile.empty())
        {
            selected_profile = stage == ShaderStage::Pixel ? "ps_3_0" : "vs_3_0";
        }
        if ((stage == ShaderStage::Pixel && selected_profile.rfind("ps_", 0) != 0)
            || (stage == ShaderStage::Vertex && selected_profile.rfind("vs_", 0) != 0))
        {
            error = "the profile does not match the selected stage";
            return false;
        }
        for (const std::string& existing : library.all_shaders())
        {
            if (lowercase(existing) == lowercase(name))
            {
                error = "a shader named \"" + name + "\" already exists";
                return false;
            }
        }
        for (const ShaderEntrySpec& existing : project.manifest().entries)
        {
            if (lowercase(existing.logical) == lowercase(name))
            {
                error = "a shader named \"" + name + "\" already exists";
                return false;
            }
        }
        std::string macros_error;
        std::map<std::string, std::string> macros = parse_macro_lines(macro_text, macros_error);
        if (!macros_error.empty())
        {
            error = macros_error;
            return false;
        }
        std::string root = project.manifest().shader_roots.empty() ? path_join(project.root(), "shaders")
                                                                   : project.resolve(project.manifest().shader_roots.front());
        std::error_code code;
        std::filesystem::create_directories(std::filesystem::path(root), code);
        if (code)
        {
            error = "could not create the shader root: " + root;
            return false;
        }
        std::string path = path_join(root, name + ".hlsl");
        if (file_exists(path))
        {
            error = "the shader file already exists: " + path;
            return false;
        }
        std::string source = stage == ShaderStage::Vertex ? starter_vertex_shader(entry_point) : starter_pixel_shader(entry_point);
        if (!write_text_file(path, source, error))
        {
            return false;
        }
        ShaderEntrySpec spec;
        spec.logical = name;
        spec.path = manifest_relative_path(project.root(), path);
        spec.stage = stage;
        spec.profile = selected_profile;
        spec.entry = entry_point;
        spec.macros = macros;
        std::vector<ShaderEntrySpec> entries;
        entries.push_back(std::move(spec));
        if (!project.add_shader_entries(entries, error))
        {
            return false;
        }
        ShaderLibrary next;
        if (!next.initialize(project.shader_config(), error))
        {
            error = "could not rescan the shader library: " + error;
            return false;
        }
        library = std::move(next);
        if (stage == ShaderStage::Pixel)
        {
            if (ps_name == name)
            {
                compile_shader(name);
            }
            else
            {
                select_pixel(name);
            }
        }
        else
        {
            if (vs_name == name)
            {
                compile_shader(name);
            }
            else
            {
                select_vertex(name);
            }
        }
        const ShaderEntry* created = library.find(name);
        if (created && !created->error.empty())
        {
            status = "created " + name + " with compile errors";
        }
        else
        {
            status = "created shader " + name;
        }
        explorer_loaded = false;
        if (library_tab == 0)
        {
            refresh_explorer();
        }
        state_dirty = true;
        return true;
    }

    void App::ensure_edits(const std::string& name)
    {
        if (name.empty())
        {
            return;
        }
        if (library.find(name) == nullptr)
        {
            return;
        }
        ps_edits.emplace(name, StageEdit{});
        vs_edits.emplace(name, StageEdit{});
    }

    void App::ensure_sampler_defaults(const std::string& name)
    {
        ShaderEntry* entry = library.find(name);
        if (!entry)
        {
            return;
        }
        auto& choices = sampler_choices[name];
        for (const SamplerInfo& sampler : entry->samplers)
        {
            auto it = choices.find(sampler.index);
            if (it == choices.end() || it->second.empty())
            {
                choices[sampler.index] = textures.default_for_sampler(name, sampler.index, sampler.name);
                continue;
            }
            if (textures.get(it->second) != nullptr)
            {
                continue;
            }
            if (it->second.rfind("file:", 0) == 0 && renderer.device() != nullptr)
            {
                std::string load_error;
                textures.load_image(renderer.device(), it->second.substr(5), load_error);
                if (textures.get(it->second) != nullptr)
                {
                    continue;
                }
            }
            choices[sampler.index] = textures.default_for_sampler(name, sampler.index, sampler.name);
        }
    }

    void App::compile_shader(const std::string& name)
    {
        if (name.empty())
        {
            return;
        }
        ShaderEntry* entry = library.find(name);
        if (!entry)
        {
            compile_error = "shader not found: " + name;
            return;
        }

        std::string error;
        bool ok = library.compile(name, renderer.device(), error);
        last_compile_name = name;
        last_compile_ms = entry->compile_ms;

        if (ok)
        {
            ensure_edits(name);
            ensure_sampler_defaults(name);
            status = "compiled " + name + " (" + format_float(static_cast<float>(entry->compile_ms)) + " ms)";
        }
        else
        {
            status = "compile failed: " + name;
        }
        compile_error = shader_error_text();
        sync_editor_diagnostics();
    }

    void App::compile_active()
    {
        if (!ps_name.empty())
        {
            compile_shader(ps_name);
        }
        if (!vs_name.empty())
        {
            compile_shader(vs_name);
        }
        compile_error = shader_error_text();
        sync_editor_diagnostics();
    }

    void App::compile_shaders(const std::vector<std::string>& names)
    {
        if (names.empty())
        {
            return;
        }
        int compiled = 0;
        int failed = 0;
        for (const std::string& name : names)
        {
            const ShaderEntry* entry = library.find(name);
            if (!entry)
            {
                ++failed;
                continue;
            }
            compile_shader(name);
            if (entry->compiled)
            {
                ++compiled;
            }
            else
            {
                ++failed;
            }
        }
        if (names.size() > 1)
        {
            status = "compiled " + std::to_string(compiled) + " of " + std::to_string(names.size()) + " shader(s)";
            if (failed > 0)
            {
                status += ", " + std::to_string(failed) + " failed";
            }
        }
        compile_error = shader_error_text();
        sync_editor_diagnostics();
    }

    std::string App::shader_error_text()
    {
        std::string result;
        for (const std::string& name : { ps_name, vs_name })
        {
            if (name.empty())
            {
                continue;
            }
            const ShaderEntry* entry = library.find(name);
            if (!entry)
            {
                result += name + ": shader not found\n";
                continue;
            }
            if (!entry->error.empty())
            {
                result += name + ":\n" + entry->error + "\n";
            }
        }
        return trim_string(result);
    }

    void App::reload_shaders()
    {
        library.rescan();
        shader_selections.erase(
            std::remove_if(
                shader_selections.begin(), shader_selections.end(), [this](const std::string& name) { return library.find(name) == nullptr; }),
            shader_selections.end());
        if (library.find(shader_selection_anchor) == nullptr)
        {
            shader_selection_anchor.clear();
        }
        compile_active();
        explorer_loaded = false;
        if (library_tab == 0)
        {
            refresh_explorer();
        }
        status = "recompiled active shaders";
    }

    void App::refresh_shader_library()
    {
        std::string error;
        ShaderLibrary next;
        if (!next.initialize(project.shader_config(), error))
        {
            status = error;
            return;
        }
        library = std::move(next);
        shader_selections.clear();
        shader_selection_anchor.clear();
        if (!library.find(ps_name))
        {
            std::vector<std::string> pixels = library.pixel_shaders();
            ps_name = pixels.empty() ? std::string() : pixels.front();
        }
        if (!library.find(vs_name))
        {
            std::vector<std::string> vertices = library.vertex_shaders();
            vs_name = vertices.empty() ? std::string() : vertices.front();
        }
        preset_id.clear();
        compile_active();
        explorer_loaded = false;
        if (library_tab == 0)
        {
            refresh_explorer();
        }
    }

    void App::set_graphics_api(GraphicsApi api)
    {
        if (!project.is_open())
        {
            graphics_api = api;
            if (api != GraphicsApi::D3d11)
            {
                d3d11_preview.destroy();
                d3d12_preview.destroy();
            }
            return;
        }
        std::string error;
        if (!project.set_target_api(graphics_api_name(api), error))
        {
            status = "could not change target: " + error;
            return;
        }
        graphics_api = api;
        if (api != GraphicsApi::D3d11)
        {
            d3d11_preview.destroy();
        }
        refresh_shader_library();
        status = std::string("target ") + graphics_api_label(api);
    }

    void App::set_dx9_compatibility(bool enabled)
    {
        if (!project.is_open())
        {
            return;
        }
        std::string error;
        if (!project.set_dx9_compatibility(enabled, error))
        {
            status = "could not change compatibility mode: " + error;
            return;
        }
        refresh_shader_library();
        status = enabled ? "DX9 compatibility enabled" : "DX9 compatibility disabled";
    }

    void App::set_compile_options(const ShaderCompileOptions& compile_options)
    {
        if (!project.is_open())
        {
            return;
        }
        std::string error;
        if (!project.set_compile_options(compile_options, error))
        {
            status = "could not save compile options: " + error;
            return;
        }
        refresh_shader_library();
        status = "compile options updated";
    }

    void App::select_pixel(const std::string& name)
    {
        if (name.empty())
        {
            return;
        }
        if (name == ps_name)
        {
            return;
        }
        ps_name = name;
        preset_id.clear();
        ensure_edits(name);
        ensure_sampler_defaults(name);
        compile_shader(name);
        mark_mesh_dirty();
    }

    void App::select_vertex(const std::string& name)
    {
        if (name.empty())
        {
            return;
        }
        if (name == vs_name)
        {
            return;
        }
        vs_name = name;
        preset_id.clear();
        ensure_edits(name);
        ensure_sampler_defaults(name);
        compile_shader(name);
        state_dirty = true;
    }

    void App::set_surface(SurfaceType type)
    {
        surface = type;
        if (type == SurfaceType::Sky || type == SurfaceType::SkyDome)
        {
            surface_params.auto_model_translation = true;
        }
        mark_mesh_dirty();
    }

    void App::apply_preset(const Preset& preset)
    {
        if (!preset.pixel.empty() && !library.find(preset.pixel))
        {
            status = "preset unavailable: " + preset.pixel + " is not in the project";
            return;
        }
        if (!preset.vertex.empty() && !library.find(preset.vertex))
        {
            status = "preset unavailable: " + preset.vertex + " is not in the project";
            return;
        }

        preset_id = preset.id;

        surface = preset.surface;
        surface_params = preset.surface_params;
        camera = preset.camera;
        render_state = preset.render_state;
        animations = preset.animations;
        sync_sky_radius = false;

        if (!preset.pixel.empty())
        {
            StageEdit edit;
            for (const auto& [index, value] : preset.pixel_registers)
            {
                if (index >= 0 && index < 224)
                {
                    edit.base[index] = value;
                }
            }
            ps_edits[preset.pixel] = edit;
            sampler_choices[preset.pixel].clear();
            for (const auto& [index, id] : preset.samplers)
            {
                sampler_choices[preset.pixel][index] = id;
            }
            sampler_states[preset.pixel].clear();
            for (const auto& [index, state] : preset.sampler_states)
            {
                if (index >= 0 && index < 16)
                {
                    sampler_states[preset.pixel][index] = state;
                }
            }
            ps_int_registers[preset.pixel].clear();
            for (const auto& [index, values] : preset.pixel_int_registers)
            {
                if (index >= 0 && index < 16)
                {
                    ps_int_registers[preset.pixel][index] = values;
                }
            }
            ps_bool_registers[preset.pixel].clear();
            for (const auto& [index, values] : preset.pixel_bool_registers)
            {
                if (index >= 0 && index < 16)
                {
                    ps_bool_registers[preset.pixel][index] = values;
                }
            }
        }

        if (!preset.vertex.empty())
        {
            StageEdit edit;
            for (const auto& [index, value] : preset.vertex_registers)
            {
                if (index >= 0 && index < 256)
                {
                    edit.base[index] = value;
                }
            }
            vs_edits[preset.vertex] = edit;
            vs_int_registers[preset.vertex].clear();
            for (const auto& [index, values] : preset.vertex_int_registers)
            {
                if (index >= 0 && index < 16)
                {
                    vs_int_registers[preset.vertex][index] = values;
                }
            }
            vs_bool_registers[preset.vertex].clear();
            for (const auto& [index, values] : preset.vertex_bool_registers)
            {
                if (index >= 0 && index < 16)
                {
                    vs_bool_registers[preset.vertex][index] = values;
                }
            }
        }

        vertex_sampler_choices.clear();
        for (const auto& [index, id] : preset.vertex_samplers)
        {
            if (index >= 0 && index < 4 && !id.empty())
            {
                vertex_sampler_choices[index] = id;
            }
        }
        vertex_sampler_states.clear();
        for (const auto& [index, state] : preset.vertex_sampler_states)
        {
            if (index >= 0 && index < 4)
            {
                vertex_sampler_states[index] = state;
            }
        }

        ensure_edits(ps_name);
        ensure_edits(vs_name);
        ensure_sampler_defaults(ps_name);
        ensure_sampler_defaults(vs_name);
        mark_mesh_dirty();
        compile_active();
        if (!ps_name.empty())
        {
            last_compile_name = ps_name;
        }
        status = "preset " + preset.id;
    }

    bool App::apply_preset_by_id(const std::string& id)
    {
        const Preset* preset = scenarios.find(id);
        if (!preset)
        {
            return false;
        }
        if (!preset->pixel.empty() && !library.find(preset->pixel))
        {
            status = "preset unavailable: " + preset->pixel + " is not in the shader folder";
            return false;
        }
        if (!preset->vertex.empty() && !library.find(preset->vertex))
        {
            status = "preset unavailable: " + preset->vertex + " is not in the shader folder";
            return false;
        }
        apply_preset(*preset);
        return true;
    }
} // namespace psl