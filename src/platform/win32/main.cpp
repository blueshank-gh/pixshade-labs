#include "app/app.h"
#include "app/verify.h"
#include "data/util.h"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "render/shader.h"
#include "render/textures.h"
#include "resources.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mmsystem.h>
#include <shellapi.h>
#include <sstream>
#include <string>
#include <vector>
#include <wincodec.h>
#include <windows.h>
#include <wrl/client.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

#ifndef DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
#    define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((DPI_AWARENESS_CONTEXT) - 4)
#endif

#ifndef PSL_VERSION
#    define PSL_VERSION "dev"
#endif

namespace
{
    psl::App* g_app = nullptr;

    struct CommandLine
    {
        psl::AppOptions options;
        bool verify = false;
        bool list = false;
        bool reload_test = false;
        std::string export_dir;
        std::string export_format = "cso";
        std::string dump_noise;
        bool version = false;
        bool help = false;
        bool valid = true;
        std::string error;
    };

    void ensure_console()
    {
        HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD type = output ? GetFileType(output) : FILE_TYPE_UNKNOWN;
        if (type != FILE_TYPE_UNKNOWN)
        {
            return;
        }

        if (!AttachConsole(ATTACH_PARENT_PROCESS))
        {
            AllocConsole();
        }
        FILE* stream = nullptr;
        freopen_s(&stream, "CONOUT$", "w", stdout);
        freopen_s(&stream, "CONOUT$", "w", stderr);
        freopen_s(&stream, "CONIN$", "r", stdin);
    }

    void print_usage()
    {
        std::printf(
            "PixShade Labs (psl)\n"
            "\n"
            "Usage:\n"
            "  psl [project] [options]\n"
            "\n"
            "Project:\n"
            "  <project>            project directory or psl.project.json\n"
            "  --project <path>     project directory or manifest (alias for the positional path)\n"
            "\n"
            "Options:\n"
            "  --preset <id>        apply a scenario from the project\n"
            "  --ps <name>          pixel shader logical name\n"
            "  --vs <name>          vertex shader logical name\n"
            "  --surface <type>     terrain, object, sky, skydome, screen\n"
            "  --width <px>         scene render width (default 1280)\n"
            "  --height <px>        scene render height (default 720)\n"
            "  --capture[=<png>]    render one scene to a PNG and exit\n"
            "  --frames <n>         frames to render before capture (default 2)\n"
            "  --time <seconds>     animation time for capture (default 1.0)\n"
            "  --eye <x,y,z>        camera eye position for capture\n"
            "  --yaw <degrees>      camera yaw for capture\n"
            "  --pitch <degrees>    camera pitch for capture\n"
            "  --near <units>       camera near plane for capture\n"
            "  --far <units>        camera far plane for capture\n"
            "  --hidden             do not show the window\n"
            "  --workflow           preview the project scene and shader graphs\n"
            "  --state <file>       override the project state file\n"
            "  --shaders <dir>      legacy shader directory for verify/list/reload-test\n"
            "  --verify             verify shaders, scenarios, graphs, and materials, then exit\n"
            "  --list               list discovered shaders and exit\n"
            "  --export <dir>       export every shader to a directory and exit\n"
            "  --export-format <f>  export format: cso, vcs, or asm (default cso)\n"
            "  --reload-test        exercise shader polling, recompilation, and nested includes\n"
            "  --dump-noise <png>   write the procedural cloud noise and exit\n"
            "  --run-seconds <n>    close the interactive app after n seconds\n"
            "  --version            print the version and exit\n"
            "  --help               show this text\n"
            "\n"
            "Scenarios are defined by the opened project (scenarios/*.json).\n"
            "\n"
            "Examples:\n"
            "  psl examples\\01_hello_sphere\n"
            "  psl \"D:\\work\\my-shader-project\" --preset default --capture=frame.png\n"
            "  psl examples\\01_hello_sphere --verify\n");
    }

    bool parse_int(const std::string& text, int& value)
    {
        try
        {
            value = std::stoi(text);
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    bool parse_float_list(const std::string& text, std::vector<float>& values, std::size_t expected)
    {
        values.clear();
        std::string normalized = text;
        for (char& character : normalized)
        {
            if (character == ',' || character == ';')
            {
                character = ' ';
            }
        }
        std::istringstream stream(normalized);
        float value = 0.0f;
        while (stream >> value)
        {
            values.push_back(value);
        }
        return values.size() == expected;
    }

    CommandLine parse_command_line()
    {
        CommandLine result;
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (!argv)
        {
            result.valid = false;
            result.error = "could not read the command line";
            return result;
        }

        std::vector<std::string> args;
        for (int i = 1; i < argc; ++i)
        {
            args.push_back(psl::widen_to_utf8(argv[i]));
        }
        LocalFree(argv);

        for (size_t i = 0; i < args.size(); ++i)
        {
            std::string argument = args[i];
            std::string value;
            bool has_value = false;
            size_t equals = argument.find('=');
            if (equals != std::string::npos)
            {
                value = argument.substr(equals + 1);
                argument = argument.substr(0, equals);
                has_value = true;
            }

            auto need_value = [&](std::string& target) {
                if (has_value)
                {
                    target = value;
                    return true;
                }
                if (i + 1 < args.size() && args[i + 1].rfind("--", 0) != 0)
                {
                    target = args[++i];
                    return true;
                }
                return false;
            };

            if (argument == "--help" || argument == "-h")
            {
                result.help = true;
            }
            else if (argument == "--version")
            {
                result.version = true;
            }
            else if (argument == "--verify")
            {
                result.verify = true;
            }
            else if (argument == "--list")
            {
                result.list = true;
            }
            else if (argument == "--export")
            {
                if (!need_value(result.export_dir) || result.export_dir.empty())
                {
                    result.valid = false;
                    result.error = "--export requires a directory";
                }
            }
            else if (argument == "--export-format")
            {
                if (!need_value(result.export_format) || result.export_format.empty())
                {
                    result.valid = false;
                    result.error = "--export-format requires cso, vcs, or asm";
                }
            }
            else if (argument == "--reload-test")
            {
                result.reload_test = true;
            }
            else if (argument == "--workflow")
            {
                result.options.workflow = true;
            }
            else if (argument == "--dump-noise")
            {
                if (!need_value(result.dump_noise))
                {
                    result.valid = false;
                    result.error = "--dump-noise requires a png path";
                }
            }
            else if (argument == "--hidden")
            {
                result.options.hidden = true;
            }
            else if (argument == "--capture")
            {
                result.options.capture = true;
                result.options.capture_path = has_value ? value : std::string();
            }
            else if (argument == "--shaders")
            {
                if (!need_value(result.options.shaders_directory))
                {
                    result.valid = false;
                    result.error = "--shaders requires a directory";
                }
            }
            else if (argument == "--project")
            {
                if (!result.options.project_path.empty())
                {
                    result.valid = false;
                    result.error = "multiple project paths were provided";
                }
                else if (!need_value(result.options.project_path) || result.options.project_path.empty())
                {
                    result.valid = false;
                    result.error = "--project requires a path";
                }
            }
            else if (argument == "--state")
            {
                if (!need_value(result.options.state_path))
                {
                    result.valid = false;
                    result.error = "--state requires a file path";
                }
            }
            else if (argument == "--preset")
            {
                if (!need_value(result.options.preset) || result.options.preset.empty())
                {
                    result.valid = false;
                    result.error = "--preset requires a value";
                }
            }
            else if (argument == "--ps")
            {
                if (!need_value(result.options.pixel) || result.options.pixel.empty())
                {
                    result.valid = false;
                    result.error = "--ps requires a shader name";
                }
            }
            else if (argument == "--vs")
            {
                if (!need_value(result.options.vertex) || result.options.vertex.empty())
                {
                    result.valid = false;
                    result.error = "--vs requires a shader name";
                }
            }
            else if (argument == "--surface")
            {
                if (!need_value(result.options.surface) || result.options.surface.empty())
                {
                    result.valid = false;
                    result.error = "--surface requires a surface name";
                }
            }
            else if (argument == "--width")
            {
                std::string text;
                if (!need_value(text) || !parse_int(text, result.options.width))
                {
                    result.valid = false;
                    result.error = "--width requires an integer";
                }
            }
            else if (argument == "--height")
            {
                std::string text;
                if (!need_value(text) || !parse_int(text, result.options.height))
                {
                    result.valid = false;
                    result.error = "--height requires an integer";
                }
            }
            else if (argument == "--frames")
            {
                std::string text;
                if (!need_value(text) || !parse_int(text, result.options.capture_frames))
                {
                    result.valid = false;
                    result.error = "--frames requires an integer";
                }
            }
            else if (argument == "--run-seconds")
            {
                std::string text;
                if (!need_value(text))
                {
                    result.valid = false;
                    result.error = "--run-seconds requires a number";
                }
                else
                {
                    try
                    {
                        result.options.run_seconds = std::stod(text);
                    }
                    catch (...)
                    {
                        result.valid = false;
                        result.error = "--run-seconds requires a number";
                    }
                }
            }
            else if (argument == "--time")
            {
                std::string text;
                if (!need_value(text))
                {
                    result.valid = false;
                    result.error = "--time requires a number";
                }
                else
                {
                    try
                    {
                        result.options.capture_time = std::stod(text);
                    }
                    catch (...)
                    {
                        result.valid = false;
                        result.error = "--time requires a number";
                    }
                }
            }
            else if (argument == "--eye")
            {
                std::vector<float> values;
                bool parsed = false;
                if (has_value)
                {
                    parsed = parse_float_list(value, values, 3);
                }
                else if (i + 1 < args.size())
                {
                    const std::string& first = args[i + 1];
                    if (first.find(',') != std::string::npos || first.find(';') != std::string::npos || first.find(' ') != std::string::npos)
                    {
                        parsed = parse_float_list(first, values, 3);
                        if (parsed)
                        {
                            ++i;
                        }
                    }
                    else
                    {
                        while (values.size() < 3 && i + 1 < args.size())
                        {
                            const std::string& next = args[i + 1];
                            if (next.rfind("--", 0) == 0)
                            {
                                break;
                            }
                            try
                            {
                                values.push_back(std::stof(next));
                            }
                            catch (...)
                            {
                                break;
                            }
                            ++i;
                        }
                        parsed = values.size() == 3;
                    }
                }
                if (!parsed)
                {
                    result.valid = false;
                    result.error = "--eye requires x,y,z";
                }
                else
                {
                    result.options.camera_eye = { values[0], values[1], values[2] };
                    result.options.camera_eye_set = true;
                }
            }
            else if (argument == "--yaw")
            {
                std::string text;
                if (!need_value(text))
                {
                    result.valid = false;
                    result.error = "--yaw requires a number";
                }
                else
                {
                    try
                    {
                        result.options.camera_yaw = std::stof(text);
                        result.options.camera_yaw_set = true;
                    }
                    catch (...)
                    {
                        result.valid = false;
                        result.error = "--yaw requires a number";
                    }
                }
            }
            else if (argument == "--pitch")
            {
                std::string text;
                if (!need_value(text))
                {
                    result.valid = false;
                    result.error = "--pitch requires a number";
                }
                else
                {
                    try
                    {
                        result.options.camera_pitch = std::stof(text);
                        result.options.camera_pitch_set = true;
                    }
                    catch (...)
                    {
                        result.valid = false;
                        result.error = "--pitch requires a number";
                    }
                }
            }
            else if (argument == "--near")
            {
                std::string text;
                if (!need_value(text))
                {
                    result.valid = false;
                    result.error = "--near requires a number";
                }
                else
                {
                    try
                    {
                        result.options.camera_near = std::stof(text);
                        result.options.camera_near_set = true;
                    }
                    catch (...)
                    {
                        result.valid = false;
                        result.error = "--near requires a number";
                    }
                }
            }
            else if (argument == "--far")
            {
                std::string text;
                if (!need_value(text))
                {
                    result.valid = false;
                    result.error = "--far requires a number";
                }
                else
                {
                    try
                    {
                        result.options.camera_far = std::stof(text);
                        result.options.camera_far_set = true;
                    }
                    catch (...)
                    {
                        result.valid = false;
                        result.error = "--far requires a number";
                    }
                }
            }
            else if (argument.rfind("--", 0) != 0 && argument.rfind("-", 0) != 0)
            {
                if (result.options.project_path.empty())
                {
                    result.options.project_path = args[i];
                }
                else
                {
                    result.valid = false;
                    result.error = "multiple project paths were provided";
                }
            }
            else
            {
                result.valid = false;
                result.error = "unknown argument: " + args[i];
            }
        }

        if (result.options.capture_frames < 1)
        {
            result.options.capture_frames = 1;
        }
        return result;
    }

    std::string resolve_shaders_directory(const psl::AppOptions& options)
    {
        if (!options.shaders_directory.empty())
        {
            return options.shaders_directory;
        }
        std::string directory = psl::find_shaders_directory(psl::current_directory());
        if (directory.empty())
        {
            directory = psl::find_shaders_directory(psl::exe_directory());
        }
        return directory;
    }

    psl::ShaderLibraryConfig legacy_source_config(const std::string& directory)
    {
        std::string root = psl::absolute_path(directory);
        psl::ShaderLibraryConfig config;
        config.roots = { root };
        config.include_roots = { root };
        std::string include = psl::path_join(root, "include");
        if (psl::directory_exists(include))
        {
            config.include_roots.push_back(include);
        }
        config.recursive_discovery = true;
        config.recursive_includes = true;
        config.discovery = {
            { "**/*_ps30.hlsl", psl::ShaderStage::Pixel, "ps_3_0", "main", {} },
            { "**/*_ps2x.hlsl", psl::ShaderStage::Pixel, "ps_2_b", "main", {} },
            { "**/*_vs30.hlsl", psl::ShaderStage::Vertex, "vs_3_0", "main", {} },
            { "**/*_vs2x.hlsl", psl::ShaderStage::Vertex, "vs_2_0", "main", {} },
        };
        return config;
    }

    std::string find_default_project()
    {
        namespace fs = std::filesystem;
        std::vector<std::string> directories;
        directories.push_back(psl::path_join(psl::current_directory(), "examples"));
        fs::path exe = fs::path(psl::exe_directory());
        directories.push_back((exe / ".." / ".." / ".." / "examples").lexically_normal().string());
        directories.push_back((exe / "examples").lexically_normal().string());

        for (const std::string& directory : directories)
        {
            if (!psl::directory_exists(directory))
            {
                continue;
            }
            std::error_code code;
            std::vector<std::string> candidates;
            for (const fs::directory_entry& entry : fs::directory_iterator(directory, code))
            {
                if (code || !entry.is_directory())
                {
                    continue;
                }
                candidates.push_back(entry.path().string());
            }
            std::sort(candidates.begin(), candidates.end());
            for (const std::string& candidate : candidates)
            {
                std::string manifest;
                if (psl::Project::find_manifest_in(candidate, manifest))
                {
                    return candidate;
                }
            }
        }
        return {};
    }

    bool initialize_library_for_options(
        const psl::AppOptions& options, psl::Project& project, psl::ShaderLibrary& library, std::string& label, std::string& error)
    {
        if (!options.project_path.empty())
        {
            if (!project.open(options.project_path, error))
            {
                return false;
            }
            label = "project " + project.name() + " (" + project.root() + ")";
            return library.initialize(project.shader_config(), error);
        }

        std::string directory = options.shaders_directory;
        if (directory.empty())
        {
            std::string default_project = find_default_project();
            if (!default_project.empty())
            {
                if (!project.open(default_project, error))
                {
                    return false;
                }
                label = "project " + project.name() + " (" + project.root() + ")";
                return library.initialize(project.shader_config(), error);
            }
            directory = resolve_shaders_directory(options);
        }

        if (directory.empty())
        {
            error = "could not locate a shader directory. Pass a project path";
            return false;
        }
        label = "shaders " + psl::absolute_path(directory);
        return library.initialize(legacy_source_config(directory), error);
    }

    int run_verify(const psl::AppOptions& options, bool list_only)
    {
        psl::Project project;
        psl::ShaderLibrary library;
        std::string label;
        std::string error;
        if (!initialize_library_for_options(options, project, library, label, error))
        {
            std::printf("%s\n", error.c_str());
            return 1;
        }
        return psl::run_verification(options, project, library, label, list_only);
    }

    const char* export_extension(psl::ShaderExportFormat format)
    {
        switch (format)
        {
            case psl::ShaderExportFormat::Vcs:
                return ".vcs";
            case psl::ShaderExportFormat::Asm:
                return ".asm";
            default:
                return ".cso";
        }
    }

    int run_export(const psl::AppOptions& options, const std::string& directory, const std::string& format_text)
    {
        psl::ShaderExportFormat format;
        if (format_text == "cso")
        {
            format = psl::ShaderExportFormat::Cso;
        }
        else if (format_text == "vcs")
        {
            format = psl::ShaderExportFormat::Vcs;
        }
        else if (format_text == "asm")
        {
            format = psl::ShaderExportFormat::Asm;
        }
        else
        {
            std::printf("unknown export format: %s\n", format_text.c_str());
            return 2;
        }

        psl::Project project;
        psl::ShaderLibrary library;
        std::string label;
        std::string error;
        if (!initialize_library_for_options(options, project, library, label, error))
        {
            std::printf("%s\n", error.c_str());
            return 1;
        }

        std::error_code code;
        std::filesystem::create_directories(directory, code);
        if (code)
        {
            std::printf("could not create %s: %s\n", directory.c_str(), code.message().c_str());
            return 1;
        }

        std::vector<std::string> names = library.all_shaders();
        std::sort(names.begin(), names.end());
        int exported = 0;
        int failed = 0;
        for (const std::string& name : names)
        {
            const std::string path = psl::path_join(directory, name + export_extension(format));
            if (library.export_compiled(name, format, path, error))
            {
                ++exported;
                std::printf("exported %s\n", path.c_str());
            }
            else
            {
                ++failed;
                std::printf("failed %s: %s\n", name.c_str(), error.c_str());
            }
        }
        std::printf("exported %d of %d shader(s) to %s\n", exported, exported + failed, psl::absolute_path(directory).c_str());
        return failed == 0 ? 0 : 1;
    }

    int run_reload_test(const psl::AppOptions& options)
    {
        psl::Project project;
        psl::ShaderLibrary library;
        std::string label;
        std::string error;
        if (!initialize_library_for_options(options, project, library, label, error))
        {
            std::printf("%s\n", error.c_str());
            return 1;
        }

        namespace fs = std::filesystem;
        std::error_code code;
        fs::path root = fs::temp_directory_path(code) / "psl-reload-test";
        fs::remove_all(root, code);
        fs::create_directories(root, code);

        const psl::ShaderLibraryConfig& source_config = library.config();
        if (source_config.roots.empty())
        {
            std::printf("reload test has no shader root\n");
            return 1;
        }
        if (source_config.discovery.empty())
        {
            std::printf("reload test needs project discovery rules\n");
            return 1;
        }

        fs::path copied = root / "shaders";
        fs::copy(fs::path(source_config.roots.front()), copied, fs::copy_options::recursive | fs::copy_options::overwrite_existing, code);
        if (code)
        {
            std::printf("could not copy shaders: %s\n", code.message().c_str());
            return 1;
        }

        psl::ShaderLibraryConfig test_config = source_config;
        test_config.roots = { copied.string() };
        test_config.include_roots.clear();
        for (const std::string& include_root : source_config.include_roots)
        {
            std::error_code relative_error;
            fs::path relative = fs::relative(fs::path(include_root), fs::path(source_config.roots.front()), relative_error);
            std::string text = relative.generic_string();
            if (!relative_error && !text.empty() && text.rfind("..", 0) != 0)
            {
                test_config.include_roots.push_back(psl::normalized_path((copied / relative).string()));
            }
            else
            {
                test_config.include_roots.push_back(include_root);
            }
        }
        test_config.include_roots.push_back(psl::normalized_path(copied.string()));
        test_config.entries.clear();

        psl::ShaderLibrary test_library;
        if (!test_library.initialize(test_config, error))
        {
            std::printf("library init failed: %s\n", error.c_str());
            return 1;
        }

        std::vector<std::string> pixels = test_library.pixel_shaders();
        std::vector<std::string> all = test_library.all_shaders();
        const std::string name = !pixels.empty() ? pixels.front() : (!all.empty() ? all.front() : std::string());
        psl::ShaderEntry* entry = test_library.find(name);
        if (!entry)
        {
            std::printf("reload test found no shader stages\n");
            return 1;
        }

        std::string original;
        if (!psl::read_text_file(entry->path, original, error))
        {
            std::printf("read failed: %s\n", error.c_str());
            return 1;
        }

        bool initial = test_library.compile(name, nullptr, error);
        std::printf("initial compile (%s): %s\n", name.c_str(), initial ? "ok" : "fail");

        psl::write_text_file(entry->path, original + "\n// reload probe\n", error);
        Sleep(1100);
        std::vector<std::string> changed = test_library.poll_changes();
        bool detected = std::find(changed.begin(), changed.end(), name) != changed.end();
        std::printf("change detected: %s\n", detected ? "ok" : "fail");
        bool recompiled = test_library.compile(name, nullptr, error);
        std::printf("recompile: %s\n", recompiled ? "ok" : "fail");

        psl::write_text_file(entry->path, original + "\nfloat4 broken(\n", error);
        Sleep(1100);
        test_library.poll_changes();
        bool failed = !test_library.compile(name, nullptr, error);
        psl::ShaderEntry* broken = test_library.find(name);
        bool reported = broken && !broken->error.empty();
        std::printf("broken source rejected: %s\n", failed ? "ok" : "fail");
        std::printf("compile error reported: %s\n", reported ? "ok" : "fail");

        psl::write_text_file(entry->path, original, error);
        Sleep(1100);
        test_library.poll_changes();
        bool restored = test_library.compile(name, nullptr, error);
        std::printf("restored source compiles: %s\n", restored ? "ok" : "fail");

        fs::path nested = root / "nested" / "shaders";
        psl::write_text_file(
            (nested / "root_ps30.hlsl").string(),
            "#include \"sub/a.hlsli\"\n"
            "float4 main() : COLOR\n"
            "{\n"
            "    return PSL_VALUE;\n"
            "}\n",
            error);
        psl::write_text_file((nested / "sub" / "a.hlsli").string(), "#include \"deep/b.hlsli\"\n", error);
        psl::write_text_file((nested / "sub" / "deep" / "b.hlsli").string(), "#define PSL_VALUE float4(0.25, 0.5, 0.75, 1.0)\n", error);

        psl::ShaderLibraryConfig nested_config;
        nested_config.roots = { nested.string() };
        nested_config.include_roots = { nested.string() };
        nested_config.recursive_discovery = true;
        nested_config.recursive_includes = true;
        nested_config.discovery = {
            { "**/*_ps30.hlsl", psl::ShaderStage::Pixel, "ps_3_0", "main", {} },
        };

        psl::ShaderLibrary nested_library;
        bool nested_ok = false;
        if (nested_library.initialize(nested_config, error))
        {
            nested_ok = nested_library.compile("root_ps30", nullptr, error);
            const psl::ShaderEntry* nested_entry = nested_library.find("root_ps30");
            if (nested_ok && nested_entry && nested_entry->dependencies.size() >= 3)
            {
                std::printf("nested include dependencies: %zu\n", nested_entry->dependencies.size());
            }
            else
            {
                nested_ok = false;
            }
        }
        else
        {
            std::printf("nested include init failed: %s\n", error.c_str());
        }
        std::printf("nested subfolder include: %s\n", nested_ok ? "ok" : "fail");

        bool pass = initial && detected && recompiled && failed && reported && restored && nested_ok;
        std::printf("reload test: %s\n", pass ? "PASS" : "FAIL");
        fs::remove_all(root, code);
        return pass ? 0 : 1;
    }

    LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM w_param, LPARAM l_param)
    {
        if (g_app && g_app->ui_initialized)
        {
            if (ImGui_ImplWin32_WndProcHandler(window, message, w_param, l_param))
            {
                return TRUE;
            }
        }

        switch (message)
        {
            case WM_GETMINMAXINFO:
            {
                MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(l_param);
                info->ptMinTrackSize.x = 1000;
                info->ptMinTrackSize.y = 680;
                return 0;
            }
            case WM_SIZE:
                if (g_app && w_param != SIZE_MINIMIZED)
                {
                    g_app->on_window_resize(LOWORD(l_param), HIWORD(l_param));
                }
                return 0;
            case WM_CLOSE:
                if (g_app && g_app->project_loaded)
                {
                    g_app->request_exit();
                    return 0;
                }
                break;
            case WM_DESTROY:
                PostQuitMessage(0);
                return 0;
            case WM_ERASEBKGND:
                return 1;
            default:
                break;
        }
        return DefWindowProcW(window, message, w_param, l_param);
    }

    std::string find_icon_path()
    {
        namespace fs = std::filesystem;
        std::vector<fs::path> candidates;
        fs::path exe = fs::path(psl::exe_directory());
        candidates.push_back((exe / ".." / ".." / ".." / "logos" / "icon.png").lexically_normal());
        candidates.push_back((exe / ".." / ".." / ".." / ".." / "icon.png").lexically_normal());
        candidates.push_back(exe / "logos" / "icon.png");
        candidates.push_back(exe / "icon.png");
        for (const fs::path& candidate : candidates)
        {
            std::error_code code;
            if (fs::is_regular_file(candidate, code))
            {
                return candidate.string();
            }
        }
        return {};
    }

    HICON load_png_icon(const void* data, std::size_t data_size, int size)
    {
        if (!data || data_size == 0 || size <= 0)
        {
            return nullptr;
        }
        Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf()))))
        {
            return nullptr;
        }
        Microsoft::WRL::ComPtr<IWICStream> stream;
        if (FAILED(factory->CreateStream(stream.GetAddressOf())))
        {
            return nullptr;
        }
        if (FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(static_cast<const BYTE*>(data)), static_cast<DWORD>(data_size))))
        {
            return nullptr;
        }
        Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
        if (FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf())))
        {
            return nullptr;
        }
        Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(0, frame.GetAddressOf())))
        {
            return nullptr;
        }
        Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
        if (FAILED(factory->CreateFormatConverter(converter.GetAddressOf())))
        {
            return nullptr;
        }
        if (FAILED(
                converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)))
        {
            return nullptr;
        }
        Microsoft::WRL::ComPtr<IWICBitmapScaler> scaler;
        if (FAILED(factory->CreateBitmapScaler(scaler.GetAddressOf())))
        {
            return nullptr;
        }
        if (FAILED(scaler->Initialize(converter.Get(), size, size, WICBitmapInterpolationModeFant)))
        {
            return nullptr;
        }

        const UINT stride = static_cast<UINT>(size * 4);
        std::vector<uint8_t> pixels(static_cast<std::size_t>(stride) * size);
        if (FAILED(scaler->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data())))
        {
            return nullptr;
        }

        BITMAPV5HEADER header{};
        header.bV5Size = sizeof(header);
        header.bV5Width = size;
        header.bV5Height = -size;
        header.bV5Planes = 1;
        header.bV5BitCount = 32;
        header.bV5Compression = BI_BITFIELDS;
        header.bV5RedMask = 0x00FF0000;
        header.bV5GreenMask = 0x0000FF00;
        header.bV5BlueMask = 0x000000FF;
        header.bV5AlphaMask = 0xFF000000;

        HDC dc = GetDC(nullptr);
        void* bits = nullptr;
        HBITMAP color = CreateDIBSection(dc, reinterpret_cast<BITMAPINFO*>(&header), DIB_RGB_COLORS, &bits, nullptr, 0);
        ReleaseDC(nullptr, dc);
        if (!color || !bits)
        {
            if (color)
            {
                DeleteObject(color);
            }
            return nullptr;
        }
        std::memcpy(bits, pixels.data(), pixels.size());

        const int mask_stride = ((size + 15) / 16) * 2;
        std::vector<uint8_t> mask_bits(static_cast<std::size_t>(mask_stride) * size, 0);
        HBITMAP mask = CreateBitmap(size, size, 1, 1, mask_bits.data());
        ICONINFO info{};
        info.fIcon = TRUE;
        info.hbmMask = mask;
        info.hbmColor = color;
        HICON icon = CreateIconIndirect(&info);
        DeleteObject(mask);
        DeleteObject(color);
        return icon;
    }

    HICON load_png_icon_file(const std::string& path, int size)
    {
        std::vector<uint8_t> data;
        std::string error;
        if (!psl::read_binary_file(path, data, error))
        {
            return nullptr;
        }
        return load_png_icon(data.data(), data.size(), size);
    }

    HICON load_icon_resource(HINSTANCE instance, int size)
    {
        return reinterpret_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
    }

    HICON load_png_icon_resource(HINSTANCE instance, int size)
    {
        HRSRC resource = FindResourceW(instance, MAKEINTRESOURCEW(IDR_APP_ICON), RT_RCDATA);
        if (!resource)
        {
            return nullptr;
        }
        HGLOBAL loaded = LoadResource(instance, resource);
        if (!loaded)
        {
            return nullptr;
        }
        const void* data = LockResource(loaded);
        DWORD data_size = SizeofResource(instance, resource);
        return load_png_icon(data, data_size, size);
    }

    struct WindowIcons
    {
        HICON large_icon = nullptr;
        HICON small_icon = nullptr;

        ~WindowIcons()
        {
            if (large_icon)
            {
                DestroyIcon(large_icon);
            }
            if (small_icon && small_icon != large_icon)
            {
                DestroyIcon(small_icon);
            }
        }
    };
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    CommandLine command = parse_command_line();

    if (command.help)
    {
        ensure_console();
        print_usage();
        return 0;
    }
    if (command.version)
    {
        ensure_console();
        std::printf("psl %s\n", PSL_VERSION);
        return 0;
    }
    if (!command.valid)
    {
        ensure_console();
        std::printf("%s\n", command.error.c_str());
        return 2;
    }
    if (!command.export_dir.empty())
    {
        ensure_console();
        return run_export(command.options, command.export_dir, command.export_format);
    }
    if (command.verify || command.list)
    {
        ensure_console();
        return run_verify(command.options, command.list);
    }
    if (command.reload_test)
    {
        ensure_console();
        return run_reload_test(command.options);
    }
    if (!command.dump_noise.empty())
    {
        ensure_console();
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        std::vector<uint8_t> rgba = psl::make_cloud_noise(512);
        std::vector<uint8_t> bgra(rgba.size());
        for (size_t i = 0; i < rgba.size(); i += 4)
        {
            bgra[i + 0] = rgba[i + 2];
            bgra[i + 1] = rgba[i + 1];
            bgra[i + 2] = rgba[i + 0];
            bgra[i + 3] = rgba[i + 3];
        }
        psl::TextureLibrary textures;
        std::string error;
        if (!textures.save_png(bgra, 512, 512, command.dump_noise, error))
        {
            std::printf("dump failed: %s\n", error.c_str());
            return 1;
        }
        std::printf("dumped %s\n", command.dump_noise.c_str());
        CoUninitialize();
        return 0;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    using SetDpiContextFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32)
    {
        auto set_dpi_context = reinterpret_cast<SetDpiContextFn>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (set_dpi_context)
        {
            set_dpi_context(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        }
    }

    WindowIcons icons;
    icons.large_icon = load_icon_resource(instance, 256);
    icons.small_icon = load_icon_resource(instance, 32);
    if (!icons.large_icon || !icons.small_icon)
    {
        std::string icon_path = find_icon_path();
        if (!icons.large_icon)
        {
            icons.large_icon = load_png_icon_file(icon_path, 256);
        }
        if (!icons.small_icon)
        {
            icons.small_icon = load_png_icon_file(icon_path, 32);
        }
    }

    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_HREDRAW | CS_VREDRAW;
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hIcon = icons.large_icon ? icons.large_icon : icons.small_icon;
    window_class.hIconSm = icons.small_icon ? icons.small_icon : icons.large_icon;
    window_class.lpszClassName = L"PixShadeLabsWindow";
    if (!RegisterClassExW(&window_class))
    {
        std::printf("could not register the window class\n");
        return 1;
    }

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int work_width = work.right - work.left;
    int work_height = work.bottom - work.top;
    if (work_width <= 0 || work_height <= 0)
    {
        work_width = 1600;
        work_height = 980;
    }
    int client_width = std::min(1600, std::max(800, work_width - 80));
    int client_height = std::min(980, std::max(600, work_height - 80));
    RECT rect{ 0, 0, client_width, client_height };
    AdjustWindowRectEx(&rect, WS_OVERLAPPEDWINDOW, FALSE, 0);
    int window_width = rect.right - rect.left;
    int window_height = rect.bottom - rect.top;
    int window_x = work.left + (work_width - window_width) / 2;
    int window_y = work.top + (work_height - window_height) / 2;
    HWND window = CreateWindowExW(
        0, window_class.lpszClassName, L"PixShade Labs", WS_OVERLAPPEDWINDOW, window_x, window_y, window_width, window_height, nullptr, nullptr,
        instance, nullptr);
    if (!window)
    {
        std::printf("could not create the window\n");
        return 1;
    }
    if (icons.large_icon)
    {
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icons.large_icon));
    }
    if (icons.small_icon)
    {
        SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icons.small_icon));
    }

    bool hidden = command.options.hidden || command.options.capture;
    ShowWindow(window, hidden ? SW_HIDE : SW_SHOW);
    UpdateWindow(window);

    psl::App app;
    g_app = &app;

    std::string error;
    if (!app.initialize(window, command.options, error))
    {
        g_app = nullptr;
        ensure_console();
        std::printf("initialization failed: %s\n", error.c_str());
        if (!command.options.capture)
        {
            MessageBoxW(window, psl::utf8_to_widen(error).c_str(), L"PixShade Labs", MB_ICONERROR | MB_OK);
        }
        app.shutdown();
        DestroyWindow(window);
        CoUninitialize();
        return 1;
    }

    if (command.options.capture)
    {
        ensure_console();
        bool frame_failed = false;
        for (int frame = 0; frame < command.options.capture_frames; ++frame)
        {
            if (!app.frame(0.0))
            {
                frame_failed = true;
                break;
            }
        }
        if (frame_failed)
        {
            std::printf("capture failed: frame rendering failed\n");
            app.shutdown();
            DestroyWindow(window);
            CoUninitialize();
            return 1;
        }

        std::string path = command.options.capture_path;
        if (path.empty())
        {
            path = app.default_capture_path();
        }
        std::string capture_error;
        if (!app.capture_now(path, capture_error))
        {
            std::printf("capture failed: %s\n", capture_error.c_str());
            app.shutdown();
            DestroyWindow(window);
            CoUninitialize();
            return 1;
        }
        std::printf("captured %s\n", path.c_str());
        app.shutdown();
        DestroyWindow(window);
        CoUninitialize();
        return 0;
    }

    MSG message{};
    double last_time = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    double loop_start = last_time;

    timeBeginPeriod(1);
    while (app.running)
    {
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
                app.running = false;
                break;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (!app.running)
        {
            break;
        }

        if (command.options.run_seconds > 0.0)
        {
            double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() - loop_start;
            if (elapsed >= command.options.run_seconds)
            {
                break;
            }
        }

        if (IsIconic(window))
        {
            Sleep(16);
            continue;
        }

        double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        double delta = std::min(now - last_time, 0.1);
        last_time = now;

        if (!app.frame(delta))
        {
            break;
        }

        if (!app.vsync && app.frame_rate_limit > 0)
        {
            const double target = 1.0 / static_cast<double>(app.frame_rate_limit);
            const double frame_end = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
            const double remaining = target - (frame_end - now);
            if (remaining > 0.0)
            {
                Sleep(static_cast<DWORD>(remaining * 1000.0));
            }
        }
    }

    timeEndPeriod(1);

    g_app = nullptr;
    app.shutdown();
    DestroyWindow(window);
    CoUninitialize();
    return 0;
}
