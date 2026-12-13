#include "app_internal.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace psl
{
    using namespace app_detail;

    bool App::capture_now(const std::string& path, std::string& error)
    {
        if (workflow_enabled)
        {
            if (!workflow_error.empty())
            {
                error = workflow_error;
                return false;
            }
            if (!scene_result.valid || !material_result.valid)
            {
                error = "workflow has no material result";
                return false;
            }
        }

        std::vector<uint8_t> pixels;
        int width = 0;
        int height = 0;
        if (graphics_api == GraphicsApi::D3d11 && d3d11_preview.available())
        {
            if (!d3d11_preview.capture(pixels, width, height, error))
            {
                return false;
            }
        }
        else if (graphics_api == GraphicsApi::D3d12 && d3d12_preview.available())
        {
            if (!d3d12_preview.capture(pixels, width, height, error))
            {
                return false;
            }
        }
        else if (!renderer.capture(pixels, width, height, error))
        {
            return false;
        }

        std::error_code code;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), code);
        if (!textures.save_png(pixels, width, height, path, error))
        {
            return false;
        }

        status = "captured " + path;
        return true;
    }

    std::string App::default_capture_path() const
    {
        std::string base = project.is_open() ? project.captures_directory() : path_join(project_root, "captures");
        std::string name = slugify(ps_name, "psl");
        return path_join(base, name + "_" + timestamp_string() + ".png");
    }
} // namespace psl