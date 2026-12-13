#include "textures.h"

#include "core/math_types.h"
#include "data/util.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <thread>
#include <wincodec.h>

namespace psl
{
    namespace
    {
        float smoothstep01(float edge0, float edge1, float value)
        {
            float span = edge1 - edge0;
            if (std::abs(span) < 1.0e-8f)
            {
                return value < edge0 ? 0.0f : 1.0f;
            }
            float t = saturate((value - edge0) / span);
            return t * t * (3.0f - 2.0f * t);
        }

        void hash22(float x, float y, float& out_x, float& out_y)
        {
            float px = std::fmod(x * 0.1031f, 1.0f);
            if (px < 0.0f)
                px += 1.0f;
            float py = std::fmod(y * 0.1030f, 1.0f);
            if (py < 0.0f)
                py += 1.0f;
            float pz = std::fmod(x * 0.0973f, 1.0f);
            if (pz < 0.0f)
                pz += 1.0f;
            float dotv = px * (py + 33.33f) + py * (pz + 33.33f) + pz * (px + 33.33f);
            px += dotv;
            py += dotv;
            pz += dotv;
            out_x = std::fmod((px + py) * pz, 1.0f);
            out_y = std::fmod((px + pz) * py, 1.0f);
            if (out_x < 0.0f)
                out_x += 1.0f;
            if (out_y < 0.0f)
                out_y += 1.0f;
        }

        float wrap_cell(float cell, float period)
        {
            return cell - period * std::floor(cell / period);
        }

        float gradient(float cell_x, float cell_y, float off_x, float off_y, float period, float seed)
        {
            float hx = 0.0f;
            float hy = 0.0f;
            hash22(wrap_cell(cell_x, period) + seed * 37.0f, wrap_cell(cell_y, period) + seed * 37.0f, hx, hy);
            return (hx * 2.0f - 1.0f) * off_x + (hy * 2.0f - 1.0f) * off_y;
        }

        float perlin(float x, float y, float period, float seed)
        {
            float ix = std::floor(x);
            float iy = std::floor(y);
            float fx = x - ix;
            float fy = y - iy;
            float ux = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f);
            float uy = fy * fy * fy * (fy * (fy * 6.0f - 15.0f) + 10.0f);

            float a = gradient(ix, iy, fx, fy, period, seed);
            float b = gradient(ix + 1.0f, iy, fx - 1.0f, fy, period, seed);
            float c = gradient(ix, iy + 1.0f, fx, fy - 1.0f, period, seed);
            float d = gradient(ix + 1.0f, iy + 1.0f, fx - 1.0f, fy - 1.0f, period, seed);

            return lerp(lerp(a, b, ux), lerp(c, d, ux), uy);
        }

        float perlin_fbm(float x, float y, float frequency, int octaves, float seed)
        {
            float sum = 0.0f;
            float amplitude = 0.5f;
            float total = 0.0f;
            for (int i = 0; i < octaves; ++i)
            {
                sum += perlin(x * frequency, y * frequency, frequency, seed + static_cast<float>(i)) * amplitude;
                total += amplitude;
                frequency *= 2.0f;
                amplitude *= 0.5f;
            }
            return total > 0.0f ? sum / total : 0.0f;
        }

        float worley(float x, float y, float frequency, float seed)
        {
            float px = x * frequency;
            float py = y * frequency;
            float ix = std::floor(px);
            float iy = std::floor(py);
            float fx = px - ix;
            float fy = py - iy;
            float best = 1.0f;
            for (int n = 0; n < 9; ++n)
            {
                float ox = static_cast<float>(n % 3) - 1.0f;
                float oy = std::floor(static_cast<float>(n) / 3.0f) - 1.0f;
                float hx = 0.0f;
                float hy = 0.0f;
                hash22(wrap_cell(ix + ox, frequency) + seed * 53.0f, wrap_cell(iy + oy, frequency) + seed * 53.0f, hx, hy);
                float dx = ox + hx - fx;
                float dy = oy + hy - fy;
                best = std::min(best, dx * dx + dy * dy);
            }
            return std::sqrt(best);
        }

        float value_hash(int x, int y, int seed)
        {
            uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + static_cast<uint32_t>(seed) * 362437u;
            h = (h ^ (h >> 13)) * 1274126177u;
            h ^= h >> 16;
            return static_cast<float>(h & 0xFFFFFFu) / 16777215.0f;
        }

        float value_noise(float x, float y, int seed)
        {
            float ix = std::floor(x);
            float iy = std::floor(y);
            float fx = x - ix;
            float fy = y - iy;
            float ux = fx * fx * (3.0f - 2.0f * fx);
            float uy = fy * fy * (3.0f - 2.0f * fy);
            int ix0 = static_cast<int>(ix);
            int iy0 = static_cast<int>(iy);
            float a = value_hash(ix0, iy0, seed);
            float b = value_hash(ix0 + 1, iy0, seed);
            float c = value_hash(ix0, iy0 + 1, seed);
            float d = value_hash(ix0 + 1, iy0 + 1, seed);
            return lerp(lerp(a, b, ux), lerp(c, d, ux), uy);
        }

        float value_fbm(float x, float y, int seed, int octaves)
        {
            float sum = 0.0f;
            float amplitude = 0.5f;
            float total = 0.0f;
            float frequency = 1.0f;
            for (int i = 0; i < octaves; ++i)
            {
                sum += value_noise(x * frequency, y * frequency, seed + i * 101) * amplitude;
                total += amplitude;
                frequency *= 2.0f;
                amplitude *= 0.5f;
            }
            return total > 0.0f ? sum / total : 0.0f;
        }

        void parallel_rows(int height, const std::function<void(int, int)>& body)
        {
            unsigned int threads = std::max(1u, std::thread::hardware_concurrency());
            threads = std::min(threads, static_cast<unsigned int>(height));
            std::vector<std::thread> workers;
            workers.reserve(threads);
            int chunk = (height + static_cast<int>(threads) - 1) / static_cast<int>(threads);
            for (unsigned int i = 0; i < threads; ++i)
            {
                int begin = static_cast<int>(i) * chunk;
                int end = std::min(height, begin + chunk);
                if (begin >= end)
                {
                    break;
                }
                workers.emplace_back([&body, begin, end]() { body(begin, end); });
            }
            for (auto& worker : workers)
            {
                worker.join();
            }
        }

        uint8_t to_byte(float value)
        {
            return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
        }

        std::wstring widen(const std::string& value)
        {
            return utf8_to_widen(value);
        }
    } // namespace

    std::vector<uint8_t> make_cloud_noise(int size)
    {
        std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4);
        float inverse = 1.0f / static_cast<float>(size);
        parallel_rows(size, [&](int begin, int end) {
            for (int y = begin; y < end; ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    float u = (static_cast<float>(x) + 0.5f) * inverse;
                    float v = (static_cast<float>(y) + 0.5f) * inverse;

                    float detail_body = perlin_fbm(u, v, 32.0f, 2, 41.0f) * 1.6f;
                    float detail_billow = 0.55f - worley(u, v, 32.0f, 47.0f);
                    float detail = saturate(0.5f + detail_body * 0.6f + detail_billow * 0.5f);

                    float base_body = perlin_fbm(u, v, 8.0f, 2, 1.0f) * 1.6f;
                    float base_billow = 0.55f - worley(u, v, 8.0f, 7.0f);
                    float base = saturate(0.5f + base_body * 0.65f + base_billow * 0.55f);

                    float warp = saturate(perlin_fbm(u, v, 4.0f, 3, 11.0f) * 1.6f + 0.5f);

                    size_t index = (static_cast<size_t>(y) * size + x) * 4;
                    pixels[index + 0] = to_byte(detail);
                    pixels[index + 1] = to_byte(base);
                    pixels[index + 2] = to_byte(warp);
                    pixels[index + 3] = 255;
                }
            }
        });
        return pixels;
    }

    std::vector<uint8_t> make_detail_noise(int size, int seed)
    {
        std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4);
        float inverse = 1.0f / static_cast<float>(size);
        parallel_rows(size, [&](int begin, int end) {
            for (int y = begin; y < end; ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    float u = (static_cast<float>(x) + 0.5f) * inverse * 64.0f;
                    float v = (static_cast<float>(y) + 0.5f) * inverse * 64.0f;
                    float coarse = value_fbm(u, v, seed, 4);
                    float fine = value_fbm(u * 3.7f, v * 3.7f, seed + 977, 3);
                    float grain = value_hash(x, y, seed + 13);
                    float lump = saturate(coarse * 0.72f + grain * 0.18f);
                    float bump = saturate(fine * 0.7f + grain * 0.3f);
                    size_t index = (static_cast<size_t>(y) * size + x) * 4;
                    pixels[index + 0] = to_byte(lump);
                    pixels[index + 1] = to_byte(bump);
                    pixels[index + 2] = to_byte(0.5f + (coarse - 0.5f) * 0.4f);
                    pixels[index + 3] = 255;
                }
            }
        });
        return pixels;
    }

    std::vector<uint8_t> make_granular_albedo(int size, float r, float g, float b, float contrast, int seed)
    {
        std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4);
        float inverse = 1.0f / static_cast<float>(size);
        parallel_rows(size, [&](int begin, int end) {
            for (int y = begin; y < end; ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    float u = (static_cast<float>(x) + 0.5f) * inverse * 48.0f;
                    float v = (static_cast<float>(y) + 0.5f) * inverse * 48.0f;
                    float grain = value_fbm(u, v, seed, 4) - 0.5f;
                    float sparkle = value_hash(x, y, seed + 31) > 0.994f ? 0.25f : 0.0f;
                    float shade = 1.0f + grain * contrast + sparkle;
                    size_t index = (static_cast<size_t>(y) * size + x) * 4;
                    pixels[index + 0] = to_byte(r * shade);
                    pixels[index + 1] = to_byte(g * shade);
                    pixels[index + 2] = to_byte(b * shade);
                    pixels[index + 3] = 255;
                }
            }
        });
        return pixels;
    }

    std::vector<uint8_t> make_trail_texture(int size)
    {
        std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4);
        float inverse = 1.0f / static_cast<float>(size);
        parallel_rows(size, [&](int begin, int end) {
            for (int y = begin; y < end; ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    float u = (static_cast<float>(x) + 0.5f) * inverse;
                    float v = (static_cast<float>(y) + 0.5f) * inverse;

                    float track_a = u * 6.2831853f;
                    float curve_a = 0.02f + 0.10f * std::sin(track_a * 1.3f) + 0.04f * std::sin(track_a * 4.1f);
                    float dist_a = std::abs(v - curve_a);

                    float curve_b = 0.52f + 0.10f * std::sin(track_a * 0.9f + 1.7f);
                    float dist_b = std::abs(v - curve_b) * 1.6f;

                    float trail = std::max(1.0f - smoothstep01(0.012f, 0.05f, dist_a), 1.0f - smoothstep01(0.012f, 0.045f, dist_b));
                    float edge = std::max(1.0f - smoothstep01(0.05f, 0.12f, dist_a), 1.0f - smoothstep01(0.045f, 0.11f, dist_b));
                    float noise = value_fbm(u * 90.0f, v * 90.0f, 7, 3);
                    trail *= 0.72f + noise * 0.28f;
                    float scorch = saturate(edge * 0.55f + trail * 0.2f);

                    size_t index = (static_cast<size_t>(y) * size + x) * 4;
                    pixels[index + 0] = to_byte(trail);
                    pixels[index + 1] = to_byte(scorch);
                    pixels[index + 2] = to_byte(noise * 0.3f);
                    pixels[index + 3] = 255;
                }
            }
        });
        return pixels;
    }

    std::vector<uint8_t> make_cookie_texture(int size)
    {
        std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4);
        float inverse = 2.0f / static_cast<float>(size);
        for (int y = 0; y < size; ++y)
        {
            for (int x = 0; x < size; ++x)
            {
                float u = (static_cast<float>(x) + 0.5f) * inverse - 1.0f;
                float v = (static_cast<float>(y) + 0.5f) * inverse - 1.0f;
                float radius = std::sqrt(u * u + v * v);
                float edge = 0.9f + 0.04f * std::sin(std::atan2(v, u) * 9.0f);
                float falloff = saturate((edge - radius) / 0.35f);
                falloff = falloff * falloff * (3.0f - 2.0f * falloff);
                float rings = 0.85f + 0.15f * std::sin(radius * 34.0f);
                size_t index = (static_cast<size_t>(y) * size + x) * 4;
                pixels[index + 0] = to_byte(falloff * rings);
                pixels[index + 1] = to_byte(falloff * rings * 0.92f);
                pixels[index + 2] = to_byte(falloff * rings * 0.82f);
                pixels[index + 3] = 255;
            }
        }
        return pixels;
    }

    std::vector<uint8_t> make_checker_texture(int size, int cell)
    {
        std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4);
        for (int y = 0; y < size; ++y)
        {
            for (int x = 0; x < size; ++x)
            {
                bool odd = ((x / cell) + (y / cell)) % 2 != 0;
                uint8_t value = odd ? 220 : 55;
                size_t index = (static_cast<size_t>(y) * size + x) * 4;
                pixels[index + 0] = value;
                pixels[index + 1] = value;
                pixels[index + 2] = value;
                pixels[index + 3] = 255;
            }
        }
        return pixels;
    }

    std::vector<uint8_t> make_uv_texture(int size)
    {
        std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4);
        for (int y = 0; y < size; ++y)
        {
            for (int x = 0; x < size; ++x)
            {
                float u = static_cast<float>(x) / static_cast<float>(size - 1);
                float v = static_cast<float>(y) / static_cast<float>(size - 1);
                bool grid = (x % 64 == 0) || (y % 64 == 0);
                size_t index = (static_cast<size_t>(y) * size + x) * 4;
                pixels[index + 0] = to_byte(u);
                pixels[index + 1] = to_byte(v);
                pixels[index + 2] = grid ? 255 : 40;
                pixels[index + 3] = 255;
            }
        }
        return pixels;
    }

    std::vector<uint8_t> make_flat_normal_texture(int size)
    {
        return make_solid_texture(size, 128, 128, 255, 255);
    }

    std::vector<uint8_t> make_solid_texture(int size, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
    {
        std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4);
        for (size_t i = 0; i < pixels.size(); i += 4)
        {
            pixels[i + 0] = r;
            pixels[i + 1] = g;
            pixels[i + 2] = b;
            pixels[i + 3] = a;
        }
        return pixels;
    }

    bool TextureLibrary::initialize(IDirect3DDevice9* device, std::string& error)
    {
        return reload(device, error);
    }

    bool TextureLibrary::reload(IDirect3DDevice9* device, std::string& error)
    {
        (void)error;
        items_.clear();
        ++revision_;
        auto started = std::chrono::steady_clock::now();
        add_builtins(device);
        auto elapsed = std::chrono::steady_clock::now() - started;
        generation_ms_ = std::chrono::duration<double, std::milli>(elapsed).count();
        return true;
    }

    void TextureLibrary::add_builtins(IDirect3DDevice9* device)
    {
        add_builtin_from_pixels(device, "white", "white", "Solid white reference texture.", 8, 8, make_solid_texture(8, 255, 255, 255, 255));
        add_builtin_from_pixels(device, "black", "black", "Solid black reference texture.", 8, 8, make_solid_texture(8, 0, 0, 0, 255));
        add_builtin_from_pixels(device, "grey", "grey", "Solid mid-grey reference texture.", 8, 8, make_solid_texture(8, 128, 128, 128, 255));
        add_builtin_from_pixels(
            device, "cloud_noise", "cloud noise 1k", "Procedural cloud data: R detail, G base, B warp.", 1024, 1024, make_cloud_noise(1024));
        add_builtin_from_pixels(
            device, "detail", "detail noise", "Procedural multi-octave detail data in RGB.", 512, 512, make_detail_noise(512, 41));
        add_builtin_from_pixels(
            device, "snow", "snow albedo", "Procedural granular snow albedo.", 512, 512, make_granular_albedo(512, 0.93f, 0.96f, 1.0f, 0.18f, 19));
        add_builtin_from_pixels(
            device, "sand", "sand albedo", "Procedural granular sand albedo.", 512, 512, make_granular_albedo(512, 0.80f, 0.68f, 0.47f, 0.3f, 23));
        add_builtin_from_pixels(device, "trail", "trail mask", "Procedural trail mask.", 1024, 1024, make_trail_texture(1024));
        add_builtin_from_pixels(device, "cookie", "light cookie", "Procedural light cookie.", 256, 256, make_cookie_texture(256));
        add_builtin_from_pixels(device, "checker", "checker", "Checkerboard UV reference.", 256, 256, make_checker_texture(256, 32));
        add_builtin_from_pixels(device, "uv", "uv grid", "UV grid reference.", 512, 512, make_uv_texture(512));
        add_builtin_from_pixels(device, "normal", "flat normal", "Flat tangent-space normal map.", 8, 8, make_flat_normal_texture(8));
    }

    void TextureLibrary::add_builtin_from_pixels(
        IDirect3DDevice9* device, const std::string& id, const std::string& label, const std::string& description, int width, int height,
        const std::vector<uint8_t>& rgba)
    {
        std::string error;
        if (create_texture(device, id, label, description, width, height, rgba, true, error))
        {
            return;
        }
        (void)error;
    }

    bool TextureLibrary::create_texture(
        IDirect3DDevice9* device, const std::string& id, const std::string& label, const std::string& description, int width, int height,
        const std::vector<uint8_t>& rgba, bool builtin, std::string& error)
    {
        if (!device)
        {
            error = "no device";
            return false;
        }
        ComPtr<IDirect3DTexture9> staging;
        HRESULT result = device->CreateTexture(
            static_cast<UINT>(width), static_cast<UINT>(height), 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, staging.GetAddressOf(), nullptr);
        if (FAILED(result))
        {
            char buffer[64]{};
            std::snprintf(buffer, sizeof(buffer), "texture staging creation failed 0x%08lX", static_cast<unsigned long>(result));
            error = buffer;
            return false;
        }

        D3DLOCKED_RECT locked{};
        result = staging->LockRect(0, &locked, nullptr, 0);
        if (FAILED(result))
        {
            error = "texture lock failed";
            return false;
        }

        for (int y = 0; y < height; ++y)
        {
            uint8_t* destination = static_cast<uint8_t*>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch;
            const uint8_t* source = rgba.data() + static_cast<size_t>(y) * width * 4;
            for (int x = 0; x < width; ++x)
            {
                destination[x * 4 + 0] = source[x * 4 + 2];
                destination[x * 4 + 1] = source[x * 4 + 1];
                destination[x * 4 + 2] = source[x * 4 + 0];
                destination[x * 4 + 3] = source[x * 4 + 3];
            }
        }
        staging->UnlockRect(0);

        ComPtr<IDirect3DTexture9> texture;
        result = device->CreateTexture(
            static_cast<UINT>(width), static_cast<UINT>(height), 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, texture.GetAddressOf(), nullptr);
        if (FAILED(result))
        {
            char buffer[64]{};
            std::snprintf(buffer, sizeof(buffer), "texture creation failed 0x%08lX", static_cast<unsigned long>(result));
            error = buffer;
            return false;
        }
        result = device->UpdateTexture(staging.Get(), texture.Get());
        if (FAILED(result))
        {
            error = "texture upload failed";
            return false;
        }

        TextureInfo info;
        info.id = id;
        info.label = label;
        info.description = description;
        info.width = width;
        info.height = height;
        info.builtin = builtin;
        info.texture = std::move(texture);
        info.staging = std::move(staging);
        items_.push_back(std::move(info));
        ++revision_;
        return true;
    }

    std::vector<std::string> TextureLibrary::ids() const
    {
        std::vector<std::string> result;
        result.reserve(items_.size());
        for (const auto& item : items_)
        {
            result.push_back(item.id);
        }
        return result;
    }

    std::string TextureLibrary::label_for(const std::string& id) const
    {
        for (const auto& item : items_)
        {
            if (item.id == id)
            {
                return item.label;
            }
        }
        return id;
    }

    const TextureInfo* TextureLibrary::find(const std::string& id) const
    {
        for (const auto& item : items_)
        {
            if (item.id == id)
            {
                return &item;
            }
        }
        return nullptr;
    }

    IDirect3DTexture9* TextureLibrary::get(const std::string& id) const
    {
        for (const auto& item : items_)
        {
            if (item.id == id)
            {
                return item.texture.Get();
            }
        }
        return nullptr;
    }

    std::string TextureLibrary::default_for_sampler(const std::string& shader_logical, int index, const std::string& sampler_name) const
    {
        (void)shader_logical;
        (void)index;
        (void)sampler_name;
        return "white";
    }

    bool TextureLibrary::load_image(IDirect3DDevice9* device, const std::string& path, std::string& error)
    {
        std::wstring wide_path = widen(path);

        ComPtr<IWICImagingFactory> factory;
        HRESULT result = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf()));
        if (FAILED(result))
        {
            error = "WIC factory creation failed";
            return false;
        }

        ComPtr<IWICBitmapDecoder> decoder;
        result = factory->CreateDecoderFromFilename(wide_path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf());
        if (FAILED(result))
        {
            error = "could not decode image: " + path;
            return false;
        }

        ComPtr<IWICBitmapFrameDecode> frame;
        result = decoder->GetFrame(0, frame.GetAddressOf());
        if (FAILED(result))
        {
            error = "could not read image frame: " + path;
            return false;
        }

        ComPtr<IWICFormatConverter> converter;
        result = factory->CreateFormatConverter(converter.GetAddressOf());
        if (FAILED(result))
        {
            error = "WIC converter creation failed";
            return false;
        }

        result = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
        if (FAILED(result))
        {
            error = "WIC conversion failed";
            return false;
        }

        UINT width = 0;
        UINT height = 0;
        converter->GetSize(&width, &height);
        if (width == 0 || height == 0)
        {
            error = "image has no pixels";
            return false;
        }

        D3DCAPS9 caps{};
        if (FAILED(device->GetDeviceCaps(&caps)))
        {
            error = "could not query device texture limits";
            return false;
        }
        const UINT max_width = caps.MaxTextureWidth > 0 ? caps.MaxTextureWidth : 2048;
        const UINT max_height = caps.MaxTextureHeight > 0 ? caps.MaxTextureHeight : 2048;
        const std::uint64_t bytes = static_cast<std::uint64_t>(width) * height * 4;
        const std::uint64_t max_bytes = 256ull * 1024ull * 1024ull;
        if (width > max_width || height > max_height || bytes > max_bytes || width > UINT_MAX / 4)
        {
            error = "image is too large or exceeds device texture limits";
            return false;
        }

        std::vector<uint8_t> bgra(static_cast<size_t>(bytes));
        result = converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(bgra.size()), bgra.data());
        if (FAILED(result))
        {
            error = "WIC pixel copy failed";
            return false;
        }

        std::vector<uint8_t> rgba(bgra.size());
        for (size_t i = 0; i < bgra.size(); i += 4)
        {
            rgba[i + 0] = bgra[i + 2];
            rgba[i + 1] = bgra[i + 1];
            rgba[i + 2] = bgra[i + 0];
            rgba[i + 3] = bgra[i + 3];
        }

        std::string id = "file:" + normalized_path(path);
        for (std::size_t index = 0; index < items_.size(); ++index)
        {
            if (items_[index].id != id)
            {
                continue;
            }
            std::string create_error;
            ComPtr<IDirect3DTexture9> old = items_[index].texture;
            items_[index].texture.Reset();
            if (!create_texture(
                    device, id, file_name(path), "Imported image.", static_cast<int>(width), static_cast<int>(height), rgba, false, create_error))
            {
                items_[index].texture = old;
                error = create_error;
                return false;
            }
            ComPtr<IDirect3DTexture9> replacement = std::move(items_.back().texture);
            items_.pop_back();
            items_[index].texture = std::move(replacement);
            items_[index].width = static_cast<int>(width);
            items_[index].height = static_cast<int>(height);
            items_[index].description = "Imported image.";
            return true;
        }

        return create_texture(device, id, file_name(path), "Imported image.", static_cast<int>(width), static_cast<int>(height), rgba, false, error);
    }

    bool TextureLibrary::save_png(const std::vector<uint8_t>& bgra, int width, int height, const std::string& path, std::string& error) const
    {
        ComPtr<IWICImagingFactory> factory;
        HRESULT result = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf()));
        if (FAILED(result))
        {
            error = "WIC factory creation failed";
            return false;
        }

        ComPtr<IWICStream> stream;
        result = factory->CreateStream(stream.GetAddressOf());
        if (FAILED(result))
        {
            error = "WIC stream creation failed";
            return false;
        }

        std::wstring wide_path = widen(path);
        result = stream->InitializeFromFilename(wide_path.c_str(), GENERIC_WRITE);
        if (FAILED(result))
        {
            error = "could not open output image: " + path;
            return false;
        }

        ComPtr<IWICBitmapEncoder> encoder;
        result = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf());
        if (FAILED(result))
        {
            error = "PNG encoder creation failed";
            return false;
        }

        result = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
        if (FAILED(result))
        {
            error = "PNG encoder initialization failed";
            return false;
        }

        ComPtr<IWICBitmapFrameEncode> frame;
        ComPtr<IPropertyBag2> properties;
        result = encoder->CreateNewFrame(frame.GetAddressOf(), properties.GetAddressOf());
        if (FAILED(result))
        {
            error = "PNG frame creation failed";
            return false;
        }

        result = frame->Initialize(properties.Get());
        if (FAILED(result))
        {
            error = "PNG frame initialization failed";
            return false;
        }

        frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height));
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        frame->SetPixelFormat(&format);
        result = frame->WritePixels(
            static_cast<UINT>(height), static_cast<UINT>(width) * 4, static_cast<UINT>(bgra.size()), const_cast<BYTE*>(bgra.data()));
        if (FAILED(result))
        {
            error = "PNG pixel write failed";
            return false;
        }

        frame->Commit();
        encoder->Commit();
        return true;
    }
} // namespace psl
