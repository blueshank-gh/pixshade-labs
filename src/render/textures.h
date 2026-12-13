#pragma once

#include <cstdint>
#include <d3d9.h>
#include <string>
#include <vector>
#include <wrl/client.h>

namespace psl
{
    using Microsoft::WRL::ComPtr;

    struct TextureInfo
    {
        std::string id;
        std::string label;
        std::string description;
        int width = 0;
        int height = 0;
        bool builtin = true;
        ComPtr<IDirect3DTexture9> texture;
        ComPtr<IDirect3DTexture9> staging;
    };

    class TextureLibrary
    {
    public:
        bool initialize(IDirect3DDevice9* device, std::string& error);
        bool reload(IDirect3DDevice9* device, std::string& error);

        const std::vector<TextureInfo>& items() const
        {
            return items_;
        }

        std::vector<std::string> ids() const;
        std::string label_for(const std::string& id) const;
        const TextureInfo* find(const std::string& id) const;
        IDirect3DTexture9* get(const std::string& id) const;

        std::string default_for_sampler(const std::string& shader_logical, int index, const std::string& sampler_name) const;

        bool load_image(IDirect3DDevice9* device, const std::string& path, std::string& error);
        bool save_png(const std::vector<uint8_t>& bgra, int width, int height, const std::string& path, std::string& error) const;

        double generation_ms() const
        {
            return generation_ms_;
        }

        uint64_t revision() const
        {
            return revision_;
        }

    private:
        bool create_texture(
            IDirect3DDevice9* device, const std::string& id, const std::string& label, const std::string& description, int width, int height,
            const std::vector<uint8_t>& rgba, bool builtin, std::string& error);
        void add_builtins(IDirect3DDevice9* device);
        void add_builtin_from_pixels(
            IDirect3DDevice9* device, const std::string& id, const std::string& label, const std::string& description, int width, int height,
            const std::vector<uint8_t>& rgba);

        std::vector<TextureInfo> items_;
        double generation_ms_ = 0.0;
        uint64_t revision_ = 0;
    };

    std::vector<uint8_t> make_cloud_noise(int size);
    std::vector<uint8_t> make_detail_noise(int size, int seed);
    std::vector<uint8_t> make_granular_albedo(int size, float r, float g, float b, float contrast, int seed);
    std::vector<uint8_t> make_trail_texture(int size);
    std::vector<uint8_t> make_cookie_texture(int size);
    std::vector<uint8_t> make_checker_texture(int size, int cell);
    std::vector<uint8_t> make_uv_texture(int size);
    std::vector<uint8_t> make_flat_normal_texture(int size);
    std::vector<uint8_t> make_solid_texture(int size, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
} // namespace psl
