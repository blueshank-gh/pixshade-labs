#pragma once

#include <string>
#include <vector>

namespace psl
{
    enum class GraphicsApi
    {
        D3d9,
        D3d11,
        D3d12,
    };

    inline const char* graphics_api_name(GraphicsApi api)
    {
        switch (api)
        {
            case GraphicsApi::D3d9:
                return "d3d9";
            case GraphicsApi::D3d11:
                return "d3d11";
            case GraphicsApi::D3d12:
                return "d3d12";
        }
        return "d3d9";
    }

    inline const char* graphics_api_label(GraphicsApi api)
    {
        switch (api)
        {
            case GraphicsApi::D3d9:
                return "DirectX 9";
            case GraphicsApi::D3d11:
                return "DirectX 11";
            case GraphicsApi::D3d12:
                return "DirectX 12";
        }
        return "DirectX 9";
    }

    inline bool graphics_api_from_name(const std::string& name, GraphicsApi& out)
    {
        if (name == "d3d9")
        {
            out = GraphicsApi::D3d9;
            return true;
        }
        if (name == "d3d11")
        {
            out = GraphicsApi::D3d11;
            return true;
        }
        if (name == "d3d12")
        {
            out = GraphicsApi::D3d12;
            return true;
        }
        return false;
    }

    inline bool graphics_api_has_live_preview(GraphicsApi api)
    {
        return api == GraphicsApi::D3d9;
    }

    inline const std::vector<std::string>& graphics_api_vertex_profiles(GraphicsApi api)
    {
        static const std::vector<std::string> d3d9{ "vs_1_1", "vs_2_0", "vs_3_0" };
        static const std::vector<std::string> d3d11{ "vs_4_0", "vs_4_0_level_9_1", "vs_4_0_level_9_3", "vs_4_1", "vs_5_0" };
        static const std::vector<std::string> d3d12{ "vs_5_0", "vs_5_1" };
        switch (api)
        {
            case GraphicsApi::D3d9:
                return d3d9;
            case GraphicsApi::D3d11:
                return d3d11;
            case GraphicsApi::D3d12:
                return d3d12;
        }
        return d3d9;
    }

    inline const std::vector<std::string>& graphics_api_pixel_profiles(GraphicsApi api)
    {
        static const std::vector<std::string> d3d9{ "ps_1_1", "ps_1_2", "ps_1_3", "ps_1_4", "ps_2_0", "ps_2_a", "ps_2_b", "ps_3_0" };
        static const std::vector<std::string> d3d11{ "ps_4_0", "ps_4_0_level_9_1", "ps_4_0_level_9_3", "ps_4_1", "ps_5_0" };
        static const std::vector<std::string> d3d12{ "ps_5_0", "ps_5_1" };
        switch (api)
        {
            case GraphicsApi::D3d9:
                return d3d9;
            case GraphicsApi::D3d11:
                return d3d11;
            case GraphicsApi::D3d12:
                return d3d12;
        }
        return d3d9;
    }

    inline bool is_vertex_profile(const std::string& profile)
    {
        return profile.rfind("vs_", 0) == 0;
    }

    inline bool is_pixel_profile(const std::string& profile)
    {
        return profile.rfind("ps_", 0) == 0;
    }

    inline bool graphics_api_supports_profile(GraphicsApi api, const std::string& profile)
    {
        const bool vertex = is_vertex_profile(profile);
        if (!vertex && !is_pixel_profile(profile))
        {
            return false;
        }
        const std::vector<std::string>& profiles = vertex ? graphics_api_vertex_profiles(api) : graphics_api_pixel_profiles(api);
        for (const std::string& candidate : profiles)
        {
            if (candidate == profile)
            {
                return true;
            }
        }
        return false;
    }

    inline const char* graphics_api_default_vertex_profile(GraphicsApi api)
    {
        switch (api)
        {
            case GraphicsApi::D3d9:
                return "vs_3_0";
            case GraphicsApi::D3d11:
                return "vs_4_0";
            case GraphicsApi::D3d12:
                return "vs_5_0";
        }
        return "vs_3_0";
    }

    inline const char* graphics_api_default_pixel_profile(GraphicsApi api)
    {
        switch (api)
        {
            case GraphicsApi::D3d9:
                return "ps_3_0";
            case GraphicsApi::D3d11:
                return "ps_4_0";
            case GraphicsApi::D3d12:
                return "ps_5_0";
        }
        return "ps_3_0";
    }

    inline bool shader_profile_is_sm4_plus(const std::string& profile)
    {
        return profile.find("_4_") != std::string::npos || profile.find("_5_") != std::string::npos;
    }
} // namespace psl
