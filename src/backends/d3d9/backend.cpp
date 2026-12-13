#include "backend.h"

#include "data/util.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <d3dcompiler.h>

namespace psl
{
    namespace
    {
        constexpr D3DVERTEXELEMENT9 kVertexElements[] = {
            { 0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
            { 0, 12, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0 },
            { 0, 24, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
            { 0, 32, D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0 },
            D3DDECL_END(),
        };

        const char* kScreenShaderSource = R"(
struct VS_INPUT
{
    float4 pos : POSITION;
    float2 uv : TEXCOORD0;
};

struct VS_OUTPUT
{
    float4 pos : POSITION;
    float2 uv : TEXCOORD0;
};

VS_OUTPUT main(const VS_INPUT input)
{
    VS_OUTPUT output;
    output.pos = input.pos;
    output.uv = input.uv;
    return output;
}
)";

        const char* kDepthVertexShaderSource = R"(
struct VS_INPUT
{
    float4 pos : POSITION;
};

struct VS_OUTPUT
{
    float4 pos : POSITION;
    float depth : TEXCOORD0;
};

float4x4 cModelViewProj : register(c4);

VS_OUTPUT main(const VS_INPUT input)
{
    VS_OUTPUT output;
    float4 clip = mul(float4(input.pos.xyz, 1.0f), cModelViewProj);
    output.pos = clip;
    output.depth = clip.w;
    return output;
}
)";

        const char* kDepthShaderSource = R"(
float4 DEPTH_PARAMS : register(c0);

float4 main(float view_depth : TEXCOORD0) : COLOR
{
    float normalized_depth = saturate(view_depth / max(DEPTH_PARAMS.y, 0.0001f));
    return float4(normalized_depth, normalized_depth, normalized_depth, 1.0f);
}
)";

        const char* kMeshVertexShaderSource = R"(
struct VS_INPUT
{
    float4 pos : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

struct VS_OUTPUT
{
    float4 pos : POSITION;
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
    float4 color : COLOR0;
};

float4x4 cModelViewProj : register(c4);
float4x4 cWorld : register(c58);

VS_OUTPUT main(const VS_INPUT input)
{
    VS_OUTPUT output;
    output.pos = mul(float4(input.pos.xyz, 1.0f), cModelViewProj);
    output.normal = mul(float4(input.normal, 0.0f), cWorld).xyz;
    output.uv = input.uv;
    output.color = input.color;
    return output;
}
)";

        const char* kMeshPixelShaderSource = R"(
struct PS_INPUT
{
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
    float4 color : COLOR0;
};

float4 MESH_PARAMS : register(c0);
float4 MESH_BASE : register(c1);
float4 MESH_SUN : register(c2);
float4 MESH_SUN_DIR : register(c3);
float4 MESH_AMBIENT : register(c4);

float4 main(const PS_INPUT input) : COLOR
{
    float3 albedo = MESH_BASE.rgb;
    if (MESH_PARAMS.y > 0.5f)
    {
        albedo *= input.color.rgb;
    }

    int mode = (int)MESH_PARAMS.x;
    if (mode == 2)
    {
        return float4(normalize(input.normal) * 0.5f + 0.5f, 1.0f);
    }
    if (mode == 3)
    {
        float2 cell = floor(input.uv * 16.0f);
        float check = frac((cell.x + cell.y) * 0.5f) * 2.0f;
        return float4(check, check, check, 1.0f);
    }
    if (mode == 1)
    {
        return float4(albedo, 1.0f);
    }

    float3 normal = normalize(input.normal);
    float diffuse = dot(normal, MESH_SUN_DIR.xyz);
    if (MESH_BASE.w > 0.5f)
    {
        diffuse = abs(diffuse);
    }
    else
    {
        diffuse = saturate(diffuse);
    }
    float3 ambient = MESH_AMBIENT.rgb * MESH_PARAMS.w;
    float3 sun = MESH_SUN.rgb * MESH_PARAMS.z * diffuse;
    return float4(albedo * (ambient + sun), 1.0f);
}
)";

        const char* kBackgroundShaderSource = R"(
float4 BG_TOP : register(c0);
float4 BG_BOTTOM : register(c1);

float4 main(float2 uv : TEXCOORD0) : COLOR
{
    float t = saturate((0.5f - uv.y) * 2.0f);
    float3 color = lerp(BG_BOTTOM.rgb, BG_TOP.rgb, pow(t, 0.75f));
    return float4(color, 1.0f);
}
)";

        const char* kWaterShaderSource = R"(
float4 WATER_DATA : register(c0);

float water_hash(float2 p)
{
    return frac(sin(dot(p, float2(127.1f, 311.7f))) * 43758.5453f);
}

float water_noise(float2 p)
{
    float2 cell = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0f - 2.0f * f);
    float a = water_hash(cell);
    float b = water_hash(cell + float2(1.0f, 0.0f));
    float c = water_hash(cell + float2(0.0f, 1.0f));
    float d = water_hash(cell + float2(1.0f, 1.0f));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float4 main(float2 uv : TEXCOORD0) : COLOR
{
    float2 p = uv * 2.0f - 1.0f;
    p.x *= WATER_DATA.y;
    float t = WATER_DATA.x * 0.2f;

    float2 w = p * 1.8f;
    w += float2(sin(w.y * 1.3f + t * 0.9f), cos(w.x * 1.1f - t * 0.7f)) * 0.28f;

    float n1 = water_noise(w * 2.2f + float2(t * 0.30f, -t * 0.18f));
    float n2 = water_noise(w * 4.4f - float2(t * 0.22f, t * 0.26f));
    float ripple = sin(w.x * 5.0f + n1 * 6.0f + t * 1.8f) * sin(w.y * 4.2f - n2 * 5.0f - t * 1.5f);
    float caustic = pow(saturate(0.5f + 0.5f * ripple), 7.0f);

    float3 deep = float3(0.006f, 0.022f, 0.038f);
    float3 mid = float3(0.010f, 0.070f, 0.092f);
    float3 color = lerp(deep, mid, saturate((1.0f - uv.y) * 0.85f + 0.10f));
    color += float3(0.06f, 0.27f, 0.28f) * caustic * 0.42f;

    float2 glow_center = p - float2(0.0f, -0.65f);
    float glow = exp(-dot(glow_center, glow_center) * 1.6f);
    color += float3(0.02f, 0.08f, 0.09f) * glow * 0.5f;

    float vignette = saturate(1.0f - dot(p, p) * 0.30f);
    color *= vignette;
    return float4(color, 1.0f);
}
)";

        bool device_lost_result(HRESULT result)
        {
            return result == D3DERR_DEVICELOST || result == D3DERR_DEVICENOTRESET || result == D3DERR_DRIVERINTERNALERROR;
        }

        std::string hresult_text(HRESULT result)
        {
            char buffer[64]{};
            std::snprintf(buffer, sizeof(buffer), "0x%08lX", static_cast<unsigned long>(result));
            return buffer;
        }

        DWORD color_from_vec(const Vec3& color, float alpha)
        {
            auto channel = [](float value) { return static_cast<DWORD>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };
            return D3DCOLOR_ARGB(channel(alpha), channel(color.x), channel(color.y), channel(color.z));
        }

        D3DTEXTUREFILTERTYPE texture_filter_type(TextureFilter filter)
        {
            switch (filter)
            {
                case Point:
                    return D3DTEXF_POINT;
                case Anisotropic:
                    return D3DTEXF_ANISOTROPIC;
                case Linear:
                default:
                    return D3DTEXF_LINEAR;
            }
        }

        D3DTEXTUREFILTERTYPE texture_mag_filter_type(TextureFilter filter)
        {
            return filter == Point ? D3DTEXF_POINT : D3DTEXF_LINEAR;
        }

        D3DTEXTUREFILTERTYPE texture_mip_filter_type(TextureFilter filter)
        {
            return filter == Point ? D3DTEXF_POINT : D3DTEXF_LINEAR;
        }

        D3DTEXTUREADDRESS texture_address_type(TextureAddress address)
        {
            switch (address)
            {
                case Clamp:
                    return D3DTADDRESS_CLAMP;
                case Mirror:
                    return D3DTADDRESS_MIRROR;
                case Border:
                    return D3DTADDRESS_BORDER;
                case Wrap:
                default:
                    return D3DTADDRESS_WRAP;
            }
        }

        DWORD sampler_border_color(const std::array<float, 4>& color)
        {
            auto channel = [](float value) { return static_cast<DWORD>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };
            return D3DCOLOR_ARGB(channel(color[3]), channel(color[0]), channel(color[1]), channel(color[2]));
        }

        void apply_sampler_state(IDirect3DDevice9* device, DWORD stage, const SamplerState& state, const D3DCAPS9& caps, std::uint32_t& state_changes)
        {
            device->SetSamplerState(stage, D3DSAMP_MINFILTER, texture_filter_type(state.filter));
            device->SetSamplerState(stage, D3DSAMP_MAGFILTER, texture_mag_filter_type(state.filter));
            device->SetSamplerState(stage, D3DSAMP_MIPFILTER, texture_mip_filter_type(state.filter));
            device->SetSamplerState(stage, D3DSAMP_ADDRESSU, texture_address_type(state.address_u));
            device->SetSamplerState(stage, D3DSAMP_ADDRESSV, texture_address_type(state.address_v));
            device->SetSamplerState(stage, D3DSAMP_ADDRESSW, texture_address_type(state.address_w));

            DWORD anisotropy = static_cast<DWORD>(std::max(1, state.max_anisotropy));
            DWORD anisotropy_cap = std::max<DWORD>(1, caps.MaxAnisotropy);
            anisotropy = std::min(anisotropy, anisotropy_cap);
            device->SetSamplerState(stage, D3DSAMP_MAXANISOTROPY, anisotropy);

            DWORD mip_level = static_cast<DWORD>(std::lround(std::clamp(state.min_lod, 0.0f, 15.0f)));
            device->SetSamplerState(stage, D3DSAMP_MAXMIPLEVEL, mip_level);
            DWORD lod_bias = 0;
            std::memcpy(&lod_bias, &state.lod_bias, sizeof(float));
            device->SetSamplerState(stage, D3DSAMP_MIPMAPLODBIAS, lod_bias);
            device->SetSamplerState(stage, D3DSAMP_SRGBTEXTURE, state.srgb ? TRUE : FALSE);
            device->SetSamplerState(stage, D3DSAMP_BORDERCOLOR, sampler_border_color(state.border_color));
            state_changes += 11;
        }
    } // namespace

    const char* blend_name(BlendMode mode)
    {
        switch (mode)
        {
            case BlendMode::Opaque:
                return "opaque";
            case BlendMode::Alpha:
                return "alpha";
            case BlendMode::Additive:
                return "additive";
            case BlendMode::Premultiplied:
                return "premultiplied";
        }
        return "opaque";
    }

    BlendMode blend_from_name(const std::string& name)
    {
        if (name == "alpha")
            return BlendMode::Alpha;
        if (name == "additive")
            return BlendMode::Additive;
        if (name == "premultiplied")
            return BlendMode::Premultiplied;
        return BlendMode::Opaque;
    }

    const char* cull_name(CullMode mode)
    {
        switch (mode)
        {
            case CullMode::None:
                return "none";
            case CullMode::Back:
                return "back";
            case CullMode::Front:
                return "front";
        }
        return "none";
    }

    CullMode cull_from_name(const std::string& name)
    {
        if (name == "back")
            return CullMode::Back;
        if (name == "front")
            return CullMode::Front;
        return CullMode::None;
    }

    bool Renderer::create(HWND window, int window_width, int window_height, int scene_width, int scene_height, std::string& error)
    {
        window_ = window;
        window_width_ = std::max(window_width, 16);
        window_height_ = std::max(window_height, 16);
        scene_width_ = std::max(scene_width, 16);
        scene_height_ = std::max(scene_height, 16);

        const HRESULT d3d_result = Direct3DCreate9Ex(D3D_SDK_VERSION, d3d_.GetAddressOf());
        if (FAILED(d3d_result) || !d3d_)
        {
            error = "Direct3DCreate9Ex failed " + hresult_text(d3d_result);
            return false;
        }

        std::memset(&present_, 0, sizeof(present_));
        present_.Windowed = TRUE;
        present_.SwapEffect = D3DSWAPEFFECT_DISCARD;
        present_.hDeviceWindow = window_;
        present_.BackBufferFormat = D3DFMT_A8R8G8B8;
        present_.BackBufferWidth = static_cast<UINT>(window_width_);
        present_.BackBufferHeight = static_cast<UINT>(window_height_);
        present_.EnableAutoDepthStencil = FALSE;
        present_.PresentationInterval = D3DPRESENT_INTERVAL_DEFAULT;

        if (!create_device(error))
        {
            return false;
        }

        HRESULT result = device_->CreateVertexDeclaration(kVertexElements, &vertex_declaration_);
        if (FAILED(result))
        {
            error = "vertex declaration creation failed " + hresult_text(result);
            return false;
        }

        if (!create_scene_targets(scene_width_, scene_height_, error))
        {
            return false;
        }

        if (!create_screen_shader(error))
        {
            return false;
        }

        if (!create_background_resources(error))
        {
            return false;
        }

        uploaded_revision_ = UINT64_MAX;
        return true;
    }

    bool Renderer::create_device(std::string& error)
    {
        auto try_create = [&](UINT flags) {
            IDirect3DDevice9Ex* device = nullptr;
            const HRESULT result = d3d_->CreateDeviceEx(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window_, flags, &present_, nullptr, &device);
            if (SUCCEEDED(result) && device)
            {
                device_.Attach(device);
            }
            return result;
        };
        UINT flags = D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE;
        HRESULT result = try_create(flags);
        if (FAILED(result))
        {
            flags = D3DCREATE_MIXED_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE;
            result = try_create(flags);
        }
        if (FAILED(result))
        {
            flags = D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE;
            result = try_create(flags);
        }
        if (FAILED(result))
        {
            error = "D3D9Ex device creation failed " + hresult_text(result);
            return false;
        }

        result = device_->GetDeviceCaps(&caps_);
        if (FAILED(result))
        {
            error = "GetDeviceCaps failed " + hresult_text(result);
            return false;
        }
        if (caps_.VertexShaderVersion < D3DVS_VERSION(3, 0) || caps_.PixelShaderVersion < D3DPS_VERSION(3, 0))
        {
            error = "device does not support shader model 3.0";
            return false;
        }
        create_gpu_queries();
        return true;
    }

    bool Renderer::create_gpu_queries()
    {
        release_gpu_queries();
        if (!device_)
        {
            return false;
        }

        for (GpuQueryFrame& frame : gpu_queries_)
        {
            if (FAILED(device_->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &frame.draw_begin))
                || FAILED(device_->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &frame.draw_end))
                || FAILED(device_->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &frame.scene_begin))
                || FAILED(device_->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &frame.scene_end))
                || FAILED(device_->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &frame.frame_end)))
            {
                release_gpu_queries();
                return false;
            }
        }

        ComPtr<IDirect3DQuery9> frequency_query;
        if (FAILED(device_->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &frequency_query)))
        {
            release_gpu_queries();
            return false;
        }
        if (FAILED(frequency_query->Issue(D3DISSUE_END)))
        {
            release_gpu_queries();
            return false;
        }

        UINT64 frequency = 0;
        HRESULT result = S_FALSE;
        for (int attempt = 0; attempt < 200; ++attempt)
        {
            result = frequency_query->GetData(&frequency, sizeof(frequency), D3DGETDATA_FLUSH);
            if (result != S_FALSE)
            {
                break;
            }
            Sleep(1);
        }
        if (result != S_OK || frequency == 0)
        {
            release_gpu_queries();
            return false;
        }

        gpu_timestamp_frequency_ = frequency;
        gpu_timings_.supported = true;
        return true;
    }

    void Renderer::release_gpu_queries()
    {
        gpu_queries_ = std::array<GpuQueryFrame, kGpuQueryFrames>{};
        gpu_next_query_ = 0;
        gpu_active_query_ = -1;
        gpu_timestamp_frequency_ = 0;
        gpu_timings_ = GpuTimings{};
    }

    bool Renderer::issue_gpu_query(IDirect3DQuery9* query)
    {
        return query && SUCCEEDED(query->Issue(D3DISSUE_END));
    }

    void Renderer::begin_gpu_scene()
    {
        if (!gpu_timings_.supported || !device_)
        {
            return;
        }

        int slot = -1;
        for (int offset = 0; offset < kGpuQueryFrames; ++offset)
        {
            const int candidate = (gpu_next_query_ + offset) % kGpuQueryFrames;
            if (!gpu_queries_[candidate].pending)
            {
                slot = candidate;
                break;
            }
        }
        if (slot < 0)
        {
            return;
        }

        GpuQueryFrame& query = gpu_queries_[slot];
        query.draw_started = false;
        query.draw_ended = false;
        query.scene_started = false;
        query.scene_ended = false;
        query.frame_ended = false;
        if (!issue_gpu_query(query.scene_begin.Get()))
        {
            return;
        }

        query.pending = true;
        query.scene_started = true;
        gpu_active_query_ = slot;
        gpu_next_query_ = (slot + 1) % kGpuQueryFrames;
    }

    void Renderer::end_gpu_scene()
    {
        if (gpu_active_query_ < 0)
        {
            return;
        }
        end_gpu_draw();
        GpuQueryFrame& query = gpu_queries_[gpu_active_query_];
        if (!query.scene_started || query.scene_ended)
        {
            return;
        }
        if (issue_gpu_query(query.scene_end.Get()))
        {
            query.scene_ended = true;
        }
    }

    void Renderer::begin_gpu_draw()
    {
        if (gpu_active_query_ < 0)
        {
            return;
        }
        GpuQueryFrame& query = gpu_queries_[gpu_active_query_];
        if (!query.scene_started || query.draw_started)
        {
            return;
        }
        if (issue_gpu_query(query.draw_begin.Get()))
        {
            query.draw_started = true;
        }
    }

    void Renderer::end_gpu_draw()
    {
        if (gpu_active_query_ < 0)
        {
            return;
        }
        GpuQueryFrame& query = gpu_queries_[gpu_active_query_];
        if (!query.draw_started || query.draw_ended)
        {
            return;
        }
        if (issue_gpu_query(query.draw_end.Get()))
        {
            query.draw_ended = true;
        }
    }

    void Renderer::end_gpu_frame()
    {
        if (gpu_active_query_ < 0)
        {
            return;
        }
        GpuQueryFrame& query = gpu_queries_[gpu_active_query_];
        if (query.frame_ended)
        {
            gpu_active_query_ = -1;
            return;
        }
        if (issue_gpu_query(query.frame_end.Get()))
        {
            query.frame_ended = true;
        }
        else
        {
            query.pending = false;
        }
        gpu_active_query_ = -1;
    }

    void Renderer::poll_gpu_timings()
    {
        if (!gpu_timings_.supported || gpu_timestamp_frequency_ == 0)
        {
            return;
        }

        for (GpuQueryFrame& query : gpu_queries_)
        {
            if (!query.pending || !query.frame_ended)
            {
                continue;
            }

            UINT64 scene_begin = 0;
            UINT64 scene_end = 0;
            UINT64 frame_end = 0;
            HRESULT begin_result = query.scene_begin->GetData(&scene_begin, sizeof(scene_begin), 0);
            HRESULT scene_result = query.scene_end->GetData(&scene_end, sizeof(scene_end), 0);
            HRESULT frame_result = query.frame_end->GetData(&frame_end, sizeof(frame_end), 0);
            if (begin_result == S_FALSE || scene_result == S_FALSE || frame_result == S_FALSE)
            {
                continue;
            }
            if (begin_result != S_OK || scene_result != S_OK || frame_result != S_OK)
            {
                query.pending = false;
                continue;
            }

            query.pending = false;
            if (scene_end < scene_begin || frame_end < scene_begin || frame_end < scene_end)
            {
                continue;
            }

            GpuTimings timings;
            timings.supported = true;
            timings.available = true;
            timings.scene_ms = static_cast<double>(scene_end - scene_begin) * 1000.0 / static_cast<double>(gpu_timestamp_frequency_);
            timings.frame_ms = static_cast<double>(frame_end - scene_begin) * 1000.0 / static_cast<double>(gpu_timestamp_frequency_);
            if (query.draw_started && query.draw_ended)
            {
                UINT64 draw_begin = 0;
                UINT64 draw_end = 0;
                const HRESULT draw_begin_result = query.draw_begin->GetData(&draw_begin, sizeof(draw_begin), 0);
                const HRESULT draw_end_result = query.draw_end->GetData(&draw_end, sizeof(draw_end), 0);
                if (draw_begin_result == S_OK && draw_end_result == S_OK && draw_begin >= scene_begin && draw_end >= draw_begin
                    && draw_end <= scene_end)
                {
                    timings.draw_ms = static_cast<double>(draw_end - draw_begin) * 1000.0 / static_cast<double>(gpu_timestamp_frequency_);
                    timings.draw_available = true;
                }
            }
            timings.sequence = ++gpu_sequence_;
            gpu_timings_ = timings;
        }
    }

    bool Renderer::create_scene_targets(int width, int height, std::string& error)
    {
        if (!device_)
        {
            error = "no device";
            return false;
        }
        if (width <= 0 || height <= 0)
        {
            error = "invalid scene size";
            return false;
        }

        ComPtr<IDirect3DTexture9> texture;
        HRESULT result = device_->CreateTexture(
            static_cast<UINT>(width), static_cast<UINT>(height), 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &texture, nullptr);
        if (FAILED(result))
        {
            error = "scene texture creation failed " + hresult_text(result);
            return false;
        }

        ComPtr<IDirect3DSurface9> surface;
        result = texture->GetSurfaceLevel(0, &surface);
        if (FAILED(result))
        {
            error = "scene surface retrieval failed " + hresult_text(result);
            return false;
        }

        D3DFORMAT depth_format = D3DFMT_D24S8;
        if (FAILED(
                d3d_->CheckDeviceFormat(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_A8R8G8B8, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, depth_format)))
        {
            depth_format = D3DFMT_D16;
        }

        ComPtr<IDirect3DSurface9> depth;
        result = device_->CreateDepthStencilSurface(
            static_cast<UINT>(width), static_cast<UINT>(height), depth_format, D3DMULTISAMPLE_NONE, 0, TRUE, &depth, nullptr);
        if (FAILED(result))
        {
            error = "depth surface creation failed " + hresult_text(result);
            return false;
        }

        scene_surface_.Reset();
        scene_texture_.Reset();
        depth_surface_.Reset();
        scene_to_source_ = false;
        scene_width_ = width;
        scene_height_ = height;
        scene_texture_ = std::move(texture);
        scene_surface_ = std::move(surface);
        depth_surface_ = std::move(depth);

        std::string post_error;
        if (!create_post_targets(width, height, post_error))
        {
            std::printf("post targets unavailable: %s\n", post_error.c_str());
        }
        return true;
    }

    bool Renderer::create_post_targets(int width, int height, std::string& error)
    {
        scene_source_texture_.Reset();
        scene_source_surface_.Reset();
        depth_target_texture_.Reset();
        depth_target_surface_.Reset();
        depth_target_stencil_.Reset();
        post_texture_a_.Reset();
        post_texture_b_.Reset();
        post_surface_a_.Reset();
        post_surface_b_.Reset();
        post_input_texture_ = nullptr;
        post_target_b_ = false;
        post_chain_active_ = false;

        if (!device_)
        {
            error = "no device";
            return false;
        }

        ComPtr<IDirect3DTexture9> source_texture;
        HRESULT result = device_->CreateTexture(
            static_cast<UINT>(width), static_cast<UINT>(height), 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &source_texture,
            nullptr);
        if (FAILED(result))
        {
            error = "post source texture creation failed " + hresult_text(result);
            return false;
        }

        ComPtr<IDirect3DSurface9> source_surface;
        result = source_texture->GetSurfaceLevel(0, &source_surface);
        if (FAILED(result))
        {
            error = "post source surface retrieval failed " + hresult_text(result);
            return false;
        }

        auto create_color_target = [&](ComPtr<IDirect3DTexture9>& texture, ComPtr<IDirect3DSurface9>& surface, const char* label) -> bool {
            HRESULT created = device_->CreateTexture(
                static_cast<UINT>(width), static_cast<UINT>(height), 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &texture, nullptr);
            if (FAILED(created))
            {
                error = std::string(label) + " texture creation failed " + hresult_text(created);
                return false;
            }
            created = texture->GetSurfaceLevel(0, &surface);
            if (FAILED(created))
            {
                error = std::string(label) + " surface retrieval failed " + hresult_text(created);
                return false;
            }
            return true;
        };

        ComPtr<IDirect3DTexture9> post_a_texture;
        ComPtr<IDirect3DTexture9> post_b_texture;
        ComPtr<IDirect3DSurface9> post_a_surface;
        ComPtr<IDirect3DSurface9> post_b_surface;
        if (!create_color_target(post_a_texture, post_a_surface, "post A") || !create_color_target(post_b_texture, post_b_surface, "post B"))
        {
            return false;
        }

        const D3DFORMAT depth_candidates[] = { D3DFMT_R32F, D3DFMT_R16F, D3DFMT_A32B32G32R32F, D3DFMT_A8R8G8B8 };
        ComPtr<IDirect3DTexture9> depth_texture;
        HRESULT depth_result = E_FAIL;
        for (D3DFORMAT candidate : depth_candidates)
        {
            depth_result = device_->CreateTexture(
                static_cast<UINT>(width), static_cast<UINT>(height), 1, D3DUSAGE_RENDERTARGET, candidate, D3DPOOL_DEFAULT, &depth_texture, nullptr);
            if (SUCCEEDED(depth_result))
            {
                break;
            }
            depth_texture.Reset();
        }
        if (!depth_texture)
        {
            error = "depth texture creation failed " + hresult_text(depth_result);
            return false;
        }

        ComPtr<IDirect3DSurface9> depth_surface;
        result = depth_texture->GetSurfaceLevel(0, &depth_surface);
        if (FAILED(result))
        {
            error = "depth texture surface retrieval failed " + hresult_text(result);
            return false;
        }

        ComPtr<IDirect3DSurface9> stencil;
        HRESULT stencil_result = E_FAIL;
        const D3DFORMAT stencil_candidates[] = { D3DFMT_D24S8, D3DFMT_D16 };
        for (D3DFORMAT candidate : stencil_candidates)
        {
            stencil_result = device_->CreateDepthStencilSurface(
                static_cast<UINT>(width), static_cast<UINT>(height), candidate, D3DMULTISAMPLE_NONE, 0, TRUE, &stencil, nullptr);
            if (SUCCEEDED(stencil_result))
            {
                break;
            }
            stencil.Reset();
        }
        if (!stencil)
        {
            error = "depth pass stencil creation failed " + hresult_text(stencil_result);
            return false;
        }

        scene_source_texture_ = std::move(source_texture);
        scene_source_surface_ = std::move(source_surface);
        depth_target_texture_ = std::move(depth_texture);
        depth_target_surface_ = std::move(depth_surface);
        depth_target_stencil_ = std::move(stencil);
        post_texture_a_ = std::move(post_a_texture);
        post_texture_b_ = std::move(post_b_texture);
        post_surface_a_ = std::move(post_a_surface);
        post_surface_b_ = std::move(post_b_surface);
        return true;
    }

    bool Renderer::snapshot_scene(std::string& error)
    {
        if (!device_ || device_lost_ || !scene_texture_)
        {
            error = "the scene is not ready to snapshot";
            return false;
        }
        intro_texture_.Reset();
        HRESULT result = device_->CreateTexture(
            static_cast<UINT>(scene_width_), static_cast<UINT>(scene_height_), 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
            &intro_texture_, nullptr);
        if (FAILED(result))
        {
            error = "intro texture creation failed " + hresult_text(result);
            return false;
        }
        ComPtr<IDirect3DSurface9> source;
        ComPtr<IDirect3DSurface9> target;
        result = scene_texture_->GetSurfaceLevel(0, &source);
        if (SUCCEEDED(result))
        {
            result = intro_texture_->GetSurfaceLevel(0, &target);
        }
        if (SUCCEEDED(result))
        {
            result = device_->StretchRect(source.Get(), nullptr, target.Get(), nullptr, D3DTEXF_NONE);
        }
        if (FAILED(result))
        {
            intro_texture_.Reset();
            error = "intro snapshot failed " + hresult_text(result);
            return false;
        }
        return true;
    }

    bool Renderer::snapshot_bgra(const std::vector<uint8_t>& bgra, int width, int height, std::string& error)
    {
        if (!device_ || device_lost_ || width <= 0 || height <= 0 || bgra.size() < static_cast<size_t>(width) * static_cast<size_t>(height) * 4)
        {
            error = "the preview frame is not ready to snapshot";
            return false;
        }
        intro_texture_.Reset();
        HRESULT result = device_->CreateTexture(
            static_cast<UINT>(width), static_cast<UINT>(height), 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &intro_texture_, nullptr);
        if (FAILED(result))
        {
            error = "intro texture creation failed " + hresult_text(result);
            return false;
        }
        D3DLOCKED_RECT locked{};
        result = intro_texture_->LockRect(0, &locked, nullptr, D3DLOCK_DISCARD);
        if (FAILED(result))
        {
            intro_texture_.Reset();
            error = "intro texture lock failed " + hresult_text(result);
            return false;
        }
        const size_t row_bytes = static_cast<size_t>(width) * 4;
        for (int row = 0; row < height; ++row)
        {
            std::memcpy(
                static_cast<uint8_t*>(locked.pBits) + static_cast<size_t>(row) * static_cast<size_t>(locked.Pitch),
                bgra.data() + static_cast<size_t>(row) * row_bytes, row_bytes);
        }
        intro_texture_->UnlockRect(0);
        return true;
    }

    void Renderer::release_scene_targets()
    {
        intro_texture_.Reset();
        scene_surface_.Reset();
        scene_texture_.Reset();
        scene_source_texture_.Reset();
        scene_source_surface_.Reset();
        depth_target_texture_.Reset();
        depth_target_surface_.Reset();
        depth_target_stencil_.Reset();
        post_texture_a_.Reset();
        post_texture_b_.Reset();
        post_surface_a_.Reset();
        post_surface_b_.Reset();
        post_input_texture_ = nullptr;
        post_target_b_ = false;
        post_chain_active_ = false;
        depth_surface_.Reset();
        scene_to_source_ = false;
    }

    bool Renderer::create_screen_shader(std::string& error)
    {
        ComPtr<ID3DBlob> bytecode;
        ComPtr<ID3DBlob> errors;
        UINT flags = D3DCOMPILE_PACK_MATRIX_ROW_MAJOR | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        HRESULT result = D3DCompile(
            kScreenShaderSource, std::strlen(kScreenShaderSource), "psl_screen_vs", nullptr, nullptr, "main", "vs_3_0", flags, 0, &bytecode, &errors);
        if (FAILED(result) || !bytecode)
        {
            if (errors)
            {
                error.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            }
            else
            {
                error = "built-in screen vertex shader compile failed " + hresult_text(result);
            }
            return false;
        }

        result = device_->CreateVertexShader(reinterpret_cast<const DWORD*>(bytecode->GetBufferPointer()), &screen_shader_);
        if (FAILED(result))
        {
            error = "built-in screen vertex shader creation failed " + hresult_text(result);
            return false;
        }

        bytecode.Reset();
        errors.Reset();
        result = D3DCompile(
            kDepthVertexShaderSource, std::strlen(kDepthVertexShaderSource), "psl_depth_vs", nullptr, nullptr, "main", "vs_3_0", flags, 0, &bytecode,
            &errors);
        if (FAILED(result) || !bytecode)
        {
            if (errors)
            {
                error.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            }
            else
            {
                error = "built-in depth vertex shader compile failed " + hresult_text(result);
            }
            return false;
        }

        result = device_->CreateVertexShader(reinterpret_cast<const DWORD*>(bytecode->GetBufferPointer()), &depth_vertex_shader_);
        if (FAILED(result))
        {
            error = "built-in depth vertex shader creation failed " + hresult_text(result);
            return false;
        }

        bytecode.Reset();
        errors.Reset();
        result = D3DCompile(
            kDepthShaderSource, std::strlen(kDepthShaderSource), "psl_depth_ps", nullptr, nullptr, "main", "ps_3_0", flags, 0, &bytecode, &errors);
        if (FAILED(result) || !bytecode)
        {
            if (errors)
            {
                error.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            }
            else
            {
                error = "built-in depth pixel shader compile failed " + hresult_text(result);
            }
            return false;
        }

        result = device_->CreatePixelShader(reinterpret_cast<const DWORD*>(bytecode->GetBufferPointer()), &depth_shader_);
        if (FAILED(result))
        {
            error = "built-in depth pixel shader creation failed " + hresult_text(result);
            return false;
        }

        bytecode.Reset();
        errors.Reset();
        result = D3DCompile(
            kMeshVertexShaderSource, std::strlen(kMeshVertexShaderSource), "psl_mesh_vs", nullptr, nullptr, "main", "vs_3_0", flags, 0, &bytecode,
            &errors);
        if (FAILED(result) || !bytecode)
        {
            if (errors)
            {
                error.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            }
            else
            {
                error = "built-in mesh vertex shader compile failed " + hresult_text(result);
            }
            return false;
        }

        result = device_->CreateVertexShader(reinterpret_cast<const DWORD*>(bytecode->GetBufferPointer()), &mesh_vertex_shader_);
        if (FAILED(result))
        {
            error = "built-in mesh vertex shader creation failed " + hresult_text(result);
            return false;
        }

        bytecode.Reset();
        errors.Reset();
        result = D3DCompile(
            kMeshPixelShaderSource, std::strlen(kMeshPixelShaderSource), "psl_mesh_ps", nullptr, nullptr, "main", "ps_3_0", flags, 0, &bytecode,
            &errors);
        if (FAILED(result) || !bytecode)
        {
            if (errors)
            {
                error.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            }
            else
            {
                error = "built-in mesh pixel shader compile failed " + hresult_text(result);
            }
            return false;
        }

        result = device_->CreatePixelShader(reinterpret_cast<const DWORD*>(bytecode->GetBufferPointer()), &mesh_pixel_shader_);
        if (FAILED(result))
        {
            error = "built-in mesh pixel shader creation failed " + hresult_text(result);
            return false;
        }
        return true;
    }

    bool Renderer::create_background_resources(std::string& error)
    {
        ComPtr<ID3DBlob> bytecode;
        ComPtr<ID3DBlob> errors;
        UINT flags = D3DCOMPILE_PACK_MATRIX_ROW_MAJOR | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        HRESULT result = D3DCompile(
            kBackgroundShaderSource, std::strlen(kBackgroundShaderSource), "psl_background_ps", nullptr, nullptr, "main", "ps_3_0", flags, 0,
            &bytecode, &errors);
        if (FAILED(result) || !bytecode)
        {
            if (errors)
            {
                error.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            }
            else
            {
                error = "built-in background shader compile failed " + hresult_text(result);
            }
            return false;
        }

        result = device_->CreatePixelShader(reinterpret_cast<const DWORD*>(bytecode->GetBufferPointer()), &background_shader_);
        if (FAILED(result))
        {
            error = "built-in background shader creation failed " + hresult_text(result);
            return false;
        }

        bytecode.Reset();
        errors.Reset();
        result = D3DCompile(
            kWaterShaderSource, std::strlen(kWaterShaderSource), "psl_water_ps", nullptr, nullptr, "main", "ps_3_0", flags, 0, &bytecode, &errors);
        if (FAILED(result) || !bytecode)
        {
            if (errors)
            {
                error.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            }
            else
            {
                error = "built-in water shader compile failed " + hresult_text(result);
            }
            return false;
        }

        result = device_->CreatePixelShader(reinterpret_cast<const DWORD*>(bytecode->GetBufferPointer()), &water_shader_);
        if (FAILED(result))
        {
            error = "built-in water shader creation failed " + hresult_text(result);
            return false;
        }

        return create_background_buffers(error);
    }

    bool Renderer::create_background_buffers(std::string& error)
    {
        Mesh quad = build_screen_quad();
        UINT vertex_bytes = static_cast<UINT>(quad.vertices.size() * sizeof(MeshVertex));
        UINT index_bytes = static_cast<UINT>(quad.indices.size() * sizeof(uint32_t));

        HRESULT result = device_->CreateVertexBuffer(
            vertex_bytes, D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC, 0, D3DPOOL_DEFAULT, &background_vertex_buffer_, nullptr);
        if (FAILED(result))
        {
            error = "background vertex buffer creation failed " + hresult_text(result);
            return false;
        }
        result = device_->CreateIndexBuffer(
            index_bytes, D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC, D3DFMT_INDEX32, D3DPOOL_DEFAULT, &background_index_buffer_, nullptr);
        if (FAILED(result))
        {
            error = "background index buffer creation failed " + hresult_text(result);
            return false;
        }

        void* destination = nullptr;
        HRESULT lock_result = background_vertex_buffer_->Lock(0, vertex_bytes, &destination, D3DLOCK_DISCARD);
        if (FAILED(lock_result) || !destination)
        {
            error = "background vertex buffer lock failed " + hresult_text(lock_result);
            return false;
        }
        std::memcpy(destination, quad.vertices.data(), vertex_bytes);
        background_vertex_buffer_->Unlock();

        destination = nullptr;
        lock_result = background_index_buffer_->Lock(0, index_bytes, &destination, D3DLOCK_DISCARD);
        if (FAILED(lock_result) || !destination)
        {
            error = "background index buffer lock failed " + hresult_text(lock_result);
            return false;
        }
        std::memcpy(destination, quad.indices.data(), index_bytes);
        background_index_buffer_->Unlock();
        return true;
    }

    bool Renderer::recreate_default_resources(std::string& error)
    {
        vertex_buffer_.Reset();
        index_buffer_.Reset();
        vertex_capacity_ = 0;
        index_capacity_ = 0;
        background_vertex_buffer_.Reset();
        background_index_buffer_.Reset();
        return create_background_buffers(error);
    }

    void Renderer::draw_background(const Vec3& horizon)
    {
        if (!device_ || device_lost_ || !screen_shader_ || !background_shader_)
        {
            return;
        }

        RenderState state;
        state.blend = BlendMode::Opaque;
        state.cull = CullMode::None;
        state.depth_test = false;
        state.depth_write = false;
        state.wireframe = false;
        apply_state(state);

        for (UINT stage = 0; stage < 4; ++stage)
        {
            set_texture(stage, nullptr);
        }

        set_vertex_shader(screen_shader_.Get());
        set_pixel_shader(background_shader_.Get());

        Vec4 constants[2] = {
            Vec4(horizon.x * 0.50f, horizon.y * 0.50f, horizon.z * 0.50f, 1.0f),
            Vec4(horizon.x, horizon.y, horizon.z, 1.0f),
        };
        device_->SetPixelShaderConstantF(0, reinterpret_cast<const float*>(constants), 2);
        frame_counters_.constant_bytes += static_cast<std::uint32_t>(sizeof(constants));

        device_->SetVertexDeclaration(vertex_declaration_.Get());
        device_->SetStreamSource(0, background_vertex_buffer_.Get(), 0, sizeof(MeshVertex));
        device_->SetIndices(background_index_buffer_.Get());
        device_->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2);
        ++frame_counters_.draw_calls;
        frame_counters_.triangles += 2;
    }

    void Renderer::draw_water_background(double time, float aspect)
    {
        if (!device_ || device_lost_ || !screen_shader_ || !water_shader_)
        {
            return;
        }

        set_render_state(D3DRS_SCISSORTESTENABLE, FALSE);
        RenderState state;
        state.blend = BlendMode::Opaque;
        state.cull = CullMode::None;
        state.depth_test = false;
        state.depth_write = false;
        state.wireframe = false;
        apply_state(state);

        for (UINT stage = 0; stage < 4; ++stage)
        {
            set_texture(stage, nullptr);
        }

        set_vertex_shader(screen_shader_.Get());
        set_pixel_shader(water_shader_.Get());

        const float aspect_ratio = aspect > 0.0f
            ? aspect
            : (window_height_ > 0 ? static_cast<float>(window_width_) / static_cast<float>(window_height_) : 1.0f);
        Vec4 constants[1] = {
            Vec4(static_cast<float>(time), aspect_ratio, 0.0f, 1.0f),
        };
        device_->SetPixelShaderConstantF(0, reinterpret_cast<const float*>(constants), 1);
        frame_counters_.constant_bytes += static_cast<std::uint32_t>(sizeof(constants));

        device_->SetVertexDeclaration(vertex_declaration_.Get());
        device_->SetStreamSource(0, background_vertex_buffer_.Get(), 0, sizeof(MeshVertex));
        device_->SetIndices(background_index_buffer_.Get());
        device_->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2);
        ++frame_counters_.draw_calls;
        frame_counters_.triangles += 2;
    }

    void Renderer::destroy()
    {
        release_gpu_queries();
        release_scene_targets();
        screen_shader_.Reset();
        mesh_vertex_shader_.Reset();
        mesh_pixel_shader_.Reset();
        depth_vertex_shader_.Reset();
        depth_shader_.Reset();
        background_shader_.Reset();
        water_shader_.Reset();
        background_vertex_buffer_.Reset();
        background_index_buffer_.Reset();
        vertex_buffer_.Reset();
        index_buffer_.Reset();
        vertex_declaration_.Reset();
        device_.Reset();
        d3d_.Reset();
        window_ = nullptr;
    }

    void Renderer::set_render_state(D3DRENDERSTATETYPE state, DWORD value)
    {
        device_->SetRenderState(state, value);
        ++frame_counters_.state_changes;
    }

    void Renderer::set_texture(DWORD stage, IDirect3DTexture9* texture)
    {
        device_->SetTexture(stage, texture);
        ++frame_counters_.texture_binds;
    }

    void Renderer::set_vertex_shader(IDirect3DVertexShader9* shader)
    {
        device_->SetVertexShader(shader);
        ++frame_counters_.shader_switches;
    }

    void Renderer::set_pixel_shader(IDirect3DPixelShader9* shader)
    {
        device_->SetPixelShader(shader);
        ++frame_counters_.shader_switches;
    }

    bool Renderer::begin_scene(const RenderState& state, bool render_to_source)
    {
        if (!device_ || device_lost_)
        {
            return false;
        }
        if (!scene_surface_ || !depth_surface_)
        {
            device_lost_ = true;
            return false;
        }
        scene_to_source_ = render_to_source && scene_source_surface_ != nullptr;
        IDirect3DSurface9* target_surface = scene_to_source_ ? scene_source_surface_.Get() : scene_surface_.Get();
        HRESULT result = device_->BeginScene();
        if (FAILED(result))
        {
            if (device_lost_result(result))
            {
                device_lost_ = true;
            }
            return false;
        }

        D3DVIEWPORT9 viewport{};
        viewport.X = 0;
        viewport.Y = 0;
        viewport.Width = static_cast<DWORD>(scene_width_);
        viewport.Height = static_cast<DWORD>(scene_height_);
        viewport.MinZ = 0.0f;
        viewport.MaxZ = 1.0f;

        result = device_->SetRenderTarget(0, target_surface);
        if (SUCCEEDED(result))
        {
            result = device_->SetDepthStencilSurface(depth_surface_.Get());
        }
        if (SUCCEEDED(result))
        {
            result = device_->SetViewport(&viewport);
        }
        if (SUCCEEDED(result))
        {
            result = device_->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, color_from_vec(state.clear_color, 1.0f), 1.0f, 0);
        }
        if (FAILED(result))
        {
            device_->EndScene();
            if (device_lost_result(result))
            {
                device_lost_ = true;
            }
            return false;
        }

        set_render_state(D3DRS_LIGHTING, FALSE);
        set_render_state(D3DRS_SRGBWRITEENABLE, FALSE);
        set_render_state(D3DRS_MULTISAMPLEANTIALIAS, FALSE);
        set_render_state(D3DRS_SCISSORTESTENABLE, FALSE);
        set_render_state(D3DRS_STENCILENABLE, FALSE);
        set_render_state(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
        set_render_state(D3DRS_INDEXEDVERTEXBLENDENABLE, FALSE);
        set_render_state(D3DRS_DITHERENABLE, FALSE);
        begin_gpu_scene();
        return true;
    }

    bool Renderer::begin_depth(float near_plane, float far_plane, std::string& error)
    {
        if (!device_ || device_lost_)
        {
            error = "no device";
            return false;
        }
        if (!depth_target_surface_ || !depth_target_stencil_)
        {
            error = "post-process depth target is not available";
            return false;
        }

        D3DVIEWPORT9 viewport{};
        viewport.Width = static_cast<DWORD>(scene_width_);
        viewport.Height = static_cast<DWORD>(scene_height_);
        viewport.MaxZ = 1.0f;

        HRESULT result = device_->SetRenderTarget(0, depth_target_surface_.Get());
        if (SUCCEEDED(result))
        {
            result = device_->SetDepthStencilSurface(depth_target_stencil_.Get());
        }
        if (SUCCEEDED(result))
        {
            result = device_->SetViewport(&viewport);
        }
        if (SUCCEEDED(result))
        {
            result = device_->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, D3DCOLOR_COLORVALUE(1.0f, 1.0f, 1.0f, 1.0f), 1.0f, 0);
        }
        if (FAILED(result))
        {
            error = "depth pass setup failed " + hresult_text(result);
            if (device_lost_result(result))
            {
                device_lost_ = true;
            }
            return false;
        }

        const float near_value = std::max(near_plane, 0.0001f);
        depth_params_ = Vec4(near_value, std::max(far_plane, near_value + 0.0001f), 0.0f, 0.0f);
        return true;
    }

    void Renderer::draw_depth(const Mesh& mesh, uint64_t revision, const DrawRequest& request)
    {
        if (!device_ || device_lost_ || !depth_shader_ || !depth_vertex_shader_)
        {
            return;
        }
        if (!upload_mesh(mesh, revision))
        {
            return;
        }

        RenderState state = request.state;
        state.blend = BlendMode::Opaque;
        state.depth_test = true;
        state.depth_write = true;
        state.wireframe = false;
        apply_state(state);

        set_vertex_shader(depth_vertex_shader_.Get());
        set_pixel_shader(depth_shader_.Get());

        if (request.vertex_constants)
        {
            UINT count = std::min<UINT>(caps_.MaxVertexShaderConst, 256);
            if (count > 0)
            {
                device_->SetVertexShaderConstantF(0, reinterpret_cast<const float*>(request.vertex_constants->data()), count);
                frame_counters_.constant_bytes += count * 16;
            }
        }

        device_->SetPixelShaderConstantF(0, reinterpret_cast<const float*>(&depth_params_), 1);
        frame_counters_.constant_bytes += static_cast<std::uint32_t>(sizeof(depth_params_));

        device_->SetVertexDeclaration(vertex_declaration_.Get());
        device_->SetStreamSource(0, vertex_buffer_.Get(), 0, sizeof(MeshVertex));
        device_->SetIndices(index_buffer_.Get());
        device_->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, uploaded_vertices_, 0, uploaded_indices_ / 3);
        ++frame_counters_.draw_calls;
        frame_counters_.triangles += uploaded_indices_ / 3;
    }

    bool Renderer::restore_scene_target(std::string& error)
    {
        if (!device_ || device_lost_ || !scene_surface_ || !depth_surface_)
        {
            error = "scene target is not available";
            return false;
        }

        IDirect3DSurface9* target_surface = scene_to_source_ ? scene_source_surface_.Get() : scene_surface_.Get();
        D3DVIEWPORT9 viewport{};
        viewport.Width = static_cast<DWORD>(scene_width_);
        viewport.Height = static_cast<DWORD>(scene_height_);
        viewport.MaxZ = 1.0f;

        HRESULT result = device_->SetRenderTarget(0, target_surface);
        if (SUCCEEDED(result))
        {
            result = device_->SetDepthStencilSurface(depth_surface_.Get());
        }
        if (SUCCEEDED(result))
        {
            result = device_->SetViewport(&viewport);
        }
        if (FAILED(result))
        {
            error = "scene target restore failed " + hresult_text(result);
            if (device_lost_result(result))
            {
                device_lost_ = true;
            }
            return false;
        }
        return true;
    }

    bool Renderer::begin_post(std::string& error)
    {
        if (!device_ || device_lost_)
        {
            error = "no device";
            return false;
        }
        if (!scene_to_source_ || !scene_source_texture_ || !scene_surface_)
        {
            error = "no scene source texture is available for post processing";
            return false;
        }

        D3DVIEWPORT9 viewport{};
        viewport.Width = static_cast<DWORD>(scene_width_);
        viewport.Height = static_cast<DWORD>(scene_height_);
        viewport.MaxZ = 1.0f;

        HRESULT result = device_->SetRenderTarget(0, scene_surface_.Get());
        if (SUCCEEDED(result))
        {
            result = device_->SetDepthStencilSurface(nullptr);
        }
        if (SUCCEEDED(result))
        {
            result = device_->SetViewport(&viewport);
        }
        if (FAILED(result))
        {
            error = "post target setup failed " + hresult_text(result);
            if (device_lost_result(result))
            {
                device_lost_ = true;
            }
            return false;
        }
        return true;
    }

    bool Renderer::begin_post_chain(std::string& error)
    {
        if (!device_ || device_lost_)
        {
            error = "no device";
            return false;
        }
        if (!scene_to_source_ || !scene_source_texture_ || !post_surface_a_ || !post_surface_b_)
        {
            error = "post chain targets are not available";
            return false;
        }

        post_input_texture_ = scene_source_texture_.Get();
        post_target_b_ = false;
        post_chain_active_ = true;
        return true;
    }

    bool Renderer::begin_post_stage(std::string& error)
    {
        if (!device_ || device_lost_)
        {
            error = "no device";
            return false;
        }
        if (!post_chain_active_ || !post_surface_a_ || !post_surface_b_)
        {
            error = "post chain is not active";
            return false;
        }

        IDirect3DSurface9* target = post_target_b_ ? post_surface_b_.Get() : post_surface_a_.Get();
        D3DVIEWPORT9 viewport{};
        viewport.Width = static_cast<DWORD>(scene_width_);
        viewport.Height = static_cast<DWORD>(scene_height_);
        viewport.MaxZ = 1.0f;

        HRESULT result = device_->SetRenderTarget(0, target);
        if (SUCCEEDED(result))
        {
            result = device_->SetDepthStencilSurface(nullptr);
        }
        if (SUCCEEDED(result))
        {
            result = device_->SetViewport(&viewport);
        }
        if (FAILED(result))
        {
            error = "post stage setup failed " + hresult_text(result);
            if (device_lost_result(result))
            {
                device_lost_ = true;
            }
            return false;
        }
        return true;
    }

    void Renderer::end_post_stage()
    {
        if (!post_chain_active_)
        {
            return;
        }
        post_input_texture_ = post_target_b_ ? post_texture_b_.Get() : post_texture_a_.Get();
        post_target_b_ = !post_target_b_;
    }

    bool Renderer::end_post_chain(std::string& error)
    {
        if (!device_ || device_lost_)
        {
            error = "no device";
            return false;
        }
        if (!post_chain_active_ || !scene_surface_ || !post_input_texture_)
        {
            error = "post chain is not active";
            return false;
        }

        ComPtr<IDirect3DSurface9> source_surface;
        HRESULT result = post_input_texture_->GetSurfaceLevel(0, &source_surface);
        if (FAILED(result))
        {
            error = "post chain source surface retrieval failed " + hresult_text(result);
            return false;
        }

        device_->SetRenderTarget(0, nullptr);
        device_->SetDepthStencilSurface(nullptr);
        result = device_->StretchRect(source_surface.Get(), nullptr, scene_surface_.Get(), nullptr, D3DTEXF_NONE);
        if (FAILED(result))
        {
            error = "post chain copy failed " + hresult_text(result);
            if (device_lost_result(result))
            {
                device_lost_ = true;
            }
            return false;
        }

        D3DVIEWPORT9 viewport{};
        viewport.Width = static_cast<DWORD>(scene_width_);
        viewport.Height = static_cast<DWORD>(scene_height_);
        viewport.MaxZ = 1.0f;
        result = device_->SetRenderTarget(0, scene_surface_.Get());
        if (SUCCEEDED(result))
        {
            result = device_->SetViewport(&viewport);
        }
        post_input_texture_ = nullptr;
        post_chain_active_ = false;
        if (FAILED(result))
        {
            error = "post chain final target restore failed " + hresult_text(result);
            return false;
        }
        return true;
    }

    void Renderer::apply_state(const RenderState& state)
    {
        set_render_state(D3DRS_ZENABLE, state.depth_test ? D3DZB_TRUE : D3DZB_FALSE);
        set_render_state(D3DRS_ZWRITEENABLE, state.depth_write ? TRUE : FALSE);
        set_render_state(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);

        switch (state.cull)
        {
            case CullMode::None:
                set_render_state(D3DRS_CULLMODE, D3DCULL_NONE);
                break;
            case CullMode::Back:
                set_render_state(D3DRS_CULLMODE, D3DCULL_CCW);
                break;
            case CullMode::Front:
                set_render_state(D3DRS_CULLMODE, D3DCULL_CW);
                break;
        }

        set_render_state(D3DRS_FILLMODE, state.wireframe ? D3DFILL_WIREFRAME : D3DFILL_SOLID);
        set_render_state(
            D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE | D3DCOLORWRITEENABLE_ALPHA);

        if (state.blend == BlendMode::Opaque)
        {
            set_render_state(D3DRS_ALPHABLENDENABLE, FALSE);
        }
        else
        {
            set_render_state(D3DRS_ALPHABLENDENABLE, TRUE);
            set_render_state(D3DRS_BLENDOP, D3DBLENDOP_ADD);
            if (state.blend == BlendMode::Alpha)
            {
                set_render_state(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
                set_render_state(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
            }
            else if (state.blend == BlendMode::Additive)
            {
                set_render_state(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
                set_render_state(D3DRS_DESTBLEND, D3DBLEND_ONE);
            }
            else
            {
                set_render_state(D3DRS_SRCBLEND, D3DBLEND_ONE);
                set_render_state(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
            }
        }
    }

    bool Renderer::upload_mesh(const Mesh& mesh, uint64_t revision)
    {
        if (mesh.vertices.empty() || mesh.indices.empty())
        {
            return false;
        }

        if (revision == uploaded_revision_ && uploaded_vertices_ == mesh.vertices.size() && uploaded_indices_ == mesh.indices.size())
        {
            return true;
        }

        uint32_t vertex_bytes = static_cast<uint32_t>(mesh.vertices.size() * sizeof(MeshVertex));
        uint32_t index_bytes = static_cast<uint32_t>(mesh.indices.size() * sizeof(uint32_t));

        if (!vertex_buffer_ || vertex_bytes > vertex_capacity_)
        {
            vertex_buffer_.Reset();
            uint32_t capacity = std::max<uint32_t>(vertex_bytes, 1u << 20);
            HRESULT result = device_->CreateVertexBuffer(
                capacity, D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC, 0, D3DPOOL_DEFAULT, &vertex_buffer_, nullptr);
            if (FAILED(result))
            {
                return false;
            }
            vertex_capacity_ = capacity;
        }

        if (!index_buffer_ || index_bytes > index_capacity_)
        {
            index_buffer_.Reset();
            uint32_t capacity = std::max<uint32_t>(index_bytes, 1u << 20);
            HRESULT result = device_->CreateIndexBuffer(
                capacity, D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC, D3DFMT_INDEX32, D3DPOOL_DEFAULT, &index_buffer_, nullptr);
            if (FAILED(result))
            {
                return false;
            }
            index_capacity_ = capacity;
        }

        void* destination = nullptr;
        if (FAILED(vertex_buffer_->Lock(0, vertex_bytes, &destination, D3DLOCK_DISCARD)))
        {
            return false;
        }
        std::memcpy(destination, mesh.vertices.data(), vertex_bytes);
        vertex_buffer_->Unlock();

        destination = nullptr;
        if (FAILED(index_buffer_->Lock(0, index_bytes, &destination, D3DLOCK_DISCARD)))
        {
            return false;
        }
        std::memcpy(destination, mesh.indices.data(), index_bytes);
        index_buffer_->Unlock();

        uploaded_revision_ = revision;
        uploaded_vertices_ = static_cast<uint32_t>(mesh.vertices.size());
        uploaded_indices_ = static_cast<uint32_t>(mesh.indices.size());
        ++frame_counters_.mesh_uploads;
        return true;
    }

    void Renderer::draw(const Mesh& mesh, uint64_t revision, const DrawRequest& request)
    {
        if (!device_ || device_lost_ || !request.pixel_shader)
        {
            return;
        }
        if (!request.screen && !request.vertex_shader)
        {
            return;
        }
        if (!upload_mesh(mesh, revision))
        {
            return;
        }

        begin_gpu_draw();
        apply_state(request.state);

        for (UINT stage = 0; stage < 16; ++stage)
        {
            IDirect3DTexture9* texture = stage < request.textures.size() ? request.textures[stage] : nullptr;
            set_texture(stage, texture);
            apply_sampler_state(device_.Get(), stage, request.sampler_states[stage], caps_, frame_counters_.state_changes);
        }

        for (UINT index = 0; index < 16; ++index)
        {
            IDirect3DTexture9* texture = request.vertex_textures[index];
            if (!texture)
            {
                continue;
            }
            DWORD stage = D3DVERTEXTEXTURESAMPLER0 + index;
            set_texture(stage, texture);
            apply_sampler_state(device_.Get(), stage, request.vertex_sampler_states[index], caps_, frame_counters_.state_changes);
        }

        set_vertex_shader(request.screen ? screen_shader_.Get() : request.vertex_shader);
        set_pixel_shader(request.pixel_shader);

        if (request.vertex_constants)
        {
            UINT count = std::min<UINT>(caps_.MaxVertexShaderConst, 256);
            if (count > 0)
            {
                device_->SetVertexShaderConstantF(0, reinterpret_cast<const float*>(request.vertex_constants->data()), count);
                frame_counters_.constant_bytes += count * 16;
            }
        }
        if (request.pixel_constants)
        {
            UINT count = 224;
            if (count > 0)
            {
                device_->SetPixelShaderConstantF(0, reinterpret_cast<const float*>(request.pixel_constants->data()), count);
                frame_counters_.constant_bytes += count * 16;
            }
        }
        if (request.vertex_int_constants)
        {
            UINT count = std::min<UINT>(caps_.MaxVertexShaderConst, 16);
            if (count > 0)
            {
                device_->SetVertexShaderConstantI(0, reinterpret_cast<const int*>(request.vertex_int_constants->data()), count);
                frame_counters_.constant_bytes += count * 16;
            }
        }
        if (request.pixel_int_constants)
        {
            device_->SetPixelShaderConstantI(0, reinterpret_cast<const int*>(request.pixel_int_constants->data()), 16);
            frame_counters_.constant_bytes += 16 * 16;
        }
        if (request.vertex_bool_constants)
        {
            UINT count = std::min<UINT>(caps_.MaxVertexShaderConst, 16);
            if (count > 0)
            {
                std::array<BOOL, 64> values{};
                for (UINT index = 0; index < count; ++index)
                {
                    const Bool4& value = (*request.vertex_bool_constants)[index];
                    values[index * 4 + 0] = value.x ? TRUE : FALSE;
                    values[index * 4 + 1] = value.y ? TRUE : FALSE;
                    values[index * 4 + 2] = value.z ? TRUE : FALSE;
                    values[index * 4 + 3] = value.w ? TRUE : FALSE;
                }
                device_->SetVertexShaderConstantB(0, values.data(), count);
                frame_counters_.constant_bytes += count * 4;
            }
        }
        if (request.pixel_bool_constants)
        {
            std::array<BOOL, 64> values{};
            for (UINT index = 0; index < 16; ++index)
            {
                const Bool4& value = (*request.pixel_bool_constants)[index];
                values[index * 4 + 0] = value.x ? TRUE : FALSE;
                values[index * 4 + 1] = value.y ? TRUE : FALSE;
                values[index * 4 + 2] = value.z ? TRUE : FALSE;
                values[index * 4 + 3] = value.w ? TRUE : FALSE;
            }
            device_->SetPixelShaderConstantB(0, values.data(), 16);
            frame_counters_.constant_bytes += 16 * 4;
        }

        device_->SetVertexDeclaration(vertex_declaration_.Get());
        device_->SetStreamSource(0, vertex_buffer_.Get(), 0, sizeof(MeshVertex));
        device_->SetIndices(index_buffer_.Get());

        device_->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, uploaded_vertices_, 0, uploaded_indices_ / 3);
        ++frame_counters_.draw_calls;
        frame_counters_.triangles += uploaded_indices_ / 3;
    }

    bool Renderer::begin_overlay(const RenderState& state)
    {
        if (!device_ || device_lost_)
        {
            return false;
        }
        end_gpu_scene();
        ComPtr<IDirect3DSurface9> backbuffer;
        if (FAILED(device_->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backbuffer)))
        {
            return false;
        }

        HRESULT result = device_->SetRenderTarget(0, backbuffer.Get());
        if (SUCCEEDED(result))
        {
            result = device_->SetDepthStencilSurface(nullptr);
        }

        D3DVIEWPORT9 viewport{};
        viewport.Width = static_cast<DWORD>(window_width_);
        viewport.Height = static_cast<DWORD>(window_height_);
        viewport.MaxZ = 1.0f;
        if (SUCCEEDED(result))
        {
            result = device_->SetViewport(&viewport);
        }
        set_render_state(D3DRS_SCISSORTESTENABLE, FALSE);
        if (SUCCEEDED(result))
        {
            result = device_->Clear(
                0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_COLORVALUE(state.clear_color.x, state.clear_color.y, state.clear_color.z, 1.0f), 1.0f, 0);
        }
        if (FAILED(result))
        {
            if (device_lost_result(result))
            {
                device_lost_ = true;
            }
            return false;
        }

        set_render_state(D3DRS_ZENABLE, D3DZB_FALSE);
        set_render_state(D3DRS_CULLMODE, D3DCULL_NONE);
        set_render_state(D3DRS_ALPHABLENDENABLE, TRUE);
        set_render_state(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        set_render_state(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        set_render_state(D3DRS_FILLMODE, D3DFILL_SOLID);
        return true;
    }

    bool Renderer::end_scene_and_present(bool present)
    {
        if (!device_)
        {
            return false;
        }
        end_gpu_scene();
        end_gpu_frame();
        HRESULT result = device_->EndScene();
        if (FAILED(result))
        {
            if (device_lost_result(result))
            {
                device_lost_ = true;
            }
            return false;
        }
        if (device_lost_)
        {
            return false;
        }
        if (!present)
        {
            return true;
        }
        result = device_->Present(nullptr, nullptr, nullptr, nullptr);
        if (device_lost_result(result))
        {
            device_lost_ = true;
            return false;
        }
        return SUCCEEDED(result);
    }

    bool Renderer::set_scene_size(int width, int height, std::string& error)
    {
        const int max_width = caps_.MaxTextureWidth > 0 ? std::min<int>(8192, static_cast<int>(caps_.MaxTextureWidth)) : 8192;
        const int max_height = caps_.MaxTextureHeight > 0 ? std::min<int>(8192, static_cast<int>(caps_.MaxTextureHeight)) : 8192;
        width = std::clamp(width, 16, max_width);
        height = std::clamp(height, 16, max_height);
        const std::uint64_t pixels = static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
        if (pixels > 64ull * 1024ull * 1024ull)
        {
            error = "scene size is too large";
            return false;
        }
        if (!device_)
        {
            scene_width_ = width;
            scene_height_ = height;
            return true;
        }
        return create_scene_targets(width, height, error);
    }

    bool Renderer::set_presentation_interval(DWORD interval, std::string& error)
    {
        if (present_.PresentationInterval == interval)
        {
            return true;
        }
        present_.PresentationInterval = interval;
        if (!device_ || device_lost_)
        {
            return true;
        }

        release_gpu_queries();
        release_scene_targets();
        HRESULT result = device_->Reset(&present_);
        if (FAILED(result))
        {
            device_lost_ = true;
            error = "device reset failed " + hresult_text(result);
            return false;
        }

        if (!create_scene_targets(scene_width_, scene_height_, error))
        {
            device_lost_ = true;
            return false;
        }

        ++reset_count_;
        if (!recreate_default_resources(error))
        {
            device_lost_ = true;
            return false;
        }
        create_gpu_queries();
        uploaded_revision_ = UINT64_MAX;
        return true;
    }

    bool Renderer::on_window_resize(int width, int height, std::string& error)
    {
        window_width_ = std::max(width, 16);
        window_height_ = std::max(height, 16);
        if (!device_)
        {
            return true;
        }
        if (device_lost_)
        {
            return true;
        }

        release_gpu_queries();
        release_scene_targets();
        present_.BackBufferWidth = static_cast<UINT>(window_width_);
        present_.BackBufferHeight = static_cast<UINT>(window_height_);

        HRESULT result = device_->Reset(&present_);
        if (FAILED(result))
        {
            device_lost_ = true;
            error = "device reset failed " + hresult_text(result);
            return false;
        }

        if (!create_scene_targets(scene_width_, scene_height_, error))
        {
            device_lost_ = true;
            return false;
        }

        ++reset_count_;
        if (!recreate_default_resources(error))
        {
            device_lost_ = true;
            return false;
        }
        create_gpu_queries();
        uploaded_revision_ = UINT64_MAX;
        return true;
    }

    bool Renderer::recover_device(std::string& error)
    {
        if (!device_)
        {
            error = "no device";
            return false;
        }
        for (int attempt = 0; attempt < 120; ++attempt)
        {
            HRESULT result = device_->TestCooperativeLevel();
            if (result == D3DERR_DEVICENOTRESET)
            {
                release_gpu_queries();
                release_scene_targets();
                present_.BackBufferWidth = static_cast<UINT>(window_width_);
                present_.BackBufferHeight = static_cast<UINT>(window_height_);
                result = device_->Reset(&present_);
                if (FAILED(result))
                {
                    error = "device reset failed " + hresult_text(result);
                    return false;
                }
                if (!create_scene_targets(scene_width_, scene_height_, error))
                {
                    device_lost_ = true;
                    return false;
                }
                ++reset_count_;
                if (!recreate_default_resources(error))
                {
                    device_lost_ = true;
                    return false;
                }
                create_gpu_queries();
                uploaded_revision_ = UINT64_MAX;
                device_lost_ = false;
                return true;
            }
            if (SUCCEEDED(result))
            {
                release_gpu_queries();
                if (!create_scene_targets(scene_width_, scene_height_, error))
                {
                    device_lost_ = true;
                    return false;
                }
                create_gpu_queries();
                uploaded_revision_ = UINT64_MAX;
                device_lost_ = false;
                return true;
            }
            Sleep(16);
        }
        error = "device could not be recovered";
        return false;
    }

    bool Renderer::capture(std::vector<uint8_t>& bgra, int& width, int& height, std::string& error)
    {
        if (!device_ || !scene_surface_)
        {
            error = "no scene render target";
            return false;
        }

        ComPtr<IDirect3DSurface9> system_surface;
        HRESULT result = device_->CreateOffscreenPlainSurface(
            static_cast<UINT>(scene_width_), static_cast<UINT>(scene_height_), D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &system_surface, nullptr);
        if (FAILED(result))
        {
            error = "system surface creation failed " + hresult_text(result);
            return false;
        }

        result = device_->GetRenderTargetData(scene_surface_.Get(), system_surface.Get());
        if (FAILED(result))
        {
            error = "render target readback failed " + hresult_text(result);
            return false;
        }

        D3DLOCKED_RECT locked{};
        result = system_surface->LockRect(&locked, nullptr, D3DLOCK_READONLY);
        if (FAILED(result))
        {
            error = "system surface lock failed " + hresult_text(result);
            return false;
        }

        width = scene_width_;
        height = scene_height_;
        bgra.resize(static_cast<size_t>(width) * height * 4);
        for (int y = 0; y < height; ++y)
        {
            const uint8_t* source = static_cast<const uint8_t*>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch;
            std::memcpy(bgra.data() + static_cast<size_t>(y) * width * 4, source, static_cast<size_t>(width) * 4);
        }
        system_surface->UnlockRect();
        return true;
    }
} // namespace psl
