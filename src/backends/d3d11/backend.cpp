#include "backend.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <d3d11shader.h>
#include <d3dcompiler.h>

namespace psl
{
    namespace
    {
        const char* kVertexShaderSource = R"(
cbuffer Camera : register(b0)
{
    row_major float4x4 mvp;
};

struct VS_INPUT
{
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

struct VS_OUTPUT
{
    float4 position : SV_POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

VS_OUTPUT vs_main(VS_INPUT input)
{
    VS_OUTPUT output;
    output.position = mul(float4(input.position, 1.0f), mvp);
    output.normal = input.normal;
    output.uv = input.uv;
    output.color = input.color;
    return output;
}
)";

        const char* kPixelShaderSource = R"(
struct PS_INPUT
{
    float4 position : SV_POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

float4 ps_main(PS_INPUT input) : SV_TARGET
{
    float3 normal = normalize(input.normal);
    float3 light = normalize(float3(0.38f, 0.42f, 0.82f));
    float diffuse = saturate(dot(normal, light));
    float3 base = float3(0.55f, 0.62f, 0.75f);
    float3 shaded = base * (0.35f + 0.65f * diffuse);
    return float4(shaded * input.color.rgb, input.color.a);
}
)";

        const char* kScreenVertexShaderSource = R"(
struct VS_INPUT
{
    float3 position : POSITION;
    float2 uv : TEXCOORD0;
};

struct VS_OUTPUT
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

VS_OUTPUT vs_main(VS_INPUT input)
{
    VS_OUTPUT output;
    output.position = float4(input.position, 1.0f);
    output.uv = input.uv;
    return output;
}
)";

        const char* kBackgroundPixelShaderSource = R"(
cbuffer Background : register(b0)
{
    float4 bg_top;
    float4 bg_bottom;
};

struct PS_INPUT
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

float4 ps_main(PS_INPUT input) : SV_TARGET
{
    float t = saturate((0.5f - input.uv.y) * 2.0f);
    float3 color = lerp(bg_bottom.rgb, bg_top.rgb, pow(t, 0.75f));
    return float4(color, 1.0f);
}
)";

        const char* kWaterPixelShaderSource = R"(
cbuffer Water : register(b0)
{
    float4 water_data;
};

struct PS_INPUT
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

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

float4 ps_main(PS_INPUT input) : SV_TARGET
{
    float2 p = input.uv * 2.0f - 1.0f;
    p.x *= water_data.y;
    float t = water_data.x * 0.2f;

    float2 w = p * 1.8f;
    w += float2(sin(w.y * 1.3f + t * 0.9f), cos(w.x * 1.1f - t * 0.7f)) * 0.28f;

    float n1 = water_noise(w * 2.2f + float2(t * 0.30f, -t * 0.18f));
    float n2 = water_noise(w * 4.4f - float2(t * 0.22f, t * 0.26f));
    float ripple = sin(w.x * 5.0f + n1 * 6.0f + t * 1.8f) * sin(w.y * 4.2f - n2 * 5.0f - t * 1.5f);
    float caustic = pow(saturate(0.5f + 0.5f * ripple), 7.0f);

    float3 deep = float3(0.006f, 0.022f, 0.038f);
    float3 mid = float3(0.010f, 0.070f, 0.092f);
    float3 color = lerp(deep, mid, saturate((1.0f - input.uv.y) * 0.85f + 0.10f));
    color += float3(0.06f, 0.27f, 0.28f) * caustic * 0.42f;

    float2 glow_center = p - float2(0.0f, -0.65f);
    float glow = exp(-dot(glow_center, glow_center) * 1.6f);
    color += float3(0.02f, 0.08f, 0.09f) * glow * 0.5f;

    float vignette = saturate(1.0f - dot(p, p) * 0.30f);
    color *= vignette;
    return float4(color, 1.0f);
}
)";

        std::string hresult_text(HRESULT result)
        {
            char buffer[32]{};
            std::snprintf(buffer, sizeof(buffer), "0x%08lX", static_cast<unsigned long>(result));
            return buffer;
        }

        bool compile_stage(const char* source, const char* entry, const char* profile, ComPtr<ID3DBlob>& blob, std::string& error)
        {
            ComPtr<ID3DBlob> errors;
            const UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL1;
            const HRESULT result = D3DCompile(
                source, std::strlen(source), "psl_d3d11_preview", nullptr, nullptr, entry, profile, flags, 0, &blob, &errors);
            if (FAILED(result) || !blob)
            {
                if (errors && errors->GetBufferSize() > 0)
                {
                    error.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
                }
                else
                {
                    error = "shader compile failed with " + hresult_text(result);
                }
                return false;
            }
            return true;
        }
    } // namespace

    bool D3D11Preview::create(IDirect3DDevice9* display_device, int width, int height, std::string& error)
    {
        destroy();
        if (!display_device)
        {
            error = "no Direct3D 9 device is available for the preview bridge";
            return false;
        }
        display_device_ = display_device;
        if (!create_device(error) || !create_targets(width, height, error) || !create_pipeline(error))
        {
            destroy();
            return false;
        }
        return true;
    }

    void D3D11Preview::destroy()
    {
        pipeline_ready_ = false;
        device_removed_ = false;
        vertex_shader_.Reset();
        pixel_shader_.Reset();
        input_layout_.Reset();
        screen_vertex_shader_.Reset();
        screen_input_layout_.Reset();
        background_pixel_shader_.Reset();
        water_pixel_shader_.Reset();
        fullscreen_buffer_.Reset();
        background_vertex_buffer_.Reset();
        background_index_buffer_.Reset();
        background_depth_state_.Reset();
        background_index_count_ = 0;
        camera_buffer_.Reset();
        vertex_buffer_.Reset();
        index_buffer_.Reset();
        depth_state_.Reset();
        raster_state_.Reset();
        vertex_register_buffer_.Reset();
        pixel_register_buffer_.Reset();
        white_view_.Reset();
        default_sampler_.Reset();
        vertex_cache_.clear();
        pixel_cache_.clear();
        screen_cache_.clear();
        texture_cache_.clear();
        sampler_cache_.clear();
        state_cache_.clear();
        texture_revision_ = UINT64_MAX;
        release_targets();
        if (context_)
        {
            context_->ClearState();
        }
        context_.Reset();
        device_.Reset();
        display_device_ = nullptr;
        width_ = 0;
        height_ = 0;
        vertex_capacity_ = 0;
        index_capacity_ = 0;
        uploaded_revision_ = UINT64_MAX;
        uploaded_mesh_ = nullptr;
        uploaded_vertices_ = 0;
        uploaded_indices_ = 0;
    }

    void D3D11Preview::release_targets()
    {
        display_texture_.Reset();
        staging_texture_.Reset();
        depth_srv_.Reset();
        depth_dsv_.Reset();
        depth_texture_.Reset();
        post_srv_a_.Reset();
        post_srv_b_.Reset();
        post_rtv_a_.Reset();
        post_rtv_b_.Reset();
        post_texture_a_.Reset();
        post_texture_b_.Reset();
        post_source_ = nullptr;
        post_current_ = nullptr;
        post_target_b_ = false;
        post_active_ = false;
        shared_display_ = false;
        last_presented_ = nullptr;
        color_srv_.Reset();
        color_rtv_.Reset();
        color_texture_.Reset();
    }

    bool D3D11Preview::create_device(std::string& error)
    {
        const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
        const UINT level_count = static_cast<UINT>(sizeof(levels) / sizeof(levels[0]));
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        D3D_FEATURE_LEVEL created{};
        HRESULT result = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, level_count, D3D11_SDK_VERSION, device_.GetAddressOf(), &created,
            context_.GetAddressOf());
        if (FAILED(result))
        {
            result = D3D11CreateDevice(
                nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels, level_count, D3D11_SDK_VERSION, device_.GetAddressOf(), &created,
                context_.GetAddressOf());
        }
        if (FAILED(result) || !device_ || !context_)
        {
            error = "Direct3D 11 device creation failed " + hresult_text(result);
            return false;
        }
        return true;
    }

    bool D3D11Preview::create_targets(int width, int height, std::string& error)
    {
        width = std::max(width, 1);
        height = std::max(height, 1);

        D3D11_TEXTURE2D_DESC color_desc{};
        color_desc.Width = static_cast<UINT>(width);
        color_desc.Height = static_cast<UINT>(height);
        color_desc.MipLevels = 1;
        color_desc.ArraySize = 1;
        color_desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        color_desc.SampleDesc.Count = 1;
        color_desc.Usage = D3D11_USAGE_DEFAULT;
        color_desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        color_desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;

        HRESULT result = device_->CreateTexture2D(&color_desc, nullptr, &color_texture_);
        if (FAILED(result))
        {
            color_desc.MiscFlags = 0;
            result = device_->CreateTexture2D(&color_desc, nullptr, &color_texture_);
        }
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 preview color target " + hresult_text(result);
            return false;
        }
        result = device_->CreateRenderTargetView(color_texture_.Get(), nullptr, &color_rtv_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 preview render target view " + hresult_text(result);
            return false;
        }
        result = device_->CreateShaderResourceView(color_texture_.Get(), nullptr, &color_srv_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 preview shader resource view " + hresult_text(result);
            return false;
        }

        D3D11_TEXTURE2D_DESC depth_desc = color_desc;
        depth_desc.Format = DXGI_FORMAT_R24G8_TYPELESS;
        depth_desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        depth_desc.MiscFlags = 0;
        result = device_->CreateTexture2D(&depth_desc, nullptr, &depth_texture_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 preview depth target " + hresult_text(result);
            return false;
        }
        D3D11_DEPTH_STENCIL_VIEW_DESC dsv_desc{};
        dsv_desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        dsv_desc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        result = device_->CreateDepthStencilView(depth_texture_.Get(), &dsv_desc, &depth_dsv_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 preview depth view " + hresult_text(result);
            return false;
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC depth_view_desc{};
        depth_view_desc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        depth_view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        depth_view_desc.Texture2D.MipLevels = 1;
        result = device_->CreateShaderResourceView(depth_texture_.Get(), &depth_view_desc, &depth_srv_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 preview depth view resource " + hresult_text(result);
            return false;
        }

        D3D11_TEXTURE2D_DESC staging_desc = color_desc;
        staging_desc.Usage = D3D11_USAGE_STAGING;
        staging_desc.BindFlags = 0;
        staging_desc.MiscFlags = 0;
        staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        result = device_->CreateTexture2D(&staging_desc, nullptr, &staging_texture_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 preview staging target " + hresult_text(result);
            return false;
        }

        HANDLE shared_handle = nullptr;
        if (color_desc.MiscFlags != 0)
        {
            ComPtr<IDXGIResource> resource;
            if (SUCCEEDED(color_texture_.As(&resource)))
            {
                resource->GetSharedHandle(&shared_handle);
            }
        }
        if (shared_handle)
        {
            ComPtr<IDirect3DDevice9Ex> ex_device;
            if (SUCCEEDED(display_device_->QueryInterface(IID_PPV_ARGS(&ex_device))))
            {
                HANDLE handle = shared_handle;
                const HRESULT shared_result = ex_device->CreateTexture(
                    static_cast<UINT>(width), static_cast<UINT>(height), 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
                    &display_texture_, &handle);
                shared_display_ = SUCCEEDED(shared_result);
            }
        }
        if (!shared_display_)
        {
            result = display_device_->CreateTexture(
                static_cast<UINT>(width), static_cast<UINT>(height), 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &display_texture_,
                nullptr);
            if (FAILED(result))
            {
                error = "could not create the Direct3D 9 preview bridge texture " + hresult_text(result);
                return false;
            }
        }

        D3D11_TEXTURE2D_DESC post_desc = color_desc;
        post_desc.MiscFlags = 0;
        result = device_->CreateTexture2D(&post_desc, nullptr, &post_texture_a_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 post target A " + hresult_text(result);
            return false;
        }
        result = device_->CreateRenderTargetView(post_texture_a_.Get(), nullptr, &post_rtv_a_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 post view A " + hresult_text(result);
            return false;
        }
        result = device_->CreateShaderResourceView(post_texture_a_.Get(), nullptr, &post_srv_a_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 post resource A " + hresult_text(result);
            return false;
        }
        result = device_->CreateTexture2D(&post_desc, nullptr, &post_texture_b_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 post target B " + hresult_text(result);
            return false;
        }
        result = device_->CreateRenderTargetView(post_texture_b_.Get(), nullptr, &post_rtv_b_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 post view B " + hresult_text(result);
            return false;
        }
        result = device_->CreateShaderResourceView(post_texture_b_.Get(), nullptr, &post_srv_b_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 post resource B " + hresult_text(result);
            return false;
        }
        post_active_ = false;
        post_target_b_ = false;
        post_source_ = nullptr;
        last_presented_ = nullptr;

        width_ = width;
        height_ = height;
        return true;
    }

    bool D3D11Preview::create_pipeline(std::string& error)
    {
        ComPtr<ID3DBlob> vertex_blob;
        ComPtr<ID3DBlob> pixel_blob;
        if (!compile_stage(kVertexShaderSource, "vs_main", "vs_4_0", vertex_blob, error)
            || !compile_stage(kPixelShaderSource, "ps_main", "ps_4_0", pixel_blob, error))
        {
            return false;
        }

        HRESULT result = device_->CreateVertexShader(vertex_blob->GetBufferPointer(), vertex_blob->GetBufferSize(), nullptr, &vertex_shader_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 preview vertex shader " + hresult_text(result);
            return false;
        }
        result = device_->CreatePixelShader(pixel_blob->GetBufferPointer(), pixel_blob->GetBufferSize(), nullptr, &pixel_shader_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 preview pixel shader " + hresult_text(result);
            return false;
        }

        const D3D11_INPUT_ELEMENT_DESC layout[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        result = device_->CreateInputLayout(
            layout, static_cast<UINT>(sizeof(layout) / sizeof(layout[0])), vertex_blob->GetBufferPointer(), vertex_blob->GetBufferSize(),
            &input_layout_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 preview input layout " + hresult_text(result);
            return false;
        }

        ComPtr<ID3DBlob> screen_blob;
        if (!compile_stage(kScreenVertexShaderSource, "vs_main", "vs_4_0", screen_blob, error))
        {
            return false;
        }
        result = device_->CreateVertexShader(screen_blob->GetBufferPointer(), screen_blob->GetBufferSize(), nullptr, &screen_vertex_shader_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 screen vertex shader " + hresult_text(result);
            return false;
        }
        ShaderEntry screen_entry;
        const uint8_t* screen_bytes = static_cast<const uint8_t*>(screen_blob->GetBufferPointer());
        screen_entry.bytecode.assign(screen_bytes, screen_bytes + screen_blob->GetBufferSize());
        if (!build_input_layout(screen_entry, screen_input_layout_, error))
        {
            return false;
        }

        D3D11_BUFFER_DESC camera_desc{};
        camera_desc.ByteWidth = sizeof(float) * 16;
        camera_desc.Usage = D3D11_USAGE_DYNAMIC;
        camera_desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        camera_desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        result = device_->CreateBuffer(&camera_desc, nullptr, &camera_buffer_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 preview constant buffer " + hresult_text(result);
            return false;
        }

        D3D11_DEPTH_STENCIL_DESC depth_desc{};
        depth_desc.DepthEnable = TRUE;
        depth_desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        depth_desc.DepthFunc = D3D11_COMPARISON_LESS;
        result = device_->CreateDepthStencilState(&depth_desc, &depth_state_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 preview depth state " + hresult_text(result);
            return false;
        }

        D3D11_RASTERIZER_DESC raster_desc{};
        raster_desc.FillMode = D3D11_FILL_SOLID;
        raster_desc.CullMode = D3D11_CULL_NONE;
        raster_desc.DepthClipEnable = TRUE;
        result = device_->CreateRasterizerState(&raster_desc, &raster_state_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 preview rasterizer state " + hresult_text(result);
            return false;
        }

        D3D11_BUFFER_DESC register_desc{};
        register_desc.Usage = D3D11_USAGE_DYNAMIC;
        register_desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        register_desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        register_desc.ByteWidth = static_cast<UINT>(sizeof(Vec4) * 256);
        result = device_->CreateBuffer(&register_desc, nullptr, &vertex_register_buffer_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 vertex register buffer " + hresult_text(result);
            return false;
        }
        register_desc.ByteWidth = static_cast<UINT>(sizeof(Vec4) * 224);
        result = device_->CreateBuffer(&register_desc, nullptr, &pixel_register_buffer_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 pixel register buffer " + hresult_text(result);
            return false;
        }

        register_desc.ByteWidth = static_cast<UINT>(sizeof(int) * 4 * 256);
        result = device_->CreateBuffer(&register_desc, nullptr, &vertex_int_buffer_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 vertex integer register buffer " + hresult_text(result);
            return false;
        }
        register_desc.ByteWidth = static_cast<UINT>(sizeof(int) * 4 * 224);
        result = device_->CreateBuffer(&register_desc, nullptr, &pixel_int_buffer_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 pixel integer register buffer " + hresult_text(result);
            return false;
        }
        register_desc.ByteWidth = static_cast<UINT>(sizeof(uint32_t) * 4 * 256);
        result = device_->CreateBuffer(&register_desc, nullptr, &vertex_bool_buffer_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 vertex boolean register buffer " + hresult_text(result);
            return false;
        }
        register_desc.ByteWidth = static_cast<UINT>(sizeof(uint32_t) * 4 * 224);
        result = device_->CreateBuffer(&register_desc, nullptr, &pixel_bool_buffer_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 pixel boolean register buffer " + hresult_text(result);
            return false;
        }

        D3D11_TEXTURE2D_DESC white_desc{};
        white_desc.Width = 1;
        white_desc.Height = 1;
        white_desc.MipLevels = 1;
        white_desc.ArraySize = 1;
        white_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        white_desc.SampleDesc.Count = 1;
        white_desc.Usage = D3D11_USAGE_DEFAULT;
        white_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        const uint32_t white_pixel = 0xFFFFFFFFu;
        D3D11_SUBRESOURCE_DATA white_data{};
        white_data.pSysMem = &white_pixel;
        white_data.SysMemPitch = 4;
        ComPtr<ID3D11Texture2D> white_texture;
        result = device_->CreateTexture2D(&white_desc, &white_data, &white_texture);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 default texture " + hresult_text(result);
            return false;
        }
        result = device_->CreateShaderResourceView(white_texture.Get(), nullptr, &white_view_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 default texture view " + hresult_text(result);
            return false;
        }

        D3D11_SAMPLER_DESC sampler_desc{};
        sampler_desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sampler_desc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        sampler_desc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        sampler_desc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sampler_desc.MaxLOD = D3D11_FLOAT32_MAX;
        result = device_->CreateSamplerState(&sampler_desc, &default_sampler_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 default sampler " + hresult_text(result);
            return false;
        }

        ComPtr<ID3DBlob> background_blob;
        ComPtr<ID3DBlob> water_blob;
        if (!compile_stage(kBackgroundPixelShaderSource, "ps_main", "ps_4_0", background_blob, error)
            || !compile_stage(kWaterPixelShaderSource, "ps_main", "ps_4_0", water_blob, error))
        {
            return false;
        }
        result = device_->CreatePixelShader(
            background_blob->GetBufferPointer(), background_blob->GetBufferSize(), nullptr, &background_pixel_shader_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 background shader " + hresult_text(result);
            return false;
        }
        result = device_->CreatePixelShader(water_blob->GetBufferPointer(), water_blob->GetBufferSize(), nullptr, &water_pixel_shader_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 water shader " + hresult_text(result);
            return false;
        }

        D3D11_BUFFER_DESC fullscreen_desc{};
        fullscreen_desc.ByteWidth = static_cast<UINT>(sizeof(Vec4) * 2);
        fullscreen_desc.Usage = D3D11_USAGE_DYNAMIC;
        fullscreen_desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        fullscreen_desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        result = device_->CreateBuffer(&fullscreen_desc, nullptr, &fullscreen_buffer_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 fullscreen constant buffer " + hresult_text(result);
            return false;
        }

        Mesh quad = build_screen_quad();
        D3D11_BUFFER_DESC vertex_desc{};
        vertex_desc.ByteWidth = static_cast<UINT>(quad.vertices.size() * sizeof(MeshVertex));
        vertex_desc.Usage = D3D11_USAGE_IMMUTABLE;
        vertex_desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vertex_data{};
        vertex_data.pSysMem = quad.vertices.data();
        result = device_->CreateBuffer(&vertex_desc, &vertex_data, &background_vertex_buffer_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 fullscreen vertex buffer " + hresult_text(result);
            return false;
        }
        D3D11_BUFFER_DESC index_desc{};
        index_desc.ByteWidth = static_cast<UINT>(quad.indices.size() * sizeof(uint32_t));
        index_desc.Usage = D3D11_USAGE_IMMUTABLE;
        index_desc.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA index_data{};
        index_data.pSysMem = quad.indices.data();
        result = device_->CreateBuffer(&index_desc, &index_data, &background_index_buffer_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 fullscreen index buffer " + hresult_text(result);
            return false;
        }
        background_index_count_ = static_cast<UINT>(quad.indices.size());

        D3D11_DEPTH_STENCIL_DESC no_depth{};
        no_depth.DepthEnable = FALSE;
        result = device_->CreateDepthStencilState(&no_depth, &background_depth_state_);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 fullscreen depth state " + hresult_text(result);
            return false;
        }

        pipeline_ready_ = true;
        return true;
    }

    bool D3D11Preview::resize(int width, int height, std::string& error)
    {
        if (!device_)
        {
            error = "the Direct3D 11 preview is not initialized";
            return false;
        }
        if (width == width_ && height == height_ && display_texture_)
        {
            return true;
        }
        release_targets();
        return create_targets(width, height, error);
    }

    bool D3D11Preview::upload_mesh(const Mesh& mesh, uint64_t revision)
    {
        if (mesh.vertices.empty() || mesh.indices.empty())
        {
            uploaded_vertices_ = 0;
            uploaded_indices_ = 0;
            uploaded_revision_ = revision;
            uploaded_mesh_ = &mesh;
            return true;
        }

        const uint32_t vertex_count = static_cast<uint32_t>(mesh.vertices.size());
        const uint32_t index_count = static_cast<uint32_t>(mesh.indices.size());
        const UINT stride = static_cast<UINT>(sizeof(MeshVertex));

        if (!vertex_buffer_ || vertex_count > vertex_capacity_)
        {
            vertex_buffer_.Reset();
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = vertex_count * stride;
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(device_->CreateBuffer(&desc, nullptr, &vertex_buffer_)))
            {
                return false;
            }
            vertex_capacity_ = vertex_count;
        }
        if (!index_buffer_ || index_count > index_capacity_)
        {
            index_buffer_.Reset();
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = index_count * static_cast<UINT>(sizeof(uint32_t));
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.BindFlags = D3D11_BIND_INDEX_BUFFER;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(device_->CreateBuffer(&desc, nullptr, &index_buffer_)))
            {
                return false;
            }
            index_capacity_ = index_count;
        }

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context_->Map(vertex_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            return false;
        }
        std::memcpy(mapped.pData, mesh.vertices.data(), static_cast<size_t>(vertex_count) * stride);
        context_->Unmap(vertex_buffer_.Get(), 0);

        if (FAILED(context_->Map(index_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            return false;
        }
        std::memcpy(mapped.pData, mesh.indices.data(), static_cast<size_t>(index_count) * sizeof(uint32_t));
        context_->Unmap(index_buffer_.Get(), 0);

        uploaded_vertices_ = vertex_count;
        uploaded_indices_ = index_count;
        uploaded_revision_ = revision;
        uploaded_mesh_ = &mesh;
        return true;
    }

    bool D3D11Preview::ensure_vertex_shader(const ShaderLibrary& library, const std::string& logical, std::string& error)
    {
        const ShaderEntry* entry = library.find(logical);
        if (!entry || !entry->compiled || entry->bytecode.empty())
        {
            error = "vertex shader \"" + logical + "\" is not compiled";
            return false;
        }
        VertexBinding& binding = vertex_cache_[logical];
        if (binding.shader && binding.compiled_at == entry->compiled_at)
        {
            return true;
        }
        binding.shader.Reset();
        binding.layout.Reset();
        const HRESULT result = device_->CreateVertexShader(entry->bytecode.data(), entry->bytecode.size(), nullptr, &binding.shader);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 vertex shader \"" + logical + "\": " + hresult_text(result);
            return false;
        }
        if (!build_input_layout(*entry, binding.layout, error))
        {
            binding.shader.Reset();
            return false;
        }
        binding.compiled_at = entry->compiled_at;
        return true;
    }

    bool D3D11Preview::ensure_pixel_shader(const ShaderLibrary& library, const std::string& logical, std::string& error)
    {
        const ShaderEntry* entry = library.find(logical);
        if (!entry || !entry->compiled || entry->bytecode.empty())
        {
            error = "pixel shader \"" + logical + "\" is not compiled";
            return false;
        }
        PixelBinding& binding = pixel_cache_[logical];
        if (binding.shader && binding.compiled_at == entry->compiled_at)
        {
            return true;
        }
        binding.shader.Reset();
        const HRESULT result = device_->CreatePixelShader(entry->bytecode.data(), entry->bytecode.size(), nullptr, &binding.shader);
        if (FAILED(result))
        {
            error = "could not create the Direct3D 11 pixel shader \"" + logical + "\": " + hresult_text(result);
            return false;
        }
        binding.compiled_at = entry->compiled_at;
        return true;
    }

    bool D3D11Preview::build_input_layout(const ShaderEntry& entry, ComPtr<ID3D11InputLayout>& layout, std::string& error)
    {
        ComPtr<ID3D11ShaderReflection> reflector;
        const HRESULT reflect_result = D3DReflect(
            entry.bytecode.data(), entry.bytecode.size(), __uuidof(ID3D11ShaderReflection), reinterpret_cast<void**>(reflector.GetAddressOf()));
        if (FAILED(reflect_result) || !reflector)
        {
            error = "could not reflect the vertex shader input signature";
            return false;
        }

        D3D11_SHADER_DESC desc{};
        if (FAILED(reflector->GetDesc(&desc)))
        {
            error = "could not read the vertex shader description";
            return false;
        }

        std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
        elements.reserve(desc.InputParameters);
        for (UINT index = 0; index < desc.InputParameters; ++index)
        {
            D3D11_SIGNATURE_PARAMETER_DESC param{};
            if (FAILED(reflector->GetInputParameterDesc(index, &param)) || !param.SemanticName)
            {
                continue;
            }
            const std::string semantic = param.SemanticName;
            D3D11_INPUT_ELEMENT_DESC element{};
            element.SemanticName = param.SemanticName;
            element.SemanticIndex = param.SemanticIndex;
            element.InputSlot = 0;
            element.InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA;
            element.InstanceDataStepRate = 0;
            if (semantic == "POSITION")
            {
                element.Format = DXGI_FORMAT_R32G32B32_FLOAT;
                element.AlignedByteOffset = 0;
            }
            else if (semantic == "NORMAL")
            {
                element.Format = DXGI_FORMAT_R32G32B32_FLOAT;
                element.AlignedByteOffset = 12;
            }
            else if (semantic == "TEXCOORD")
            {
                element.Format = DXGI_FORMAT_R32G32_FLOAT;
                element.AlignedByteOffset = 24;
            }
            else if (semantic == "COLOR")
            {
                element.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                element.AlignedByteOffset = 32;
            }
            else
            {
                error = "vertex shader input \"" + semantic + std::to_string(param.SemanticIndex) + "\" is not provided by the mesh";
                return false;
            }
            elements.push_back(element);
        }

        if (elements.empty())
        {
            error = "vertex shader declares no mesh inputs";
            return false;
        }

        const HRESULT result = device_->CreateInputLayout(
            elements.data(), static_cast<UINT>(elements.size()), entry.bytecode.data(), entry.bytecode.size(), &layout);
        if (FAILED(result))
        {
            error = "could not create the vertex input layout " + hresult_text(result);
            return false;
        }
        return true;
    }

    bool D3D11Preview::ensure_screen_vertex(const ShaderEntry& pixel, ScreenBinding& binding, std::string& error)
    {
        ComPtr<ID3D11ShaderReflection> reflector;
        const HRESULT reflect_result = D3DReflect(
            pixel.bytecode.data(), pixel.bytecode.size(), __uuidof(ID3D11ShaderReflection), reinterpret_cast<void**>(reflector.GetAddressOf()));
        if (FAILED(reflect_result) || !reflector)
        {
            error = "could not reflect the post pixel shader input signature";
            return false;
        }
        D3D11_SHADER_DESC desc{};
        if (FAILED(reflector->GetDesc(&desc)))
        {
            error = "could not read the post pixel shader description";
            return false;
        }

        struct Input
        {
            std::string semantic;
            UINT index = 0;
            UINT reg = 0;
            std::string type;
            std::string assignment;
        };

        std::vector<Input> inputs;
        std::string key;
        for (UINT index = 0; index < desc.InputParameters; ++index)
        {
            D3D11_SIGNATURE_PARAMETER_DESC param{};
            if (FAILED(reflector->GetInputParameterDesc(index, &param)) || !param.SemanticName)
            {
                continue;
            }
            Input input;
            input.semantic = param.SemanticName;
            input.index = param.SemanticIndex;
            input.reg = param.Register;

            int components = 0;
            for (int bit = 0; bit < 4; ++bit)
            {
                if (param.Mask & (1u << bit))
                {
                    ++components;
                }
            }
            const char* base = "float";
            if (param.ComponentType == D3D_REGISTER_COMPONENT_SINT32)
            {
                base = "int";
            }
            else if (param.ComponentType == D3D_REGISTER_COMPONENT_UINT32)
            {
                base = "uint";
            }
            if (input.semantic == "SV_POSITION")
            {
                base = "float";
                components = 4;
            }
            if (components <= 0)
            {
                components = 1;
            }
            input.type = components == 1 ? std::string(base) : std::string(base) + std::to_string(components);

            if (input.semantic == "SV_POSITION")
            {
                input.assignment = "float4(input.position, 1.0f)";
            }
            else if (input.semantic == "TEXCOORD")
            {
                switch (components)
                {
                    case 1:
                        input.assignment = "input.uv.x";
                        break;
                    case 3:
                        input.assignment = "float3(input.uv, 0.0f)";
                        break;
                    case 4:
                        input.assignment = "float4(input.uv, 0.0f, 1.0f)";
                        break;
                    default:
                        input.assignment = "input.uv";
                        break;
                }
            }
            else if (input.semantic == "COLOR")
            {
                input.assignment = components == 4 ? "input.color" : std::string("(") + input.type + ")input.color";
            }
            else if (input.semantic == "NORMAL")
            {
                input.assignment = components == 3 ? "input.normal" : std::string("(") + input.type + ")input.normal";
            }
            else if (input.semantic.rfind("SV_", 0) == 0)
            {
                error = "post pixel shader system input \"" + input.semantic + "\" is not supported by the built-in screen vertex shader";
                return false;
            }
            else
            {
                input.assignment = std::string("(") + input.type + ")0";
            }

            key += input.semantic;
            key += std::to_string(input.index);
            key += ":" + std::to_string(input.reg) + ":";
            key += input.type;
            key += ";";
            inputs.push_back(std::move(input));
        }

        bool has_position = false;
        UINT max_register = 0;
        for (const Input& input : inputs)
        {
            has_position = has_position || input.semantic == "SV_POSITION";
            max_register = std::max(max_register, input.reg);
        }
        if (!has_position && !inputs.empty())
        {
            Input position;
            position.semantic = "SV_POSITION";
            position.reg = max_register + 1;
            position.type = "float4";
            position.assignment = "float4(input.position, 1.0f)";
            key += "SV_POSITION" + std::to_string(position.reg) + ":float4;";
            inputs.push_back(std::move(position));
        }

        auto cached = screen_cache_.find(key);
        if (cached != screen_cache_.end() && cached->second.shader && cached->second.layout)
        {
            binding = cached->second;
            return true;
        }

        std::sort(inputs.begin(), inputs.end(), [](const Input& left, const Input& right) { return left.reg < right.reg; });

        std::string source;
        if (inputs.empty())
        {
            source = "struct VS_INPUT\n{\n    float3 position : POSITION;\n};\n\n"
                     "struct VS_OUTPUT\n{\n    float4 position : SV_POSITION;\n};\n\n"
                     "VS_OUTPUT vs_main(VS_INPUT input)\n{\n    VS_OUTPUT output;\n"
                     "    output.position = float4(input.position, 1.0f);\n    return output;\n}\n";
        }
        else
        {
            source += "struct VS_INPUT\n{\n    float3 position : POSITION;\n    float2 uv : TEXCOORD0;\n    float3 normal : "
                      "NORMAL;\n    float4 color : COLOR0;\n};\n\n";
            source += "struct VS_OUTPUT\n{\n";
            for (const Input& input : inputs)
            {
                std::string semantic = input.semantic;
                if (semantic.rfind("SV_", 0) != 0)
                {
                    semantic += std::to_string(input.index);
                }
                source += "    " + input.type + " v" + std::to_string(input.reg) + " : " + semantic + ";\n";
            }
            source += "};\n\nVS_OUTPUT vs_main(VS_INPUT input)\n{\n    VS_OUTPUT output;\n";
            for (const Input& input : inputs)
            {
                source += "    output.v" + std::to_string(input.reg) + " = " + input.assignment + ";\n";
            }
            source += "    return output;\n}\n";
        }

        ComPtr<ID3DBlob> blob;
        if (!compile_stage(source.c_str(), "vs_main", "vs_4_0", blob, error))
        {
            return false;
        }
        ScreenBinding created;
        HRESULT result = device_->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &created.shader);
        if (FAILED(result))
        {
            error = "could not create the post screen vertex shader " + hresult_text(result);
            return false;
        }
        ShaderEntry screen_entry;
        const uint8_t* bytes = static_cast<const uint8_t*>(blob->GetBufferPointer());
        screen_entry.bytecode.assign(bytes, bytes + blob->GetBufferSize());
        if (!build_input_layout(screen_entry, created.layout, error))
        {
            return false;
        }
        binding = created;
        screen_cache_[key] = std::move(created);
        return true;
    }

    void D3D11Preview::bind_common_state()
    {
        ID3D11RenderTargetView* targets[] = { color_rtv_.Get() };
        context_->OMSetRenderTargets(1, targets, depth_dsv_.Get());
        D3D11_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(width_);
        viewport.Height = static_cast<float>(height_);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        context_->RSSetViewports(1, &viewport);
        context_->OMSetDepthStencilState(depth_state_.Get(), 0);
        context_->RSSetState(raster_state_.Get());
        context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }

    void D3D11Preview::sync_texture_cache(const TextureLibrary& textures)
    {
        const uint64_t revision = textures.revision();
        if (revision != texture_revision_)
        {
            texture_cache_.clear();
            texture_revision_ = revision;
        }
    }

    ID3D11ShaderResourceView* D3D11Preview::texture_view(const TextureLibrary& textures, const std::string& id, bool srgb)
    {
        if (id.empty())
        {
            return white_view_.Get();
        }
        auto cached = texture_cache_.find(id);
        if (cached == texture_cache_.end())
        {
            const TextureInfo* info = textures.find(id);
            IDirect3DTexture9* source = info ? (info->staging ? info->staging.Get() : info->texture.Get()) : nullptr;
            if (!source)
            {
                return white_view_.Get();
            }
            D3DSURFACE_DESC surface{};
            if (FAILED(source->GetLevelDesc(0, &surface)) || surface.Format != D3DFMT_A8R8G8B8)
            {
                return white_view_.Get();
            }
            D3DLOCKED_RECT locked{};
            if (FAILED(source->LockRect(0, &locked, nullptr, D3DLOCK_READONLY)))
            {
                return white_view_.Get();
            }
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = surface.Width;
            desc.Height = surface.Height;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_B8G8R8A8_TYPELESS;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA data{};
            data.pSysMem = locked.pBits;
            data.SysMemPitch = static_cast<UINT>(locked.Pitch);
            ComPtr<ID3D11Texture2D> texture;
            const HRESULT create_result = device_->CreateTexture2D(&desc, &data, &texture);
            source->UnlockRect(0);
            if (FAILED(create_result))
            {
                return white_view_.Get();
            }
            TextureEntry entry;
            entry.texture = texture;
            entry.width = static_cast<int>(surface.Width);
            entry.height = static_cast<int>(surface.Height);
            D3D11_SHADER_RESOURCE_VIEW_DESC view_desc{};
            view_desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            view_desc.Texture2D.MipLevels = 1;
            if (FAILED(device_->CreateShaderResourceView(texture.Get(), &view_desc, &entry.view)))
            {
                return white_view_.Get();
            }
            cached = texture_cache_.emplace(id, std::move(entry)).first;
        }

        TextureEntry& entry = cached->second;
        if (!srgb)
        {
            return entry.view ? entry.view.Get() : white_view_.Get();
        }
        if (!entry.view_srgb)
        {
            D3D11_SHADER_RESOURCE_VIEW_DESC view_desc{};
            view_desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
            view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            view_desc.Texture2D.MipLevels = 1;
            if (FAILED(device_->CreateShaderResourceView(entry.texture.Get(), &view_desc, &entry.view_srgb)))
            {
                return entry.view ? entry.view.Get() : white_view_.Get();
            }
        }
        return entry.view_srgb.Get();
    }

    ID3D11SamplerState* D3D11Preview::sampler_for_state(int index, const SamplerState& state)
    {
        SamplerEntry& entry = sampler_cache_[index];
        if (entry.sampler && entry.state == state)
        {
            return entry.sampler.Get();
        }
        D3D11_SAMPLER_DESC desc{};
        switch (state.filter)
        {
            case Point:
                desc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
                break;
            case Anisotropic:
                desc.Filter = D3D11_FILTER_ANISOTROPIC;
                break;
            case Linear:
            default:
                desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
                break;
        }
        auto address = [](TextureAddress value) {
            switch (value)
            {
                case Clamp:
                    return D3D11_TEXTURE_ADDRESS_CLAMP;
                case Mirror:
                    return D3D11_TEXTURE_ADDRESS_MIRROR;
                case Border:
                    return D3D11_TEXTURE_ADDRESS_BORDER;
                case Wrap:
                default:
                    return D3D11_TEXTURE_ADDRESS_WRAP;
            }
        };
        desc.AddressU = address(state.address_u);
        desc.AddressV = address(state.address_v);
        desc.AddressW = address(state.address_w);
        desc.MipLODBias = state.lod_bias;
        desc.MaxAnisotropy = static_cast<UINT>(std::max(state.max_anisotropy, 1));
        desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
        desc.BorderColor[0] = state.border_color[0];
        desc.BorderColor[1] = state.border_color[1];
        desc.BorderColor[2] = state.border_color[2];
        desc.BorderColor[3] = state.border_color[3];
        desc.MinLOD = state.min_lod;
        desc.MaxLOD = state.max_lod > 0.0f ? state.max_lod : D3D11_FLOAT32_MAX;
        entry.sampler.Reset();
        if (FAILED(device_->CreateSamplerState(&desc, &entry.sampler)))
        {
            return default_sampler_.Get();
        }
        entry.state = state;
        return entry.sampler.Get();
    }

    void D3D11Preview::apply_render_state(const RenderState& state)
    {
        StateEntry* entry = nullptr;
        for (StateEntry& candidate : state_cache_)
        {
            if (candidate.state == state)
            {
                entry = &candidate;
                break;
            }
        }
        if (!entry)
        {
            if (state_cache_.size() >= 16)
            {
                state_cache_.clear();
            }
            StateEntry created;
            created.state = state;

            D3D11_BLEND_DESC blend{};
            blend.RenderTarget[0].BlendEnable = state.blend != BlendMode::Opaque;
            blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
            blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
            blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
            blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
            blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            if (state.blend == BlendMode::Alpha)
            {
                blend.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
                blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            }
            else if (state.blend == BlendMode::Additive)
            {
                blend.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
                blend.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
            }
            else if (state.blend == BlendMode::Premultiplied)
            {
                blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
                blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            }
            else
            {
                blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
                blend.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
            }
            device_->CreateBlendState(&blend, &created.blend);

            D3D11_RASTERIZER_DESC raster{};
            raster.FillMode = state.wireframe ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID;
            raster.CullMode = state.cull == CullMode::Back ? D3D11_CULL_BACK : (state.cull == CullMode::Front ? D3D11_CULL_FRONT : D3D11_CULL_NONE);
            raster.FrontCounterClockwise = FALSE;
            raster.DepthClipEnable = TRUE;
            device_->CreateRasterizerState(&raster, &created.raster);

            D3D11_DEPTH_STENCIL_DESC depth{};
            depth.DepthEnable = state.depth_test;
            depth.DepthWriteMask = state.depth_write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
            depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
            device_->CreateDepthStencilState(&depth, &created.depth);

            state_cache_.push_back(std::move(created));
            entry = &state_cache_.back();
        }

        context_->OMSetBlendState(entry->blend.Get(), nullptr, 0xFFFFFFFFu);
        context_->RSSetState(entry->raster.Get());
        context_->OMSetDepthStencilState(entry->depth.Get(), 0);
    }

    void D3D11Preview::draw_fullscreen(ID3D11PixelShader* shader, const Vec4* constants, int count)
    {
        if (!available() || !pipeline_ready_ || !shader || !background_vertex_buffer_ || !screen_vertex_shader_ || !screen_input_layout_)
        {
            return;
        }
        ID3D11RenderTargetView* targets[] = { color_rtv_.Get() };
        context_->OMSetRenderTargets(1, targets, nullptr);
        context_->OMSetDepthStencilState(background_depth_state_.Get(), 0);
        context_->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
        context_->RSSetState(raster_state_.Get());
        D3D11_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(width_);
        viewport.Height = static_cast<float>(height_);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        context_->RSSetViewports(1, &viewport);
        context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context_->IASetInputLayout(screen_input_layout_.Get());
        UINT stride = static_cast<UINT>(sizeof(MeshVertex));
        UINT offset = 0;
        ID3D11Buffer* vertex_buffers[] = { background_vertex_buffer_.Get() };
        context_->IASetVertexBuffers(0, 1, vertex_buffers, &stride, &offset);
        context_->IASetIndexBuffer(background_index_buffer_.Get(), DXGI_FORMAT_R32_UINT, 0);
        context_->VSSetShader(screen_vertex_shader_.Get(), nullptr, 0);
        context_->PSSetShader(shader, nullptr, 0);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(context_->Map(fullscreen_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            std::memcpy(mapped.pData, constants, sizeof(Vec4) * static_cast<size_t>(count));
            context_->Unmap(fullscreen_buffer_.Get(), 0);
        }
        ID3D11Buffer* constant_buffers[] = { fullscreen_buffer_.Get() };
        context_->VSSetConstantBuffers(0, 1, constant_buffers);
        context_->PSSetConstantBuffers(0, 1, constant_buffers);
        ID3D11ShaderResourceView* no_views[1] = { nullptr };
        context_->PSSetShaderResources(0, 1, no_views);
        context_->DrawIndexed(background_index_count_, 0, 0);
    }

    void D3D11Preview::draw_background(const Vec3& horizon)
    {
        const Vec4 constants[2] = {
            Vec4(horizon.x * 0.5f, horizon.y * 0.5f, horizon.z * 0.5f, 1.0f),
            Vec4(horizon.x, horizon.y, horizon.z, 1.0f),
        };
        draw_fullscreen(background_pixel_shader_.Get(), constants, 2);
    }

    void D3D11Preview::draw_water(double time, float aspect)
    {
        const float aspect_ratio = aspect > 0.0f ? aspect : (height_ > 0 ? static_cast<float>(width_) / static_cast<float>(height_) : 1.0f);
        const Vec4 constants[1] = { Vec4(static_cast<float>(time), aspect_ratio, 0.0f, 1.0f) };
        draw_fullscreen(water_pixel_shader_.Get(), constants, 1);
    }

    bool D3D11Preview::begin_scene(const Vec3& clear_color)
    {
        if (!available() || !pipeline_ready_)
        {
            return false;
        }
        const float clear[4] = { clear_color.x, clear_color.y, clear_color.z, 1.0f };
        context_->ClearRenderTargetView(color_rtv_.Get(), clear);
        context_->ClearDepthStencilView(depth_dsv_.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        return true;
    }

    bool D3D11Preview::render_pass(
        const ShaderLibrary& library, const TextureLibrary& textures, const Mesh& mesh, uint64_t revision, const std::string& vertex_logical,
        const std::string& pixel_logical, const std::array<Vec4, 256>& vertex_registers, const std::array<Vec4, 224>& pixel_registers,
        const std::map<int, std::string>& samplers, const std::map<int, SamplerState>& sampler_states, const RenderState& state, std::string& error,
        bool post_mode, const StageExtras& extras)
    {
        if (!available() || !pipeline_ready_)
        {
            error = "the Direct3D 11 preview is not ready";
            return false;
        }
        ID3D11ShaderResourceView* scene_source = post_mode ? color_srv_.Get() : nullptr;
        ID3D11ShaderResourceView* previous_source = post_mode ? post_source_ : nullptr;
        ID3D11ShaderResourceView* depth_source = post_mode ? depth_srv_.Get() : nullptr;
        if (device_->GetDeviceRemovedReason() != S_OK)
        {
            device_removed_ = true;
            error = "the Direct3D 11 device was removed";
            return false;
        }
        sync_texture_cache(textures);
        if (!vertex_logical.empty() && !ensure_vertex_shader(library, vertex_logical, error))
        {
            return false;
        }
        if (!ensure_pixel_shader(library, pixel_logical, error))
        {
            return false;
        }
        const bool builtin_screen_vertex = vertex_logical.empty();
        ScreenBinding screen_binding;
        if (builtin_screen_vertex)
        {
            if (!post_mode)
            {
                error = "a post pass requires the built-in screen vertex shader";
                return false;
            }
            const ShaderEntry* pixel_entry = library.find(pixel_logical);
            if (!pixel_entry)
            {
                error = "post pixel shader \"" + pixel_logical + "\" is not loaded";
                return false;
            }
            if (!ensure_screen_vertex(*pixel_entry, screen_binding, error))
            {
                return false;
            }
        }
        if (mesh.vertices.empty() || mesh.indices.empty())
        {
            return true;
        }
        if ((revision != uploaded_revision_ || uploaded_mesh_ != &mesh) && !upload_mesh(mesh, revision))
        {
            error = "could not upload the Direct3D 11 preview mesh";
            return false;
        }
        if (uploaded_indices_ == 0)
        {
            return true;
        }

        ID3D11VertexShader* vertex_shader_object = builtin_screen_vertex ? screen_binding.shader.Get() : vertex_cache_[vertex_logical].shader.Get();
        ID3D11InputLayout* vertex_layout = builtin_screen_vertex ? screen_binding.layout.Get() : vertex_cache_[vertex_logical].layout.Get();
        const PixelBinding& pixel_binding = pixel_cache_[pixel_logical];

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(context_->Map(vertex_register_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            std::memcpy(mapped.pData, vertex_registers.data(), sizeof(Vec4) * 256);
            context_->Unmap(vertex_register_buffer_.Get(), 0);
        }
        if (SUCCEEDED(context_->Map(pixel_register_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            std::memcpy(mapped.pData, pixel_registers.data(), sizeof(Vec4) * 224);
            context_->Unmap(pixel_register_buffer_.Get(), 0);
        }

        auto upload_int = [&](ID3D11Buffer* buffer, const auto* source, size_t count) {
            if (!source || !buffer)
            {
                return;
            }
            if (SUCCEEDED(context_->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
            {
                int* destination = static_cast<int*>(mapped.pData);
                for (size_t index = 0; index < count; ++index)
                {
                    destination[index * 4 + 0] = (*source)[index].x;
                    destination[index * 4 + 1] = (*source)[index].y;
                    destination[index * 4 + 2] = (*source)[index].z;
                    destination[index * 4 + 3] = (*source)[index].w;
                }
                context_->Unmap(buffer, 0);
            }
        };
        auto upload_bool = [&](ID3D11Buffer* buffer, const auto* source, size_t count) {
            if (!source || !buffer)
            {
                return;
            }
            if (SUCCEEDED(context_->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
            {
                uint32_t* destination = static_cast<uint32_t*>(mapped.pData);
                for (size_t index = 0; index < count; ++index)
                {
                    destination[index * 4 + 0] = (*source)[index].x ? 1u : 0u;
                    destination[index * 4 + 1] = (*source)[index].y ? 1u : 0u;
                    destination[index * 4 + 2] = (*source)[index].z ? 1u : 0u;
                    destination[index * 4 + 3] = (*source)[index].w ? 1u : 0u;
                }
                context_->Unmap(buffer, 0);
            }
        };
        upload_int(vertex_int_buffer_.Get(), extras.vertex_int, 256);
        upload_int(pixel_int_buffer_.Get(), extras.pixel_int, 224);
        upload_bool(vertex_bool_buffer_.Get(), extras.vertex_bool, 256);
        upload_bool(pixel_bool_buffer_.Get(), extras.pixel_bool, 224);

        if (post_mode)
        {
            D3D11_VIEWPORT viewport{};
            viewport.Width = static_cast<float>(width_);
            viewport.Height = static_cast<float>(height_);
            viewport.MinDepth = 0.0f;
            viewport.MaxDepth = 1.0f;
            context_->RSSetViewports(1, &viewport);
            context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        }
        else
        {
            bind_common_state();
        }
        apply_render_state(state);
        context_->IASetInputLayout(vertex_layout);
        UINT stride = static_cast<UINT>(sizeof(MeshVertex));
        UINT offset = 0;
        ID3D11Buffer* vertex_buffers[] = { vertex_buffer_.Get() };
        context_->IASetVertexBuffers(0, 1, vertex_buffers, &stride, &offset);
        context_->IASetIndexBuffer(index_buffer_.Get(), DXGI_FORMAT_R32_UINT, 0);
        context_->VSSetShader(vertex_shader_object, nullptr, 0);
        context_->PSSetShader(pixel_binding.shader.Get(), nullptr, 0);
        ID3D11Buffer* vertex_constant_buffers[3] = { vertex_register_buffer_.Get(), vertex_int_buffer_.Get(), vertex_bool_buffer_.Get() };
        ID3D11Buffer* pixel_constant_buffers[3] = { pixel_register_buffer_.Get(), pixel_int_buffer_.Get(), pixel_bool_buffer_.Get() };
        context_->VSSetConstantBuffers(0, 3, vertex_constant_buffers);
        context_->PSSetConstantBuffers(0, 3, pixel_constant_buffers);

        ID3D11ShaderResourceView* vertex_views[4]{};
        ID3D11SamplerState* vertex_sampler_objects[4]{};
        for (int index = 0; index < 4; ++index)
        {
            std::string binding;
            if (extras.vertex_samplers)
            {
                auto found = extras.vertex_samplers->find(index);
                if (found != extras.vertex_samplers->end())
                {
                    binding = found->second;
                }
            }
            vertex_views[index] = binding.empty() ? white_view_.Get() : texture_view(textures, binding, false);
            SamplerState vertex_state{};
            if (extras.vertex_sampler_states)
            {
                auto found = extras.vertex_sampler_states->find(index);
                if (found != extras.vertex_sampler_states->end())
                {
                    vertex_state = found->second;
                }
            }
            vertex_sampler_objects[index] = sampler_for_state(1000 + index, vertex_state);
        }
        context_->VSSetShaderResources(0, 4, vertex_views);
        context_->VSSetSamplers(0, 4, vertex_sampler_objects);

        ID3D11ShaderResourceView* views[16]{};
        ID3D11SamplerState* sampler_objects[16]{};
        for (int index = 0; index < 16; ++index)
        {
            auto sampler_binding = sampler_states.find(index);
            const SamplerState state_value = sampler_binding != sampler_states.end() ? sampler_binding->second : SamplerState{};
            auto texture_binding = samplers.find(index);
            if (texture_binding == samplers.end())
            {
                views[index] = white_view_.Get();
            }
            else if (texture_binding->second == "scene" && scene_source)
            {
                views[index] = scene_source;
            }
            else if ((texture_binding->second == "previous" || texture_binding->second == "input") && previous_source)
            {
                views[index] = previous_source;
            }
            else if (texture_binding->second == "depth" && depth_source)
            {
                views[index] = depth_source;
            }
            else
            {
                views[index] = texture_view(textures, texture_binding->second, state_value.srgb);
            }
            sampler_objects[index] = sampler_for_state(index, state_value);
        }
        context_->PSSetShaderResources(0, 16, views);
        context_->PSSetSamplers(0, 16, sampler_objects);
        context_->DrawIndexed(uploaded_indices_, 0, 0);
        return true;
    }

    bool D3D11Preview::end_scene(std::string& error)
    {
        if (!available())
        {
            error = "the Direct3D 11 preview is not ready";
            return false;
        }
        context_->OMSetRenderTargets(0, nullptr, nullptr);
        return present_to_display(color_texture_.Get(), error);
    }

    bool D3D11Preview::post_available() const
    {
        return post_texture_a_ && post_texture_b_ && post_rtv_a_ && post_rtv_b_ && post_srv_a_ && post_srv_b_;
    }

    bool D3D11Preview::begin_post_chain(std::string& error)
    {
        if (!available() || !post_available())
        {
            error = "the Direct3D 11 post chain is not available";
            return false;
        }
        post_source_ = color_srv_.Get();
        post_current_ = nullptr;
        post_target_b_ = false;
        post_active_ = true;
        return true;
    }

    bool D3D11Preview::begin_post_stage(std::string& error)
    {
        if (!post_active_)
        {
            error = "the Direct3D 11 post chain is not active";
            return false;
        }
        ID3D11RenderTargetView* target = post_target_b_ ? post_rtv_b_.Get() : post_rtv_a_.Get();
        post_current_ = post_target_b_ ? post_texture_b_.Get() : post_texture_a_.Get();
        context_->OMSetRenderTargets(1, &target, nullptr);
        D3D11_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(width_);
        viewport.Height = static_cast<float>(height_);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        context_->RSSetViewports(1, &viewport);
        const float clear[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        context_->ClearRenderTargetView(target, clear);
        return true;
    }

    void D3D11Preview::end_post_stage()
    {
        if (!post_active_)
        {
            return;
        }
        post_source_ = post_target_b_ ? post_srv_b_.Get() : post_srv_a_.Get();
        post_target_b_ = !post_target_b_;
    }

    bool D3D11Preview::end_post_chain(std::string& error)
    {
        if (!post_active_)
        {
            error = "the Direct3D 11 post chain is not active";
            return false;
        }
        post_active_ = false;
        context_->OMSetRenderTargets(0, nullptr, nullptr);
        ID3D11Texture2D* result_texture = post_current_ ? post_current_ : color_texture_.Get();
        return present_to_display(result_texture, error);
    }

    bool D3D11Preview::render_material(
        const ShaderLibrary& library, const TextureLibrary& textures, const Mesh& mesh, uint64_t revision, const std::string& vertex_logical,
        const std::string& pixel_logical, const std::array<Vec4, 256>& vertex_registers, const std::array<Vec4, 224>& pixel_registers,
        const std::map<int, std::string>& samplers, const std::map<int, SamplerState>& sampler_states, const RenderState& state,
        const Vec3& clear_color, std::string& error, const StageExtras& extras)
    {
        if (!begin_scene(clear_color))
        {
            error = "the Direct3D 11 preview is not ready";
            return false;
        }
        if (!render_pass(
                library, textures, mesh, revision, vertex_logical, pixel_logical, vertex_registers, pixel_registers, samplers, sampler_states, state,
                error, false, extras))
        {
            return false;
        }
        return end_scene(error);
    }

    bool D3D11Preview::render(const Mesh& mesh, uint64_t revision, const Mat4& view_projection, const Vec3& clear_color, std::string& error)
    {
        if (!available() || !pipeline_ready_)
        {
            error = "the Direct3D 11 preview is not ready";
            return false;
        }

        const float clear[4] = { clear_color.x, clear_color.y, clear_color.z, 1.0f };
        context_->ClearRenderTargetView(color_rtv_.Get(), clear);
        context_->ClearDepthStencilView(depth_dsv_.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

        if (mesh.vertices.empty() || mesh.indices.empty())
        {
            return present_to_display(color_texture_.Get(), error);
        }

        if ((revision != uploaded_revision_ || uploaded_mesh_ != &mesh) && !upload_mesh(mesh, revision))
        {
            error = "could not upload the Direct3D 11 preview mesh";
            return false;
        }
        if (uploaded_indices_ == 0)
        {
            return present_to_display(color_texture_.Get(), error);
        }

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(context_->Map(camera_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            float* data = static_cast<float*>(mapped.pData);
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    data[row * 4 + column] = view_projection.m[row][column];
                }
            }
            context_->Unmap(camera_buffer_.Get(), 0);
        }

        ID3D11RenderTargetView* targets[] = { color_rtv_.Get() };
        context_->OMSetRenderTargets(1, targets, depth_dsv_.Get());
        D3D11_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(width_);
        viewport.Height = static_cast<float>(height_);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        context_->RSSetViewports(1, &viewport);
        context_->OMSetDepthStencilState(depth_state_.Get(), 0);
        context_->RSSetState(raster_state_.Get());
        context_->IASetInputLayout(input_layout_.Get());
        context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        UINT stride = static_cast<UINT>(sizeof(MeshVertex));
        UINT offset = 0;
        ID3D11Buffer* vertex_buffers[] = { vertex_buffer_.Get() };
        context_->IASetVertexBuffers(0, 1, vertex_buffers, &stride, &offset);
        context_->IASetIndexBuffer(index_buffer_.Get(), DXGI_FORMAT_R32_UINT, 0);
        context_->VSSetShader(vertex_shader_.Get(), nullptr, 0);
        context_->PSSetShader(pixel_shader_.Get(), nullptr, 0);
        ID3D11Buffer* constant_buffers[] = { camera_buffer_.Get() };
        context_->VSSetConstantBuffers(0, 1, constant_buffers);
        context_->DrawIndexed(uploaded_indices_, 0, 0);
        context_->OMSetRenderTargets(0, nullptr, nullptr);

        return present_to_display(color_texture_.Get(), error);
    }

    bool D3D11Preview::present_to_display(ID3D11Texture2D* source, std::string& error)
    {
        if (!device_ || device_->GetDeviceRemovedReason() != S_OK)
        {
            device_removed_ = true;
            error = "the Direct3D 11 device was removed";
            return false;
        }
        if (!source)
        {
            source = color_texture_.Get();
        }
        if (!display_texture_ || !source)
        {
            error = "the Direct3D 11 preview display bridge is not ready";
            return false;
        }

        if (shared_display_)
        {
            if (source != color_texture_.Get())
            {
                context_->CopyResource(color_texture_.Get(), source);
            }
            context_->Flush();
            last_presented_ = source;
            return true;
        }

        if (!staging_texture_)
        {
            error = "the Direct3D 11 preview readback target is not ready";
            return false;
        }

        context_->CopyResource(staging_texture_.Get(), source);
        last_presented_ = source;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const HRESULT result = context_->Map(staging_texture_.Get(), 0, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(result))
        {
            error = "could not read back the Direct3D 11 preview target " + hresult_text(result);
            return false;
        }

        D3DLOCKED_RECT locked{};
        const HRESULT lock_result = display_texture_->LockRect(0, &locked, nullptr, D3DLOCK_DISCARD);
        if (FAILED(lock_result))
        {
            context_->Unmap(staging_texture_.Get(), 0);
            error = "could not lock the Direct3D 9 preview texture " + hresult_text(lock_result);
            return false;
        }

        const uint8_t* pixel_source = static_cast<const uint8_t*>(mapped.pData);
        uint8_t* destination = static_cast<uint8_t*>(locked.pBits);
        const size_t row_bytes = static_cast<size_t>(width_) * 4;
        for (int row = 0; row < height_; ++row)
        {
            std::memcpy(
                destination + static_cast<size_t>(row) * static_cast<size_t>(locked.Pitch),
                pixel_source + static_cast<size_t>(row) * static_cast<size_t>(mapped.RowPitch), row_bytes);
        }
        display_texture_->UnlockRect(0);
        context_->Unmap(staging_texture_.Get(), 0);
        return true;
    }

    bool D3D11Preview::capture(std::vector<uint8_t>& bgra, int& width, int& height, std::string& error)
    {
        if (!available())
        {
            error = "the Direct3D 11 preview is not available";
            return false;
        }

        ID3D11Texture2D* capture_source = last_presented_ ? last_presented_ : color_texture_.Get();
        context_->CopyResource(staging_texture_.Get(), capture_source);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const HRESULT result = context_->Map(staging_texture_.Get(), 0, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(result))
        {
            error = "could not read back the Direct3D 11 preview target " + hresult_text(result);
            return false;
        }

        width = width_;
        height = height_;
        const size_t row_bytes = static_cast<size_t>(width_) * 4;
        bgra.resize(static_cast<size_t>(width_) * static_cast<size_t>(height_) * 4);
        const uint8_t* source = static_cast<const uint8_t*>(mapped.pData);
        for (int row = 0; row < height_; ++row)
        {
            std::memcpy(
                bgra.data() + static_cast<size_t>(row) * row_bytes, source + static_cast<size_t>(row) * static_cast<size_t>(mapped.RowPitch),
                row_bytes);
        }
        context_->Unmap(staging_texture_.Get(), 0);
        return true;
    }
} // namespace psl
