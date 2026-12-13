#include "app_internal.h"
#include "data/json.h"
#include "imgui.h"
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace psl
{
    using namespace app_detail;

    bool App::initialize(HWND window_handle, const AppOptions& startup_options, std::string& error)
    {
        window = window_handle;
        options = startup_options;
        capture_mode = options.capture;
        start_time = std::chrono::steady_clock::now();

        RECT client{};
        GetClientRect(window, &client);
        int client_width = std::max<int>(1, client.right - client.left);
        int client_height = std::max<int>(1, client.bottom - client.top);

        scene_width = std::max(options.width, 16);
        scene_height = std::max(options.height, 16);
        pending_scene_width = scene_width;
        pending_scene_height = scene_height;

        if (!renderer.create(window, client_width, client_height, scene_width, scene_height, error))
        {
            return false;
        }
        if (!textures.initialize(renderer.device(), error))
        {
            return false;
        }
        texture_generation_ms = textures.generation_ms();

        if (!capture_mode)
        {
            load_brand_asset();
            initialize_ui();
        }

        load_recent_projects();
        refresh_templates();

        std::string target = options.project_path;
        if (target.empty() && !options.shaders_directory.empty())
        {
            error = "--shaders no longer opens a project. Pass a project path, or use --verify/--list with --shaders.";
            return false;
        }
        if (target.empty() && capture_mode)
        {
            if (!templates.empty())
            {
                target = templates.front().path;
                status = "no project given, using template " + templates.front().name;
            }
            else
            {
                error = "capture requires a project path";
                return false;
            }
        }
        if (target.empty() && (!options.preset.empty() || !options.pixel.empty() || !options.vertex.empty()))
        {
            if (!templates.empty())
            {
                target = templates.front().path;
            }
            else
            {
                error = "no project path was provided and no template project was found";
                return false;
            }
        }

        if (!target.empty())
        {
            if (!open_project(target, error))
            {
                return false;
            }
        }
        else
        {
            show_start_screen = true;
            project_loaded = false;
            status = templates.empty() ? "no template projects found" : "open a project to begin";
        }

        const bool camera_override_requested = options.camera_eye_set || options.camera_yaw_set || options.camera_pitch_set;
        if (camera_override_requested || options.camera_near_set || options.camera_far_set)
        {
            if (options.camera_eye_set)
            {
                camera.target = options.camera_eye;
                camera.distance = 0.0f;
            }
            if (options.camera_yaw_set)
            {
                camera.yaw_degrees = options.camera_yaw;
            }
            if (options.camera_pitch_set)
            {
                camera.pitch_degrees = options.camera_pitch;
            }
            if (options.camera_near_set)
            {
                camera.near_plane = options.camera_near;
            }
            if (options.camera_far_set)
            {
                camera.far_plane = options.camera_far;
            }
            camera.update();
            camera_override = camera_override_requested;
        }

        if (capture_mode && project_loaded)
        {
            scene_width = std::max(options.width, 16);
            scene_height = std::max(options.height, 16);
            pending_scene_width = scene_width;
            pending_scene_height = scene_height;
            playing = false;
            play_time = options.capture_time;

            const ShaderEntry* pixel = library.find(ps_name);
            const ShaderEntry* vertex = library.find(vs_name);
            if (!pixel || !pixel->compiled)
            {
                error = "pixel shader is not available: " + ps_name;
                return false;
            }
            if (surface != SurfaceType::Screen && (!vertex || !vertex->compiled))
            {
                error = "vertex shader is not available: " + vs_name;
                return false;
            }
            renderer.set_scene_size(scene_width, scene_height, error);
        }

        if (project_loaded)
        {
            status = "project " + project.name() + ": " + std::to_string(library.compiled_count()) + " compiled, "
                + std::to_string(library.error_count()) + " errors";
            if (!compile_error.empty())
            {
                status = "compile errors present";
            }
        }

        last_ui_time = 0.0;
        initialized = true;
        return true;
    }

    void App::load_brand_asset()
    {
        std::string path = brand_asset_path("full.png");
        if (path.empty())
        {
            return;
        }
        std::string error;
        if (!brand_textures.load_image(renderer.device(), path, error))
        {
            return;
        }
        const TextureInfo& info = brand_textures.items().back();
        brand_logo = info.texture;
        brand_logo_width = info.width;
        brand_logo_height = info.height;
    }

    void App::update_window_title()
    {
        if (!window)
        {
            return;
        }
        std::string title = project_loaded ? "PixShade Labs - " + project.name() : "PixShade Labs";
        if (project_loaded && has_unsaved_changes())
        {
            title += " *";
        }
        if (title != window_title)
        {
            window_title = title;
            SetWindowTextW(window, utf8_to_widen(title).c_str());
        }
    }

    std::string App::config_path() const
    {
        char* appdata = nullptr;
        std::size_t length = 0;
        _dupenv_s(&appdata, &length, "APPDATA");
        std::string result = path_join(exe_directory(), "psl.ini");
        if (appdata && *appdata)
        {
            result = path_join(path_join(appdata, "PSL"), "psl.ini");
        }
        std::free(appdata);
        return result;
    }

    std::string App::templates_directory() const
    {
        namespace fs = std::filesystem;
        std::vector<std::string> candidates;
        candidates.push_back(path_join(current_directory(), "examples"));
        fs::path exe = fs::path(exe_directory());
        candidates.push_back((exe / ".." / ".." / ".." / "examples").lexically_normal().string());
        candidates.push_back((exe / "examples").lexically_normal().string());
        for (const std::string& candidate : candidates)
        {
            if (directory_exists(candidate))
            {
                return normalized_path(candidate);
            }
        }
        return {};
    }

    void App::refresh_templates()
    {
        templates.clear();
        std::string directory = templates_directory();
        if (directory.empty())
        {
            return;
        }

        namespace fs = std::filesystem;
        std::error_code code;
        for (const fs::directory_entry& entry : fs::directory_iterator(directory, code))
        {
            if (code || !entry.is_directory())
            {
                continue;
            }
            std::string manifest;
            if (!Project::find_manifest_in(entry.path().string(), manifest))
            {
                continue;
            }
            std::string name = entry.path().filename().string();
            Json document;
            std::string parse_error;
            if (Json::load_file(manifest, document, parse_error))
            {
                name = document.get_string("name", name);
            }
            templates.push_back({ name, normalized_path(entry.path().string()) });
        }
        std::sort(templates.begin(), templates.end(), [](const TemplateInfo& a, const TemplateInfo& b) { return a.name < b.name; });
    }

    void App::shutdown()
    {
        if (!capture_mode && initialized && project_loaded && !skip_save_on_shutdown && has_unsaved_changes())
        {
            std::string error;
            if (!save_project(error))
            {
                status = error;
            }
        }
        scripts.shutdown();
        editor.clear();
        project_loaded = false;
        project.close();
        scenarios.clear();
        shutdown_ui();
        textures = TextureLibrary();
        d3d11_preview.destroy();
        d3d12_preview.destroy();
        renderer.destroy();
    }

    void App::initialize_ui()
    {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

        ImGuiStyle& style = ImGui::GetStyle();
        ImGui::StyleColorsDark();
        style.WindowRounding = 0.0f;
        style.FrameRounding = 4.0f;
        style.GrabRounding = 3.0f;
        style.WindowBorderSize = 1.0f;
        style.ChildBorderSize = 1.0f;
        style.DockingSeparatorSize = 10.0f;
        style.Colors[ImGuiCol_Border] = ImVec4(0.43f, 0.43f, 0.50f, 0.50f);
        style.Colors[ImGuiCol_ResizeGrip] = ImVec4(1.0f, 1.0f, 1.0f, 22.0f / 255.0f);
        style.Colors[ImGuiCol_ResizeGripHovered] = ImVec4(90.0f / 255.0f, 140.0f / 255.0f, 205.0f / 255.0f, 140.0f / 255.0f);
        style.Colors[ImGuiCol_ResizeGripActive] = ImVec4(100.0f / 255.0f, 160.0f / 255.0f, 255.0f / 255.0f, 190.0f / 255.0f);

        UINT dpi = 96;
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (user32)
        {
            using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
            auto get_dpi = reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(user32, "GetDpiForWindow"));
            if (get_dpi)
            {
                dpi = get_dpi(window);
            }
        }
        float scale = std::max(1.0f, static_cast<float>(dpi) / 96.0f);
        if (scale > 1.0f)
        {
            style.ScaleAllSizes(scale);
        }

        ImFont* font = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16.0f * scale);
        if (!font)
        {
            io.Fonts->AddFontDefault();
        }
        title_font = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuiz.ttf", 44.0f * scale);
        if (!title_font)
        {
            title_font = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 44.0f * scale);
        }
        ImGui_ImplWin32_Init(window);
        ImGui_ImplDX9_Init(renderer.device());
        ui_initialized = true;
    }

    void App::shutdown_ui()
    {
        if (!ui_initialized)
        {
            return;
        }
        shutdown_workflow_ui();
        ImGui_ImplDX9_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        ui_initialized = false;
    }

    void App::begin_ui_frame()
    {
        if (!ui_initialized)
        {
            return;
        }
        if (layout_load_pending)
        {
            if (!layout_path.empty())
            {
                ImGui::LoadIniSettingsFromDisk(layout_path.c_str());
            }
            layout_load_pending = false;
        }
        ImGui_ImplDX9_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
    }

    void App::end_ui_frame()
    {
        if (!ui_initialized)
        {
            return;
        }
        ImGui::Render();
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
    }

    void App::on_window_resize(int width, int height)
    {
        if (ui_initialized)
        {
            ImGui_ImplDX9_InvalidateDeviceObjects();
        }

        std::string error;
        const std::uint64_t reset_before = renderer.reset_count();
        bool resized = renderer.on_window_resize(width, height, error);
        if (!resized)
        {
            status = error;
        }
        else if (renderer.reset_count() != reset_before)
        {
            reload_after_reset();
        }
        if (ui_initialized)
        {
            ImGui_ImplDX9_CreateDeviceObjects();
        }
    }

    void App::reload_after_reset()
    {
        d3d11_preview.destroy();
        d3d12_preview.destroy();
        std::string error;
        textures.reload(renderer.device(), error);
        if (ui_initialized)
        {
            load_brand_asset();
        }
        compile_active();
    }

    void App::set_frame_rate(bool vsync_enabled, int limit)
    {
        limit = std::clamp(limit, 0, 1000);
        if (vsync == vsync_enabled && frame_rate_limit == limit)
        {
            return;
        }
        vsync = vsync_enabled;
        frame_rate_limit = limit;
        frame_rate_pending = true;
        state_dirty = true;
        if (vsync_enabled)
        {
            status = "frame rate: vsync";
        }
        else if (limit > 0)
        {
            status = "frame rate: " + std::to_string(limit) + " fps";
        }
        else
        {
            status = "frame rate: unlimited";
        }
    }

    void App::save_layout()
    {
        if (!ui_initialized || layout_path.empty())
        {
            return;
        }
        std::error_code code;
        std::filesystem::create_directories(std::filesystem::path(layout_path).parent_path(), code);
        ImGui::SaveIniSettingsToDisk(layout_path.c_str());
    }
} // namespace psl