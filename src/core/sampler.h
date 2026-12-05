#pragma once

#include <array>
#include <cctype>
#include <string>

namespace psl
{
    enum TextureFilter
    {
        Point,
        Linear,
        Anisotropic,
    };

    enum TextureAddress
    {
        Wrap,
        Clamp,
        Mirror,
        Border,
    };

    struct SamplerState
    {
        TextureFilter filter = Linear;
        TextureAddress address_u = Wrap;
        TextureAddress address_v = Wrap;
        TextureAddress address_w = Wrap;
        float min_lod = 0.0f;
        float max_lod = 0.0f;
        float lod_bias = 0.0f;
        int max_anisotropy = 8;
        bool srgb = false;
        std::array<float, 4> border_color{ 0.0f, 0.0f, 0.0f, 0.0f };

        bool operator==(const SamplerState& other) const = default;
    };

    inline std::string sampler_lowercase(const std::string& value)
    {
        std::string result;
        result.reserve(value.size());
        for (char character : value)
        {
            result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
        }
        return result;
    }

    inline const char* texture_filter_name(TextureFilter filter)
    {
        switch (filter)
        {
            case Point:
                return "point";
            case Linear:
                return "linear";
            case Anisotropic:
                return "anisotropic";
        }
        return "linear";
    }

    inline bool parse_texture_filter(const std::string& name, TextureFilter& filter)
    {
        std::string value = sampler_lowercase(name);
        if (value == "point")
        {
            filter = Point;
            return true;
        }
        if (value == "linear")
        {
            filter = Linear;
            return true;
        }
        if (value == "anisotropic")
        {
            filter = Anisotropic;
            return true;
        }
        return false;
    }

    inline TextureFilter texture_filter_from_name(const std::string& name)
    {
        TextureFilter filter = Linear;
        parse_texture_filter(name, filter);
        return filter;
    }

    inline const char* texture_address_name(TextureAddress address)
    {
        switch (address)
        {
            case Wrap:
                return "wrap";
            case Clamp:
                return "clamp";
            case Mirror:
                return "mirror";
            case Border:
                return "border";
        }
        return "wrap";
    }

    inline bool parse_texture_address(const std::string& name, TextureAddress& address)
    {
        std::string value = sampler_lowercase(name);
        if (value == "wrap")
        {
            address = Wrap;
            return true;
        }
        if (value == "clamp")
        {
            address = Clamp;
            return true;
        }
        if (value == "mirror")
        {
            address = Mirror;
            return true;
        }
        if (value == "border")
        {
            address = Border;
            return true;
        }
        return false;
    }

    inline TextureAddress texture_address_from_name(const std::string& name)
    {
        TextureAddress address = Wrap;
        parse_texture_address(name, address);
        return address;
    }
} // namespace psl
