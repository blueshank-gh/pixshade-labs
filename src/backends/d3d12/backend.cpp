#include "backend.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>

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

        constexpr UINT kColorRtv = 0;
        constexpr UINT kPostARtv = 1;
        constexpr UINT kPostBRtv = 2;

        constexpr UINT kWhiteSrv = 0;
        constexpr UINT kColorSrv = 1;
        constexpr UINT kPostASrv = 2;
        constexpr UINT kPostBSrv = 3;
        constexpr UINT kDepthSrv = 4;

        constexpr UINT kTextureSrvBase = 8;
        constexpr UINT kTextureSrvCapacity = 1024;
        constexpr UINT kFrameSrvBase = 4096;
        constexpr UINT kFrameSrvCapacity = 8192;
        constexpr UINT kSrvCapacity = kFrameSrvBase + kFrameSrvCapacity;
        constexpr UINT kSamplerCapacity = 1024;
        constexpr size_t kFrameUploadSize = 16u * 1024u * 1024u;

        UINT align_up(UINT value, UINT alignment)
        {
            return (value + alignment - 1u) & ~(alignment - 1u);
        }

        UINT64 align_up64(UINT64 value, UINT64 alignment)
        {
            return (value + alignment - 1u) & ~(alignment - 1u);
        }

        std::string hresult_text(HRESULT result)
        {
            char buffer[32]{};
            std::snprintf(buffer, sizeof(buffer), "0x%08lX", static_cast<unsigned long>(result));
            return buffer;
        }

        bool compile_stage(const char* source, const char* entry, const char* profile, std::vector<uint8_t>& bytes, std::string& error)
        {
            ComPtr<ID3DBlob> blob;
            ComPtr<ID3DBlob> errors;
            const UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL1;
            const HRESULT result = D3DCompile(
                source, std::strlen(source), "psl_d3d12_preview", nullptr, nullptr, entry, profile, flags, 0, &blob, &errors);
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
            const uint8_t* source_bytes = static_cast<const uint8_t*>(blob->GetBufferPointer());
            bytes.assign(source_bytes, source_bytes + blob->GetBufferSize());
            return true;
        }

        D3D12_HEAP_PROPERTIES heap_properties(D3D12_HEAP_TYPE type)
        {
            D3D12_HEAP_PROPERTIES properties{};
            properties.Type = type;
            properties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
            properties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
            properties.CreationNodeMask = 1;
            properties.VisibleNodeMask = 1;
            return properties;
        }

        D3D12_RESOURCE_DESC texture_description(UINT width, UINT height, DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags)
        {
            D3D12_RESOURCE_DESC description{};
            description.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            description.Alignment = 0;
            description.Width = width;
            description.Height = height;
            description.DepthOrArraySize = 1;
            description.MipLevels = 1;
            description.Format = format;
            description.SampleDesc.Count = 1;
            description.SampleDesc.Quality = 0;
            description.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
            description.Flags = flags;
            return description;
        }

        D3D12_RESOURCE_DESC buffer_description(UINT64 size)
        {
            D3D12_RESOURCE_DESC description{};
            description.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            description.Alignment = 0;
            description.Width = size;
            description.Height = 1;
            description.DepthOrArraySize = 1;
            description.MipLevels = 1;
            description.Format = DXGI_FORMAT_UNKNOWN;
            description.SampleDesc.Count = 1;
            description.SampleDesc.Quality = 0;
            description.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            description.Flags = D3D12_RESOURCE_FLAG_NONE;
            return description;
        }

        D3D12_FILTER sampler_filter(const SamplerState& state)
        {
            switch (state.filter)
            {
                case Point:
                    return D3D12_FILTER_MIN_MAG_MIP_POINT;
                case Anisotropic:
                    return D3D12_FILTER_ANISOTROPIC;
                case Linear:
                default:
                    return D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            }
        }

        D3D12_TEXTURE_ADDRESS_MODE sampler_address(TextureAddress address)
        {
            switch (address)
            {
                case Clamp:
                    return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
                case Mirror:
                    return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
                case Border:
                    return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
                case Wrap:
                default:
                    return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            }
        }

    } // namespace

    bool D3D12Preview::create(IDirect3DDevice9* display_device, int width, int height, std::string& error)
    {
        destroy();
        if (!display_device)
        {
            error = "no Direct3D 9 device is available for the preview bridge";
            return false;
        }
        display_device_ = display_device;
        if (!create_device(error) || !create_command_objects(error) || !create_heaps(error) || !create_root_signature(error)
            || !create_targets(width, height, error) || !create_pipeline_resources(error))
        {
            destroy();
            return false;
        }
        texture_srv_next_ = kTextureSrvBase;
        texture_revision_ = UINT64_MAX;
        texture_reset_pending_ = true;
        return true;
    }

    void D3D12Preview::destroy()
    {
        if (queue_ && fence_ && fence_event_)
        {
            ++fence_value_;
            if (SUCCEEDED(queue_->Signal(fence_.Get(), fence_value_)))
            {
                fence_->SetEventOnCompletion(fence_value_, fence_event_);
                WaitForSingleObject(fence_event_, INFINITE);
            }
        }
        if (list_open_ && command_list_)
        {
            command_list_->Close();
            list_open_ = false;
        }
        pending_uploads_.clear();
        pipeline_cache_.clear();
        texture_cache_.clear();
        screen_cache_.clear();
        post_active_ = false;
        post_current_.Reset();
        post_source_ = 0;
        post_target_b_ = false;
        last_bgra_.clear();
        last_bgra_valid_ = false;
        texture_srv_next_ = 0;
        texture_revision_ = UINT64_MAX;
        texture_reset_pending_ = false;
        frame_srv_cursor_ = 0;
        frame_sampler_cursor_ = 0;
        readback_row_pitch_ = 0;
        readback_size_ = 0;
        release_targets();
        white_texture_.Reset();
        if (frame_upload_map_ && frame_upload_)
        {
            frame_upload_->Unmap(0, nullptr);
        }
        frame_upload_.Reset();
        frame_upload_map_ = nullptr;
        frame_upload_size_ = 0;
        frame_upload_cursor_ = 0;
        zero_vertex_registers_.Reset();
        zero_pixel_registers_.Reset();
        zero_vertex_int_.Reset();
        zero_pixel_int_.Reset();
        zero_vertex_bool_.Reset();
        zero_pixel_bool_.Reset();
        zero_vertex_registers_va_ = 0;
        zero_pixel_registers_va_ = 0;
        zero_vertex_int_va_ = 0;
        zero_pixel_int_va_ = 0;
        zero_vertex_bool_va_ = 0;
        zero_pixel_bool_va_ = 0;
        draw_vertex_address_ = 0;
        draw_index_address_ = 0;
        uploaded_vertices_ = 0;
        uploaded_indices_ = 0;
        fullscreen_vertex_buffer_.Reset();
        fullscreen_index_buffer_.Reset();
        fullscreen_index_count_ = 0;
        scene_vertex_bytes_.clear();
        scene_pixel_bytes_.clear();
        screen_vertex_bytes_.clear();
        background_pixel_bytes_.clear();
        water_pixel_bytes_.clear();
        root_signature_.Reset();
        srv_heap_.Reset();
        sampler_heap_.Reset();
        rtv_heap_.Reset();
        dsv_heap_.Reset();
        srv_increment_ = 0;
        sampler_increment_ = 0;
        rtv_increment_ = 0;
        dsv_increment_ = 0;
        command_list_.Reset();
        allocator_.Reset();
        queue_.Reset();
        fence_.Reset();
        fence_value_ = 0;
        device_.Reset();
        if (fence_event_)
        {
            CloseHandle(fence_event_);
            fence_event_ = nullptr;
        }
        display_device_ = nullptr;
        width_ = 0;
        height_ = 0;
        pipeline_ready_ = false;
        device_removed_ = false;
    }

    void D3D12Preview::release_targets()
    {
        if (fence_ && fence_event_ && fence_value_ > 0)
        {
            fence_->SetEventOnCompletion(fence_value_, fence_event_);
            WaitForSingleObject(fence_event_, INFINITE);
        }
        pending_uploads_.clear();
        display_texture_.Reset();
        readback_.Reset();
        post_texture_b_.Reset();
        post_texture_a_.Reset();
        depth_texture_.Reset();
        color_texture_.Reset();
        color_state_ = D3D12_RESOURCE_STATE_COMMON;
        depth_state_ = D3D12_RESOURCE_STATE_COMMON;
        post_a_state_ = D3D12_RESOURCE_STATE_COMMON;
        post_b_state_ = D3D12_RESOURCE_STATE_COMMON;
        readback_row_pitch_ = 0;
        readback_size_ = 0;
        last_bgra_.clear();
        last_bgra_valid_ = false;
    }

    bool D3D12Preview::create_device(std::string& error)
    {
        ComPtr<IDXGIFactory4> factory;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()))))
        {
            error = "could not create the DXGI factory for Direct3D 12";
            return false;
        }

        auto try_adapter = [&](IDXGIAdapter1* adapter) -> bool {
            if (SUCCEEDED(D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device_.GetAddressOf()))))
            {
                return true;
            }
            device_.Reset();
            return false;
        };

        for (UINT index = 0;; ++index)
        {
            ComPtr<IDXGIAdapter1> adapter;
            if (factory->EnumAdapters1(index, adapter.GetAddressOf()) == DXGI_ERROR_NOT_FOUND)
            {
                break;
            }
            DXGI_ADAPTER_DESC1 description{};
            adapter->GetDesc1(&description);
            if ((description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
            {
                continue;
            }
            if (try_adapter(adapter.Get()))
            {
                return true;
            }
        }

        ComPtr<IDXGIAdapter1> warp;
        if (SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(warp.GetAddressOf()))))
        {
            if (try_adapter(warp.Get()))
            {
                return true;
            }
        }

        if (try_adapter(nullptr))
        {
            return true;
        }

        error = "Direct3D 12 device creation failed";
        return false;
    }

    bool D3D12Preview::create_command_objects(std::string& error)
    {
        D3D12_COMMAND_QUEUE_DESC queue_description{};
        queue_description.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        queue_description.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
        queue_description.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
        queue_description.NodeMask = 0;
        HRESULT result = device_->CreateCommandQueue(&queue_description, IID_PPV_ARGS(queue_.GetAddressOf()));
        if (FAILED(result))
        {
            error = "could not create the Direct3D 12 command queue " + hresult_text(result);
            return false;
        }
        result = device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator_.GetAddressOf()));
        if (FAILED(result))
        {
            error = "could not create the Direct3D 12 command allocator " + hresult_text(result);
            return false;
        }
        result = device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr, IID_PPV_ARGS(command_list_.GetAddressOf()));
        if (FAILED(result))
        {
            error = "could not create the Direct3D 12 command list " + hresult_text(result);
            return false;
        }
        command_list_->Close();
        list_open_ = false;
        result = device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence_.GetAddressOf()));
        if (FAILED(result))
        {
            error = "could not create the Direct3D 12 fence " + hresult_text(result);
            return false;
        }
        fence_event_ = CreateEventEx(nullptr, nullptr, 0, EVENT_ALL_ACCESS);
        if (!fence_event_)
        {
            error = "could not create the Direct3D 12 fence event";
            return false;
        }
        return true;
    }

    bool D3D12Preview::create_heaps(std::string& error)
    {
        D3D12_DESCRIPTOR_HEAP_DESC srv_description{};
        srv_description.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        srv_description.NumDescriptors = kSrvCapacity;
        srv_description.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        HRESULT result = device_->CreateDescriptorHeap(&srv_description, IID_PPV_ARGS(srv_heap_.GetAddressOf()));
        if (FAILED(result))
        {
            error = "could not create the Direct3D 12 resource descriptor heap " + hresult_text(result);
            return false;
        }

        D3D12_DESCRIPTOR_HEAP_DESC sampler_description{};
        sampler_description.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
        sampler_description.NumDescriptors = kSamplerCapacity;
        sampler_description.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        result = device_->CreateDescriptorHeap(&sampler_description, IID_PPV_ARGS(sampler_heap_.GetAddressOf()));
        if (FAILED(result))
        {
            error = "could not create the Direct3D 12 sampler descriptor heap " + hresult_text(result);
            return false;
        }

        D3D12_DESCRIPTOR_HEAP_DESC rtv_description{};
        rtv_description.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtv_description.NumDescriptors = 3;
        rtv_description.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        result = device_->CreateDescriptorHeap(&rtv_description, IID_PPV_ARGS(rtv_heap_.GetAddressOf()));
        if (FAILED(result))
        {
            error = "could not create the Direct3D 12 render target heap " + hresult_text(result);
            return false;
        }

        D3D12_DESCRIPTOR_HEAP_DESC dsv_description{};
        dsv_description.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        dsv_description.NumDescriptors = 1;
        dsv_description.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        result = device_->CreateDescriptorHeap(&dsv_description, IID_PPV_ARGS(dsv_heap_.GetAddressOf()));
        if (FAILED(result))
        {
            error = "could not create the Direct3D 12 depth target heap " + hresult_text(result);
            return false;
        }

        srv_increment_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        sampler_increment_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
        rtv_increment_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        dsv_increment_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        return true;
    }

    bool D3D12Preview::create_root_signature(std::string& error)
    {
        D3D12_DESCRIPTOR_RANGE vs_srv{};
        vs_srv.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        vs_srv.NumDescriptors = 4;
        vs_srv.BaseShaderRegister = 0;
        vs_srv.RegisterSpace = 0;
        vs_srv.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

        D3D12_DESCRIPTOR_RANGE vs_sampler = vs_srv;
        vs_sampler.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;

        D3D12_DESCRIPTOR_RANGE ps_srv{};
        ps_srv.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        ps_srv.NumDescriptors = 16;
        ps_srv.BaseShaderRegister = 0;
        ps_srv.RegisterSpace = 0;
        ps_srv.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

        D3D12_DESCRIPTOR_RANGE ps_sampler = ps_srv;
        ps_sampler.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;

        D3D12_ROOT_PARAMETER parameters[10]{};
        auto root_cbv = [](UINT register_index, D3D12_SHADER_VISIBILITY visibility) {
            D3D12_ROOT_PARAMETER parameter{};
            parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            parameter.Descriptor.ShaderRegister = register_index;
            parameter.Descriptor.RegisterSpace = 0;
            parameter.ShaderVisibility = visibility;
            return parameter;
        };
        auto root_table = [](const D3D12_DESCRIPTOR_RANGE* range, D3D12_SHADER_VISIBILITY visibility) {
            D3D12_ROOT_PARAMETER parameter{};
            parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            parameter.DescriptorTable.NumDescriptorRanges = 1;
            parameter.DescriptorTable.pDescriptorRanges = range;
            parameter.ShaderVisibility = visibility;
            return parameter;
        };
        parameters[0] = root_cbv(0, D3D12_SHADER_VISIBILITY_VERTEX);
        parameters[1] = root_cbv(0, D3D12_SHADER_VISIBILITY_PIXEL);
        parameters[2] = root_cbv(1, D3D12_SHADER_VISIBILITY_VERTEX);
        parameters[3] = root_cbv(1, D3D12_SHADER_VISIBILITY_PIXEL);
        parameters[4] = root_cbv(2, D3D12_SHADER_VISIBILITY_VERTEX);
        parameters[5] = root_cbv(2, D3D12_SHADER_VISIBILITY_PIXEL);
        parameters[6] = root_table(&vs_srv, D3D12_SHADER_VISIBILITY_VERTEX);
        parameters[7] = root_table(&ps_srv, D3D12_SHADER_VISIBILITY_PIXEL);
        parameters[8] = root_table(&vs_sampler, D3D12_SHADER_VISIBILITY_VERTEX);
        parameters[9] = root_table(&ps_sampler, D3D12_SHADER_VISIBILITY_PIXEL);

        D3D12_ROOT_SIGNATURE_DESC description{};
        description.NumParameters = 10;
        description.pParameters = parameters;
        description.NumStaticSamplers = 0;
        description.pStaticSamplers = nullptr;
        description.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

        ComPtr<ID3DBlob> signature;
        ComPtr<ID3DBlob> errors;
        const HRESULT serialize_result = D3D12SerializeRootSignature(&description, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &errors);
        if (FAILED(serialize_result) || !signature)
        {
            if (errors && errors->GetBufferSize() > 0)
            {
                error.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            }
            else
            {
                error = "could not serialize the Direct3D 12 root signature " + hresult_text(serialize_result);
            }
            return false;
        }
        const HRESULT result = device_->CreateRootSignature(
            0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(root_signature_.GetAddressOf()));
        if (FAILED(result))
        {
            error = "could not create the Direct3D 12 root signature " + hresult_text(result);
            return false;
        }
        return true;
    }

    bool D3D12Preview::create_pipeline_resources(std::string& error)
    {
        if (!compile_stage(kVertexShaderSource, "vs_main", "vs_5_1", scene_vertex_bytes_, error)
            || !compile_stage(kPixelShaderSource, "ps_main", "ps_5_1", scene_pixel_bytes_, error)
            || !compile_stage(kScreenVertexShaderSource, "vs_main", "vs_5_1", screen_vertex_bytes_, error)
            || !compile_stage(kBackgroundPixelShaderSource, "ps_main", "ps_5_1", background_pixel_bytes_, error)
            || !compile_stage(kWaterPixelShaderSource, "ps_main", "ps_5_1", water_pixel_bytes_, error))
        {
            return false;
        }

        auto create_zero = [&](ComPtr<ID3D12Resource>& resource, D3D12_GPU_VIRTUAL_ADDRESS& address, size_t bytes) -> bool {
            if (!create_buffer_resource(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, bytes, resource, error))
            {
                return false;
            }
            void* mapped = nullptr;
            if (FAILED(resource->Map(0, nullptr, &mapped)))
            {
                error = "could not map a Direct3D 12 constant buffer";
                return false;
            }
            std::memset(mapped, 0, bytes);
            resource->Unmap(0, nullptr);
            address = resource->GetGPUVirtualAddress();
            return true;
        };

        if (!create_zero(zero_vertex_registers_, zero_vertex_registers_va_, sizeof(Vec4) * 256)
            || !create_zero(zero_pixel_registers_, zero_pixel_registers_va_, sizeof(Vec4) * 224)
            || !create_zero(zero_vertex_int_, zero_vertex_int_va_, sizeof(int) * 4 * 256)
            || !create_zero(zero_pixel_int_, zero_pixel_int_va_, sizeof(int) * 4 * 224)
            || !create_zero(zero_vertex_bool_, zero_vertex_bool_va_, sizeof(uint32_t) * 4 * 256)
            || !create_zero(zero_pixel_bool_, zero_pixel_bool_va_, sizeof(uint32_t) * 4 * 224))
        {
            return false;
        }

        if (!create_buffer_resource(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, kFrameUploadSize, frame_upload_, error))
        {
            return false;
        }
        if (FAILED(frame_upload_->Map(0, nullptr, reinterpret_cast<void**>(&frame_upload_map_))))
        {
            error = "could not map the Direct3D 12 frame constant buffer";
            return false;
        }
        frame_upload_size_ = kFrameUploadSize;
        frame_upload_cursor_ = 0;

        Mesh quad = build_screen_quad();
        const UINT64 vertex_bytes = static_cast<UINT64>(quad.vertices.size()) * sizeof(MeshVertex);
        const UINT64 index_bytes = static_cast<UINT64>(quad.indices.size()) * sizeof(uint32_t);
        if (!create_buffer_resource(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, vertex_bytes, fullscreen_vertex_buffer_, error)
            || !create_buffer_resource(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, index_bytes, fullscreen_index_buffer_, error))
        {
            return false;
        }
        void* mapped = nullptr;
        if (FAILED(fullscreen_vertex_buffer_->Map(0, nullptr, &mapped)))
        {
            error = "could not map the Direct3D 12 fullscreen vertex buffer";
            return false;
        }
        std::memcpy(mapped, quad.vertices.data(), static_cast<size_t>(vertex_bytes));
        fullscreen_vertex_buffer_->Unmap(0, nullptr);
        if (FAILED(fullscreen_index_buffer_->Map(0, nullptr, &mapped)))
        {
            error = "could not map the Direct3D 12 fullscreen index buffer";
            return false;
        }
        std::memcpy(mapped, quad.indices.data(), static_cast<size_t>(index_bytes));
        fullscreen_index_buffer_->Unmap(0, nullptr);
        fullscreen_vertex_size_ = static_cast<UINT>(vertex_bytes);
        fullscreen_index_count_ = static_cast<UINT>(quad.indices.size());

        if (!create_white_texture(error))
        {
            return false;
        }

        pipeline_ready_ = true;
        return true;
    }

    bool D3D12Preview::create_texture_resource(
        UINT width, UINT height, DXGI_FORMAT format, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags, ComPtr<ID3D12Resource>& resource,
        std::string& error)
    {
        const D3D12_RESOURCE_DESC description = texture_description(std::max(width, 1u), std::max(height, 1u), format, flags);
        const D3D12_HEAP_PROPERTIES properties = heap_properties(D3D12_HEAP_TYPE_DEFAULT);
        const HRESULT result = device_->CreateCommittedResource(
            &properties, D3D12_HEAP_FLAG_NONE, &description, state, nullptr, IID_PPV_ARGS(resource.GetAddressOf()));
        if (FAILED(result))
        {
            error = "could not create a Direct3D 12 texture " + hresult_text(result) + " (" + std::to_string(width) + "x" + std::to_string(height)
                + " fmt " + std::to_string(static_cast<int>(format)) + " removed " + hresult_text(device_->GetDeviceRemovedReason()) + ")";
            return false;
        }
        return true;
    }

    bool D3D12Preview::create_buffer_resource(
        D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, UINT64 size, ComPtr<ID3D12Resource>& resource, std::string& error)
    {
        const D3D12_RESOURCE_DESC description = buffer_description(align_up64(std::max<UINT64>(size, 1), 256));
        const D3D12_HEAP_PROPERTIES properties = heap_properties(heap);
        const HRESULT result = device_->CreateCommittedResource(
            &properties, D3D12_HEAP_FLAG_NONE, &description, state, nullptr, IID_PPV_ARGS(resource.GetAddressOf()));
        if (FAILED(result))
        {
            error = "could not create a Direct3D 12 buffer " + hresult_text(result);
            return false;
        }
        return true;
    }

    bool D3D12Preview::create_white_texture(std::string& error)
    {
        if (!create_texture_resource(
                1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE, white_texture_, error))
        {
            return false;
        }
        ComPtr<ID3D12Resource> upload;
        if (!create_buffer_resource(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, 256, upload, error))
        {
            return false;
        }
        void* mapped = nullptr;
        if (FAILED(upload->Map(0, nullptr, &mapped)))
        {
            error = "could not map the Direct3D 12 default texture upload";
            return false;
        }
        std::memset(mapped, 0xFF, 256);
        upload->Unmap(0, nullptr);

        if (list_open_ && command_list_)
        {
            command_list_->Close();
            list_open_ = false;
        }
        allocator_->Reset();
        command_list_->Reset(allocator_.Get(), nullptr);
        list_open_ = true;
        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = white_texture_.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        destination.SubresourceIndex = 0;
        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource = upload.Get();
        source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        source.PlacedFootprint.Offset = 0;
        source.PlacedFootprint.Footprint.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        source.PlacedFootprint.Footprint.Width = 1;
        source.PlacedFootprint.Footprint.Height = 1;
        source.PlacedFootprint.Footprint.Depth = 1;
        source.PlacedFootprint.Footprint.RowPitch = 256;
        command_list_->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = white_texture_.Get();
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        command_list_->ResourceBarrier(1, &barrier);
        execute_and_wait();

        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(white_texture_.Get(), &view, srv_cpu(kWhiteSrv));
        return true;
    }

    bool D3D12Preview::create_targets(int width, int height, std::string& error)
    {
        width = std::max(width, 1);
        height = std::max(height, 1);

        if (!create_texture_resource(
                static_cast<UINT>(width), static_cast<UINT>(height), DXGI_FORMAT_B8G8R8A8_UNORM, D3D12_RESOURCE_STATE_COMMON,
                D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, color_texture_, error))
        {
            return false;
        }
        device_->CreateRenderTargetView(color_texture_.Get(), nullptr, rtv_cpu(kColorRtv));
        D3D12_SHADER_RESOURCE_VIEW_DESC color_view{};
        color_view.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        color_view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        color_view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        color_view.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(color_texture_.Get(), &color_view, srv_cpu(kColorSrv));

        if (!create_texture_resource(
                static_cast<UINT>(width), static_cast<UINT>(height), DXGI_FORMAT_R24G8_TYPELESS, D3D12_RESOURCE_STATE_COMMON,
                D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, depth_texture_, error))
        {
            return false;
        }
        D3D12_DEPTH_STENCIL_VIEW_DESC depth_view{};
        depth_view.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        depth_view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        device_->CreateDepthStencilView(depth_texture_.Get(), &depth_view, dsv_cpu(0));
        D3D12_SHADER_RESOURCE_VIEW_DESC depth_resource_view{};
        depth_resource_view.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        depth_resource_view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        depth_resource_view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        depth_resource_view.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(depth_texture_.Get(), &depth_resource_view, srv_cpu(kDepthSrv));

        const UINT format_width = static_cast<UINT>(width);
        const UINT format_height = static_cast<UINT>(height);
        if (!create_texture_resource(
                format_width, format_height, DXGI_FORMAT_B8G8R8A8_UNORM, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
                post_texture_a_, error)
            || !create_texture_resource(
                format_width, format_height, DXGI_FORMAT_B8G8R8A8_UNORM, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
                post_texture_b_, error))
        {
            return false;
        }
        device_->CreateRenderTargetView(post_texture_a_.Get(), nullptr, rtv_cpu(kPostARtv));
        device_->CreateRenderTargetView(post_texture_b_.Get(), nullptr, rtv_cpu(kPostBRtv));
        D3D12_SHADER_RESOURCE_VIEW_DESC post_view{};
        post_view.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        post_view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        post_view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        post_view.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(post_texture_a_.Get(), &post_view, srv_cpu(kPostASrv));
        device_->CreateShaderResourceView(post_texture_b_.Get(), &post_view, srv_cpu(kPostBSrv));

        readback_row_pitch_ = align_up(format_width * 4u, 256);
        readback_size_ = static_cast<UINT64>(readback_row_pitch_) * format_height;
        if (!create_buffer_resource(D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, readback_size_, readback_, error))
        {
            return false;
        }

        const HRESULT display_result = display_device_->CreateTexture(
            format_width, format_height, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, display_texture_.GetAddressOf(), nullptr);
        if (FAILED(display_result))
        {
            error = "could not create the Direct3D 9 preview bridge texture " + hresult_text(display_result);
            return false;
        }

        color_state_ = D3D12_RESOURCE_STATE_COMMON;
        depth_state_ = D3D12_RESOURCE_STATE_COMMON;
        post_a_state_ = D3D12_RESOURCE_STATE_COMMON;
        post_b_state_ = D3D12_RESOURCE_STATE_COMMON;
        post_active_ = false;
        post_current_.Reset();
        last_bgra_.clear();
        last_bgra_valid_ = false;
        width_ = width;
        height_ = height;
        return true;
    }

    bool D3D12Preview::resize(int width, int height, std::string& error)
    {
        if (!device_)
        {
            error = "the Direct3D 12 preview is not initialized";
            return false;
        }
        if (width == width_ && height == height_ && display_texture_)
        {
            return true;
        }
        release_targets();
        return create_targets(width, height, error);
    }

    D3D12_CPU_DESCRIPTOR_HANDLE D3D12Preview::srv_cpu(UINT index) const
    {
        D3D12_CPU_DESCRIPTOR_HANDLE handle = srv_heap_->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<size_t>(index) * srv_increment_;
        return handle;
    }

    D3D12_GPU_DESCRIPTOR_HANDLE D3D12Preview::srv_gpu(UINT index) const
    {
        D3D12_GPU_DESCRIPTOR_HANDLE handle = srv_heap_->GetGPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<UINT64>(index) * srv_increment_;
        return handle;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE D3D12Preview::sampler_cpu(UINT index) const
    {
        D3D12_CPU_DESCRIPTOR_HANDLE handle = sampler_heap_->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<size_t>(index) * sampler_increment_;
        return handle;
    }

    D3D12_GPU_DESCRIPTOR_HANDLE D3D12Preview::sampler_gpu(UINT index) const
    {
        D3D12_GPU_DESCRIPTOR_HANDLE handle = sampler_heap_->GetGPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<UINT64>(index) * sampler_increment_;
        return handle;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE D3D12Preview::rtv_cpu(UINT index) const
    {
        D3D12_CPU_DESCRIPTOR_HANDLE handle = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<size_t>(index) * rtv_increment_;
        return handle;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE D3D12Preview::dsv_cpu(UINT index) const
    {
        D3D12_CPU_DESCRIPTOR_HANDLE handle = dsv_heap_->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<size_t>(index) * dsv_increment_;
        return handle;
    }

    void D3D12Preview::transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES& state, D3D12_RESOURCE_STATES after)
    {
        if (!resource || state == after)
        {
            return;
        }
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = resource;
        barrier.Transition.StateBefore = state;
        barrier.Transition.StateAfter = after;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        command_list_->ResourceBarrier(1, &barrier);
        state = after;
    }

    void D3D12Preview::set_viewport()
    {
        D3D12_VIEWPORT viewport{};
        viewport.TopLeftX = 0.0f;
        viewport.TopLeftY = 0.0f;
        viewport.Width = static_cast<float>(width_);
        viewport.Height = static_cast<float>(height_);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        command_list_->RSSetViewports(1, &viewport);
        D3D12_RECT scissor{ 0, 0, width_, height_ };
        command_list_->RSSetScissorRects(1, &scissor);
    }

    void D3D12Preview::execute_and_wait()
    {
        if (!command_list_ || !queue_ || !fence_ || !fence_event_)
        {
            list_open_ = false;
            return;
        }
        if (list_open_)
        {
            command_list_->Close();
            list_open_ = false;
        }
        ID3D12CommandList* lists[] = { command_list_.Get() };
        queue_->ExecuteCommandLists(1, lists);
        ++fence_value_;
        if (SUCCEEDED(queue_->Signal(fence_.Get(), fence_value_)))
        {
            fence_->SetEventOnCompletion(fence_value_, fence_event_);
            WaitForSingleObject(fence_event_, INFINITE);
        }
    }

    void* D3D12Preview::frame_allocate(size_t bytes, D3D12_GPU_VIRTUAL_ADDRESS& address)
    {
        const size_t offset = static_cast<size_t>(align_up64(frame_upload_cursor_, 256));
        if (offset + bytes > frame_upload_size_)
        {
            return nullptr;
        }
        frame_upload_cursor_ = offset + bytes;
        address = frame_upload_->GetGPUVirtualAddress() + offset;
        return frame_upload_map_ + offset;
    }

    void D3D12Preview::clear_pending_uploads()
    {
        pending_uploads_.clear();
    }

    bool D3D12Preview::publish_readback(std::string& error)
    {
        if (!readback_)
        {
            error = "the Direct3D 12 readback buffer is not ready";
            return false;
        }
        void* mapped = nullptr;
        if (FAILED(readback_->Map(0, nullptr, &mapped)))
        {
            error = "could not map the Direct3D 12 readback buffer";
            return false;
        }
        const size_t row_bytes = static_cast<size_t>(width_) * 4;
        last_bgra_.resize(static_cast<size_t>(width_) * static_cast<size_t>(height_) * 4);
        const uint8_t* source = static_cast<const uint8_t*>(mapped);
        for (int row = 0; row < height_; ++row)
        {
            std::memcpy(
                last_bgra_.data() + static_cast<size_t>(row) * row_bytes,
                source + static_cast<size_t>(row) * static_cast<size_t>(readback_row_pitch_), row_bytes);
        }
        readback_->Unmap(0, nullptr);
        last_bgra_valid_ = true;

        if (display_texture_)
        {
            D3DLOCKED_RECT locked{};
            const HRESULT lock_result = display_texture_->LockRect(0, &locked, nullptr, D3DLOCK_DISCARD);
            if (FAILED(lock_result))
            {
                error = "could not lock the Direct3D 9 preview texture " + hresult_text(lock_result);
                return false;
            }
            for (int row = 0; row < height_; ++row)
            {
                std::memcpy(
                    static_cast<uint8_t*>(locked.pBits) + static_cast<size_t>(row) * static_cast<size_t>(locked.Pitch),
                    last_bgra_.data() + static_cast<size_t>(row) * row_bytes, row_bytes);
            }
            display_texture_->UnlockRect(0);
        }
        return true;
    }

    bool D3D12Preview::build_input_elements(
        const std::vector<uint8_t>& bytecode, std::vector<std::string>& names, std::vector<D3D12_INPUT_ELEMENT_DESC>& elements, std::string& error)
    {
        ComPtr<ID3D11ShaderReflection> reflector;
        const HRESULT reflect_result = D3DReflect(
            bytecode.data(), bytecode.size(), __uuidof(ID3D11ShaderReflection), reinterpret_cast<void**>(reflector.GetAddressOf()));
        if (FAILED(reflect_result) || !reflector)
        {
            error = "could not reflect a Direct3D 12 vertex shader input signature";
            return false;
        }
        D3D11_SHADER_DESC description{};
        if (FAILED(reflector->GetDesc(&description)))
        {
            error = "could not read the Direct3D 12 vertex shader description";
            return false;
        }

        names.clear();
        names.reserve(description.InputParameters);
        elements.clear();
        elements.reserve(description.InputParameters);
        for (UINT index = 0; index < description.InputParameters; ++index)
        {
            D3D11_SIGNATURE_PARAMETER_DESC parameter{};
            if (FAILED(reflector->GetInputParameterDesc(index, &parameter)) || !parameter.SemanticName)
            {
                continue;
            }
            names.emplace_back(parameter.SemanticName);
            const std::string& semantic = names.back();

            D3D12_INPUT_ELEMENT_DESC element{};
            element.SemanticName = names.back().c_str();
            element.SemanticIndex = parameter.SemanticIndex;
            element.InputSlot = 0;
            element.InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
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
                error = "vertex shader input \"" + semantic + std::to_string(parameter.SemanticIndex) + "\" is not provided by the mesh";
                return false;
            }
            elements.push_back(element);
        }

        if (elements.empty())
        {
            error = "vertex shader declares no mesh inputs";
            return false;
        }
        return true;
    }

    bool D3D12Preview::ensure_pipeline(
        const std::string& key, const std::vector<uint8_t>& vertex_bytecode, const std::vector<uint8_t>& pixel_bytecode,
        const std::vector<D3D12_INPUT_ELEMENT_DESC>& elements, const RenderState& state, bool use_depth, ComPtr<ID3D12PipelineState>& pipeline_state,
        std::string& error)
    {
        std::string cache_key = key;
        cache_key += "|b" + std::to_string(static_cast<int>(state.blend));
        cache_key += "|c" + std::to_string(static_cast<int>(state.cull));
        cache_key += state.depth_test ? "|dt" : "|df";
        cache_key += state.depth_write ? "|dw" : "|dr";
        cache_key += state.wireframe ? "|wf" : "|ws";
        cache_key += use_depth ? "|d" : "|n";

        auto cached = pipeline_cache_.find(cache_key);
        if (cached != pipeline_cache_.end() && cached->second.pso)
        {
            pipeline_state = cached->second.pso;
            return true;
        }

        D3D12_BLEND_DESC blend{};
        blend.AlphaToCoverageEnable = FALSE;
        blend.IndependentBlendEnable = FALSE;
        D3D12_RENDER_TARGET_BLEND_DESC& target = blend.RenderTarget[0];
        target.BlendEnable = state.blend != BlendMode::Opaque;
        target.LogicOpEnable = FALSE;
        target.BlendOp = D3D12_BLEND_OP_ADD;
        target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        target.SrcBlendAlpha = D3D12_BLEND_ONE;
        target.DestBlendAlpha = D3D12_BLEND_ZERO;
        target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        if (state.blend == BlendMode::Alpha)
        {
            target.SrcBlend = D3D12_BLEND_SRC_ALPHA;
            target.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        }
        else if (state.blend == BlendMode::Additive)
        {
            target.SrcBlend = D3D12_BLEND_SRC_ALPHA;
            target.DestBlend = D3D12_BLEND_ONE;
        }
        else if (state.blend == BlendMode::Premultiplied)
        {
            target.SrcBlend = D3D12_BLEND_ONE;
            target.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        }
        else
        {
            target.SrcBlend = D3D12_BLEND_ONE;
            target.DestBlend = D3D12_BLEND_ZERO;
        }

        D3D12_RASTERIZER_DESC rasterizer{};
        rasterizer.FillMode = state.wireframe ? D3D12_FILL_MODE_WIREFRAME : D3D12_FILL_MODE_SOLID;
        rasterizer.CullMode = state.cull == CullMode::Back ? D3D12_CULL_MODE_BACK
                                                           : (state.cull == CullMode::Front ? D3D12_CULL_MODE_FRONT : D3D12_CULL_MODE_NONE);
        rasterizer.FrontCounterClockwise = FALSE;
        rasterizer.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
        rasterizer.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
        rasterizer.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
        rasterizer.DepthClipEnable = TRUE;
        rasterizer.MultisampleEnable = FALSE;
        rasterizer.AntialiasedLineEnable = FALSE;
        rasterizer.ForcedSampleCount = 0;
        rasterizer.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;

        D3D12_DEPTH_STENCIL_DESC depth{};
        depth.DepthEnable = state.depth_test ? TRUE : FALSE;
        depth.DepthWriteMask = state.depth_write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        depth.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        depth.StencilEnable = FALSE;
        depth.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
        depth.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = root_signature_.Get();
        pipeline.VS.pShaderBytecode = vertex_bytecode.data();
        pipeline.VS.BytecodeLength = vertex_bytecode.size();
        pipeline.PS.pShaderBytecode = pixel_bytecode.data();
        pipeline.PS.BytecodeLength = pixel_bytecode.size();
        pipeline.BlendState = blend;
        pipeline.SampleMask = UINT_MAX;
        pipeline.RasterizerState = rasterizer;
        pipeline.DepthStencilState = depth;
        pipeline.InputLayout.pInputElementDescs = elements.empty() ? nullptr : elements.data();
        pipeline.InputLayout.NumElements = static_cast<UINT>(elements.size());
        pipeline.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pipeline.NumRenderTargets = 1;
        pipeline.RTVFormats[0] = DXGI_FORMAT_B8G8R8A8_UNORM;
        for (UINT index = 1; index < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; ++index)
        {
            pipeline.RTVFormats[index] = DXGI_FORMAT_UNKNOWN;
        }
        pipeline.DSVFormat = use_depth ? DXGI_FORMAT_D24_UNORM_S8_UINT : DXGI_FORMAT_UNKNOWN;
        pipeline.SampleDesc.Count = 1;
        pipeline.SampleDesc.Quality = 0;
        pipeline.NodeMask = 0;
        pipeline.CachedPSO.pCachedBlob = nullptr;
        pipeline.CachedPSO.CachedBlobSizeInBytes = 0;
        pipeline.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;

        PipelineEntry entry;
        const HRESULT result = device_->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(entry.pso.GetAddressOf()));
        if (FAILED(result))
        {
            error = "could not create a Direct3D 12 pipeline state " + hresult_text(result);
            return false;
        }
        pipeline_state = entry.pso;
        pipeline_cache_.emplace(cache_key, std::move(entry));
        return true;
    }

    bool D3D12Preview::create_sampler_descriptor(UINT index, const SamplerState& state)
    {
        D3D12_SAMPLER_DESC description{};
        description.Filter = sampler_filter(state);
        description.AddressU = sampler_address(state.address_u);
        description.AddressV = sampler_address(state.address_v);
        description.AddressW = sampler_address(state.address_w);
        description.MipLODBias = state.lod_bias;
        description.MaxAnisotropy = static_cast<UINT>(std::max(state.max_anisotropy, 1));
        description.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        description.BorderColor[0] = state.border_color[0];
        description.BorderColor[1] = state.border_color[1];
        description.BorderColor[2] = state.border_color[2];
        description.BorderColor[3] = state.border_color[3];
        description.MinLOD = state.min_lod;
        description.MaxLOD = state.max_lod > 0.0f ? state.max_lod : FLT_MAX;
        device_->CreateSampler(&description, sampler_cpu(index));
        return true;
    }

    void D3D12Preview::sync_texture_cache(const TextureLibrary& textures)
    {
        const uint64_t revision = textures.revision();
        if (revision != texture_revision_)
        {
            texture_revision_ = revision;
            texture_reset_pending_ = true;
        }
    }

    UINT D3D12Preview::resolve_srv(const TextureLibrary* textures, const std::string& id)
    {
        if (!textures || id.empty())
        {
            return kWhiteSrv;
        }
        if (id == "scene")
        {
            return post_active_ ? kColorSrv : kWhiteSrv;
        }
        if (id == "previous" || id == "input")
        {
            return post_active_ ? post_source_ : kWhiteSrv;
        }
        if (id == "depth")
        {
            return post_active_ ? kDepthSrv : kWhiteSrv;
        }
        return texture_srv(*textures, id);
    }

    UINT D3D12Preview::texture_srv(const TextureLibrary& textures, const std::string& id)
    {
        if (id.empty())
        {
            return kWhiteSrv;
        }
        auto cached = texture_cache_.find(id);
        if (cached != texture_cache_.end())
        {
            return cached->second.srv;
        }
        const TextureInfo* info = textures.find(id);
        IDirect3DTexture9* source = info ? (info->staging ? info->staging.Get() : info->texture.Get()) : nullptr;
        if (!source)
        {
            return kWhiteSrv;
        }
        D3DSURFACE_DESC surface{};
        if (FAILED(source->GetLevelDesc(0, &surface)))
        {
            return kWhiteSrv;
        }
        D3DLOCKED_RECT locked{};
        if (FAILED(source->LockRect(0, &locked, nullptr, D3DLOCK_READONLY)))
        {
            return kWhiteSrv;
        }

        std::string ignored;
        ComPtr<ID3D12Resource> texture;
        const bool texture_ready = create_texture_resource(
            surface.Width, surface.Height, DXGI_FORMAT_B8G8R8A8_UNORM, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE, texture, ignored);
        if (!texture_ready)
        {
            source->UnlockRect(0);
            return kWhiteSrv;
        }
        const UINT row_pitch = align_up(surface.Width * 4u, 256);
        const UINT64 upload_size = static_cast<UINT64>(row_pitch) * surface.Height;
        ComPtr<ID3D12Resource> upload;
        if (!create_buffer_resource(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, upload_size, upload, ignored))
        {
            source->UnlockRect(0);
            return kWhiteSrv;
        }
        void* mapped = nullptr;
        if (FAILED(upload->Map(0, nullptr, &mapped)))
        {
            source->UnlockRect(0);
            return kWhiteSrv;
        }
        for (UINT row = 0; row < surface.Height; ++row)
        {
            std::memcpy(
                static_cast<uint8_t*>(mapped) + static_cast<size_t>(row) * row_pitch,
                static_cast<const uint8_t*>(locked.pBits) + static_cast<size_t>(row) * static_cast<size_t>(locked.Pitch),
                static_cast<size_t>(surface.Width) * 4);
        }
        upload->Unmap(0, nullptr);
        source->UnlockRect(0);

        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = texture.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        destination.SubresourceIndex = 0;
        D3D12_TEXTURE_COPY_LOCATION source_location{};
        source_location.pResource = upload.Get();
        source_location.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        source_location.PlacedFootprint.Offset = 0;
        source_location.PlacedFootprint.Footprint.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        source_location.PlacedFootprint.Footprint.Width = surface.Width;
        source_location.PlacedFootprint.Footprint.Height = surface.Height;
        source_location.PlacedFootprint.Footprint.Depth = 1;
        source_location.PlacedFootprint.Footprint.RowPitch = row_pitch;
        command_list_->CopyTextureRegion(&destination, 0, 0, 0, &source_location, nullptr);
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = texture.Get();
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        command_list_->ResourceBarrier(1, &barrier);

        const UINT srv = texture_srv_next_;
        if (srv >= kFrameSrvBase)
        {
            return kWhiteSrv;
        }
        ++texture_srv_next_;
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(texture.Get(), &view, srv_cpu(srv));

        TextureEntry entry;
        entry.texture = texture;
        entry.width = static_cast<int>(surface.Width);
        entry.height = static_cast<int>(surface.Height);
        entry.srv = srv;
        pending_uploads_.push_back(upload);
        texture_cache_.emplace(id, std::move(entry));
        return srv;
    }

    void D3D12Preview::bind_stage_descriptors(
        const TextureLibrary* textures, const std::map<int, std::string>* vertex_samplers, const std::map<int, SamplerState>* vertex_states,
        const std::map<int, std::string>& pixel_samplers, const std::map<int, SamplerState>& pixel_states)
    {
        if (frame_srv_cursor_ + 20 > kSrvCapacity || frame_sampler_cursor_ + 20 > kSamplerCapacity)
        {
            return;
        }
        const UINT vertex_srv = frame_srv_cursor_;
        frame_srv_cursor_ += 4;
        const UINT pixel_srv = frame_srv_cursor_;
        frame_srv_cursor_ += 16;
        const UINT vertex_sampler = frame_sampler_cursor_;
        frame_sampler_cursor_ += 4;
        const UINT pixel_sampler = frame_sampler_cursor_;
        frame_sampler_cursor_ += 16;

        for (int index = 0; index < 4; ++index)
        {
            std::string binding;
            if (vertex_samplers)
            {
                auto found = vertex_samplers->find(index);
                if (found != vertex_samplers->end())
                {
                    binding = found->second;
                }
            }
            SamplerState state{};
            if (vertex_states)
            {
                auto found = vertex_states->find(index);
                if (found != vertex_states->end())
                {
                    state = found->second;
                }
            }
            const UINT srv = resolve_srv(textures, binding);
            device_->CopyDescriptorsSimple(1, srv_cpu(vertex_srv + static_cast<UINT>(index)), srv_cpu(srv), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            create_sampler_descriptor(vertex_sampler + static_cast<UINT>(index), state);
        }

        for (int index = 0; index < 16; ++index)
        {
            std::string binding;
            auto found = pixel_samplers.find(index);
            if (found != pixel_samplers.end())
            {
                binding = found->second;
            }
            SamplerState state{};
            auto state_found = pixel_states.find(index);
            if (state_found != pixel_states.end())
            {
                state = state_found->second;
            }
            const UINT srv = resolve_srv(textures, binding);
            device_->CopyDescriptorsSimple(1, srv_cpu(pixel_srv + static_cast<UINT>(index)), srv_cpu(srv), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            create_sampler_descriptor(pixel_sampler + static_cast<UINT>(index), state);
        }

        command_list_->SetGraphicsRootDescriptorTable(6, srv_gpu(vertex_srv));
        command_list_->SetGraphicsRootDescriptorTable(7, srv_gpu(pixel_srv));
        command_list_->SetGraphicsRootDescriptorTable(8, sampler_gpu(vertex_sampler));
        command_list_->SetGraphicsRootDescriptorTable(9, sampler_gpu(pixel_sampler));
    }

    void D3D12Preview::bind_zero_constant_buffers()
    {
        command_list_->SetGraphicsRootConstantBufferView(0, zero_vertex_registers_va_);
        command_list_->SetGraphicsRootConstantBufferView(1, zero_pixel_registers_va_);
        command_list_->SetGraphicsRootConstantBufferView(2, zero_vertex_int_va_);
        command_list_->SetGraphicsRootConstantBufferView(3, zero_pixel_int_va_);
        command_list_->SetGraphicsRootConstantBufferView(4, zero_vertex_bool_va_);
        command_list_->SetGraphicsRootConstantBufferView(5, zero_pixel_bool_va_);
    }

    bool D3D12Preview::upload_mesh(const Mesh& mesh, uint64_t revision)
    {
        (void)revision;
        uploaded_vertices_ = 0;
        uploaded_indices_ = 0;
        if (mesh.vertices.empty() || mesh.indices.empty())
        {
            return true;
        }

        const size_t vertex_bytes = mesh.vertices.size() * sizeof(MeshVertex);
        const size_t index_bytes = mesh.indices.size() * sizeof(uint32_t);
        void* vertex_target = frame_allocate(vertex_bytes, draw_vertex_address_);
        void* index_target = frame_allocate(index_bytes, draw_index_address_);
        if (!vertex_target || !index_target)
        {
            return false;
        }
        std::memcpy(vertex_target, mesh.vertices.data(), vertex_bytes);
        std::memcpy(index_target, mesh.indices.data(), index_bytes);
        uploaded_vertices_ = static_cast<uint32_t>(mesh.vertices.size());
        uploaded_indices_ = static_cast<uint32_t>(mesh.indices.size());
        return true;
    }

    bool D3D12Preview::ensure_screen_vertex(const ShaderEntry& pixel, ScreenBinding& binding, std::string& error)
    {
        ComPtr<ID3D11ShaderReflection> reflector;
        const HRESULT reflect_result = D3DReflect(
            pixel.bytecode.data(), pixel.bytecode.size(), __uuidof(ID3D11ShaderReflection), reinterpret_cast<void**>(reflector.GetAddressOf()));
        if (FAILED(reflect_result) || !reflector)
        {
            error = "could not reflect the post pixel shader input signature";
            return false;
        }
        D3D11_SHADER_DESC description{};
        if (FAILED(reflector->GetDesc(&description)))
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
        for (UINT index = 0; index < description.InputParameters; ++index)
        {
            D3D11_SIGNATURE_PARAMETER_DESC parameter{};
            if (FAILED(reflector->GetInputParameterDesc(index, &parameter)) || !parameter.SemanticName)
            {
                continue;
            }
            Input input;
            input.semantic = parameter.SemanticName;
            input.index = parameter.SemanticIndex;
            input.reg = parameter.Register;
            int components = 0;
            for (int bit = 0; bit < 4; ++bit)
            {
                if (parameter.Mask & (1u << bit))
                {
                    ++components;
                }
            }
            const char* base = "float";
            if (parameter.ComponentType == D3D_REGISTER_COMPONENT_SINT32)
            {
                base = "int";
            }
            else if (parameter.ComponentType == D3D_REGISTER_COMPONENT_UINT32)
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
        if (cached != screen_cache_.end() && !cached->second.bytecode.empty())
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

        ScreenBinding created;
        if (!compile_stage(source.c_str(), "vs_main", "vs_5_1", created.bytecode, error))
        {
            return false;
        }
        created.key = key;
        binding = created;
        screen_cache_[key] = std::move(created);
        return true;
    }

    bool D3D12Preview::begin_scene(const Vec3& clear_color)
    {
        if (!available() || !pipeline_ready_)
        {
            return false;
        }
        if (device_->GetDeviceRemovedReason() != S_OK)
        {
            device_removed_ = true;
            return false;
        }
        if (texture_reset_pending_)
        {
            texture_cache_.clear();
            texture_srv_next_ = kTextureSrvBase;
            texture_reset_pending_ = false;
        }
        if (list_open_ && command_list_)
        {
            command_list_->Close();
            list_open_ = false;
        }
        allocator_->Reset();
        command_list_->Reset(allocator_.Get(), nullptr);
        list_open_ = true;
        frame_upload_cursor_ = 0;
        frame_srv_cursor_ = kFrameSrvBase;
        frame_sampler_cursor_ = 0;

        ID3D12DescriptorHeap* heaps[] = { srv_heap_.Get(), sampler_heap_.Get() };
        command_list_->SetDescriptorHeaps(2, heaps);
        command_list_->SetGraphicsRootSignature(root_signature_.Get());
        command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        transition(color_texture_.Get(), color_state_, D3D12_RESOURCE_STATE_RENDER_TARGET);
        transition(depth_texture_.Get(), depth_state_, D3D12_RESOURCE_STATE_DEPTH_WRITE);

        D3D12_CPU_DESCRIPTOR_HANDLE render_target = rtv_cpu(kColorRtv);
        D3D12_CPU_DESCRIPTOR_HANDLE depth_target = dsv_cpu(0);
        command_list_->OMSetRenderTargets(1, &render_target, FALSE, &depth_target);
        set_viewport();
        const float clear[4] = { clear_color.x, clear_color.y, clear_color.z, 1.0f };
        command_list_->ClearRenderTargetView(render_target, clear, 0, nullptr);
        command_list_->ClearDepthStencilView(depth_target, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
        return true;
    }

    void D3D12Preview::draw_fullscreen(const std::vector<uint8_t>& pixel_bytecode, const std::string& key, const Vec4* constants, int count)
    {
        if (!available() || !pipeline_ready_ || pixel_bytecode.empty() || count <= 0)
        {
            return;
        }
        if (device_->GetDeviceRemovedReason() != S_OK)
        {
            device_removed_ = true;
            return;
        }
        std::string ignored;
        std::vector<std::string> names;
        std::vector<D3D12_INPUT_ELEMENT_DESC> elements;
        if (!build_input_elements(screen_vertex_bytes_, names, elements, ignored))
        {
            return;
        }
        RenderState state;
        state.blend = BlendMode::Opaque;
        state.cull = CullMode::None;
        state.depth_test = false;
        state.depth_write = false;
        state.wireframe = false;
        ComPtr<ID3D12PipelineState> pipeline;
        if (!ensure_pipeline("fullscreen:" + key, screen_vertex_bytes_, pixel_bytecode, elements, state, false, pipeline, ignored))
        {
            return;
        }

        D3D12_GPU_VIRTUAL_ADDRESS constants_address = 0;
        void* constants_memory = frame_allocate(sizeof(Vec4) * static_cast<size_t>(count), constants_address);
        if (!constants_memory)
        {
            return;
        }
        std::memcpy(constants_memory, constants, sizeof(Vec4) * static_cast<size_t>(count));

        command_list_->SetPipelineState(pipeline.Get());
        D3D12_CPU_DESCRIPTOR_HANDLE render_target = rtv_cpu(kColorRtv);
        command_list_->OMSetRenderTargets(1, &render_target, FALSE, nullptr);
        set_viewport();
        command_list_->SetGraphicsRootConstantBufferView(0, zero_vertex_registers_va_);
        command_list_->SetGraphicsRootConstantBufferView(1, constants_address);
        command_list_->SetGraphicsRootConstantBufferView(2, zero_vertex_int_va_);
        command_list_->SetGraphicsRootConstantBufferView(3, zero_pixel_int_va_);
        command_list_->SetGraphicsRootConstantBufferView(4, zero_vertex_bool_va_);
        command_list_->SetGraphicsRootConstantBufferView(5, zero_pixel_bool_va_);
        const std::map<int, std::string> empty_bindings;
        const std::map<int, SamplerState> empty_states;
        bind_stage_descriptors(nullptr, nullptr, nullptr, empty_bindings, empty_states);

        D3D12_VERTEX_BUFFER_VIEW vertex_view{};
        vertex_view.BufferLocation = fullscreen_vertex_buffer_->GetGPUVirtualAddress();
        vertex_view.SizeInBytes = fullscreen_vertex_size_;
        vertex_view.StrideInBytes = static_cast<UINT>(sizeof(MeshVertex));
        command_list_->IASetVertexBuffers(0, 1, &vertex_view);
        D3D12_INDEX_BUFFER_VIEW index_view{};
        index_view.BufferLocation = fullscreen_index_buffer_->GetGPUVirtualAddress();
        index_view.SizeInBytes = fullscreen_index_count_ * static_cast<UINT>(sizeof(uint32_t));
        index_view.Format = DXGI_FORMAT_R32_UINT;
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->DrawIndexedInstanced(fullscreen_index_count_, 1, 0, 0, 0);
    }

    void D3D12Preview::draw_background(const Vec3& horizon)
    {
        const Vec4 constants[2] = {
            Vec4(horizon.x * 0.5f, horizon.y * 0.5f, horizon.z * 0.5f, 1.0f),
            Vec4(horizon.x, horizon.y, horizon.z, 1.0f),
        };
        draw_fullscreen(background_pixel_bytes_, "background", constants, 2);
    }

    void D3D12Preview::draw_water(double time, float aspect)
    {
        const float aspect_ratio = aspect > 0.0f ? aspect : (height_ > 0 ? static_cast<float>(width_) / static_cast<float>(height_) : 1.0f);
        const Vec4 constants[1] = { Vec4(static_cast<float>(time), aspect_ratio, 0.0f, 1.0f) };
        draw_fullscreen(water_pixel_bytes_, "water", constants, 1);
    }

    bool D3D12Preview::render_pass(
        const ShaderLibrary& library, const TextureLibrary& textures, const Mesh& mesh, uint64_t revision, const std::string& vertex_logical,
        const std::string& pixel_logical, const std::array<Vec4, 256>& vertex_registers, const std::array<Vec4, 224>& pixel_registers,
        const std::map<int, std::string>& samplers, const std::map<int, SamplerState>& sampler_states, const RenderState& state, std::string& error,
        bool post_mode, const StageExtras& extras)
    {
        if (!available() || !pipeline_ready_)
        {
            error = "the Direct3D 12 preview is not ready";
            return false;
        }
        if (device_->GetDeviceRemovedReason() != S_OK)
        {
            device_removed_ = true;
            error = "the Direct3D 12 device was removed";
            return false;
        }
        sync_texture_cache(textures);

        const ShaderEntry* pixel_entry = library.find(pixel_logical);
        if (!pixel_entry || !pixel_entry->compiled || pixel_entry->bytecode.empty())
        {
            error = "pixel shader \"" + pixel_logical + "\" is not compiled";
            return false;
        }

        std::vector<uint8_t> generated;
        const std::vector<uint8_t>* vertex_bytes = nullptr;
        std::string pipeline_key;
        if (!vertex_logical.empty())
        {
            const ShaderEntry* vertex_entry = library.find(vertex_logical);
            if (!vertex_entry || !vertex_entry->compiled || vertex_entry->bytecode.empty())
            {
                error = "vertex shader \"" + vertex_logical + "\" is not compiled";
                return false;
            }
            vertex_bytes = &vertex_entry->bytecode;
            pipeline_key = "mesh:" + vertex_logical + ":" + std::to_string(vertex_entry->compiled_at) + "|p:" + pixel_logical + ":"
                + std::to_string(pixel_entry->compiled_at);
        }
        else
        {
            if (!post_mode)
            {
                error = "a post pass requires the built-in screen vertex shader";
                return false;
            }
            ScreenBinding binding;
            if (!ensure_screen_vertex(*pixel_entry, binding, error))
            {
                return false;
            }
            generated = binding.bytecode;
            vertex_bytes = &generated;
            pipeline_key = "screen:" + binding.key + "|p:" + pixel_logical + ":" + std::to_string(pixel_entry->compiled_at);
        }

        if (mesh.vertices.empty() || mesh.indices.empty())
        {
            return true;
        }
        if (!upload_mesh(mesh, revision))
        {
            error = "could not upload the Direct3D 12 preview mesh";
            return false;
        }
        if (uploaded_indices_ == 0)
        {
            return true;
        }

        std::vector<std::string> names;
        std::vector<D3D12_INPUT_ELEMENT_DESC> elements;
        if (!build_input_elements(*vertex_bytes, names, elements, error))
        {
            return false;
        }
        ComPtr<ID3D12PipelineState> pipeline;
        if (!ensure_pipeline(pipeline_key, *vertex_bytes, pixel_entry->bytecode, elements, state, !post_mode, pipeline, error))
        {
            return false;
        }

        D3D12_GPU_VIRTUAL_ADDRESS vertex_register_address = 0;
        D3D12_GPU_VIRTUAL_ADDRESS pixel_register_address = 0;
        void* vertex_register_memory = frame_allocate(sizeof(Vec4) * 256, vertex_register_address);
        void* pixel_register_memory = frame_allocate(sizeof(Vec4) * 224, pixel_register_address);
        if (!vertex_register_memory || !pixel_register_memory)
        {
            error = "the Direct3D 12 frame constant buffer is full";
            return false;
        }
        std::memcpy(vertex_register_memory, vertex_registers.data(), sizeof(Vec4) * 256);
        std::memcpy(pixel_register_memory, pixel_registers.data(), sizeof(Vec4) * 224);

        D3D12_GPU_VIRTUAL_ADDRESS vertex_int_address = zero_vertex_int_va_;
        D3D12_GPU_VIRTUAL_ADDRESS pixel_int_address = zero_pixel_int_va_;
        D3D12_GPU_VIRTUAL_ADDRESS vertex_bool_address = zero_vertex_bool_va_;
        D3D12_GPU_VIRTUAL_ADDRESS pixel_bool_address = zero_pixel_bool_va_;
        if (extras.vertex_int)
        {
            void* memory = frame_allocate(sizeof(int) * 4 * 256, vertex_int_address);
            if (!memory)
            {
                error = "the Direct3D 12 frame constant buffer is full";
                return false;
            }
            std::memcpy(memory, extras.vertex_int->data(), sizeof(int) * 4 * 256);
        }
        if (extras.pixel_int)
        {
            void* memory = frame_allocate(sizeof(int) * 4 * 224, pixel_int_address);
            if (!memory)
            {
                error = "the Direct3D 12 frame constant buffer is full";
                return false;
            }
            std::memcpy(memory, extras.pixel_int->data(), sizeof(int) * 4 * 224);
        }
        auto upload_bool = [&](const auto* source, size_t count, D3D12_GPU_VIRTUAL_ADDRESS& address) -> bool {
            void* memory = frame_allocate(sizeof(uint32_t) * 4 * count, address);
            if (!memory)
            {
                return false;
            }
            uint32_t* values = static_cast<uint32_t*>(memory);
            for (size_t index = 0; index < count; ++index)
            {
                values[index * 4 + 0] = (*source)[index].x ? 1u : 0u;
                values[index * 4 + 1] = (*source)[index].y ? 1u : 0u;
                values[index * 4 + 2] = (*source)[index].z ? 1u : 0u;
                values[index * 4 + 3] = (*source)[index].w ? 1u : 0u;
            }
            return true;
        };
        if (extras.vertex_bool && !upload_bool(extras.vertex_bool, 256, vertex_bool_address))
        {
            error = "the Direct3D 12 frame constant buffer is full";
            return false;
        }
        if (extras.pixel_bool && !upload_bool(extras.pixel_bool, 224, pixel_bool_address))
        {
            error = "the Direct3D 12 frame constant buffer is full";
            return false;
        }

        command_list_->SetPipelineState(pipeline.Get());
        if (!post_mode)
        {
            D3D12_CPU_DESCRIPTOR_HANDLE render_target = rtv_cpu(kColorRtv);
            D3D12_CPU_DESCRIPTOR_HANDLE depth_target = dsv_cpu(0);
            command_list_->OMSetRenderTargets(1, &render_target, FALSE, &depth_target);
        }
        set_viewport();
        command_list_->SetGraphicsRootConstantBufferView(0, vertex_register_address);
        command_list_->SetGraphicsRootConstantBufferView(1, pixel_register_address);
        command_list_->SetGraphicsRootConstantBufferView(2, vertex_int_address);
        command_list_->SetGraphicsRootConstantBufferView(3, pixel_int_address);
        command_list_->SetGraphicsRootConstantBufferView(4, vertex_bool_address);
        command_list_->SetGraphicsRootConstantBufferView(5, pixel_bool_address);
        bind_stage_descriptors(&textures, extras.vertex_samplers, extras.vertex_sampler_states, samplers, sampler_states);

        D3D12_VERTEX_BUFFER_VIEW vertex_view{};
        vertex_view.BufferLocation = draw_vertex_address_;
        vertex_view.SizeInBytes = uploaded_vertices_ * static_cast<UINT>(sizeof(MeshVertex));
        vertex_view.StrideInBytes = static_cast<UINT>(sizeof(MeshVertex));
        command_list_->IASetVertexBuffers(0, 1, &vertex_view);
        D3D12_INDEX_BUFFER_VIEW index_view{};
        index_view.BufferLocation = draw_index_address_;
        index_view.SizeInBytes = uploaded_indices_ * static_cast<UINT>(sizeof(uint32_t));
        index_view.Format = DXGI_FORMAT_R32_UINT;
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        command_list_->DrawIndexedInstanced(uploaded_indices_, 1, 0, 0, 0);
        return true;
    }

    bool D3D12Preview::end_scene(std::string& error)
    {
        if (!available() || !list_open_)
        {
            error = "the Direct3D 12 preview is not ready";
            return false;
        }
        if (device_->GetDeviceRemovedReason() != S_OK)
        {
            device_removed_ = true;
            error = "the Direct3D 12 device was removed";
            return false;
        }
        transition(color_texture_.Get(), color_state_, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = readback_.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint.Offset = 0;
        destination.PlacedFootprint.Footprint.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        destination.PlacedFootprint.Footprint.Width = static_cast<UINT>(width_);
        destination.PlacedFootprint.Footprint.Height = static_cast<UINT>(height_);
        destination.PlacedFootprint.Footprint.Depth = 1;
        destination.PlacedFootprint.Footprint.RowPitch = readback_row_pitch_;
        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource = color_texture_.Get();
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex = 0;
        command_list_->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
        transition(color_texture_.Get(), color_state_, D3D12_RESOURCE_STATE_COMMON);
        transition(depth_texture_.Get(), depth_state_, D3D12_RESOURCE_STATE_COMMON);
        execute_and_wait();
        if (!publish_readback(error))
        {
            return false;
        }
        clear_pending_uploads();
        return true;
    }

    bool D3D12Preview::begin_post_chain(std::string& error)
    {
        if (!available() || !post_available() || !list_open_)
        {
            error = "the Direct3D 12 post chain is not available";
            return false;
        }
        transition(color_texture_.Get(), color_state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        transition(depth_texture_.Get(), depth_state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        post_source_ = kColorSrv;
        post_current_.Reset();
        post_target_b_ = false;
        post_active_ = true;
        return true;
    }

    bool D3D12Preview::begin_post_stage(std::string& error)
    {
        if (!post_active_ || !list_open_)
        {
            error = "the Direct3D 12 post chain is not active";
            return false;
        }
        ID3D12Resource* target = post_target_b_ ? post_texture_b_.Get() : post_texture_a_.Get();
        D3D12_RESOURCE_STATES& target_state = post_target_b_ ? post_b_state_ : post_a_state_;
        transition(target, target_state, D3D12_RESOURCE_STATE_RENDER_TARGET);
        D3D12_CPU_DESCRIPTOR_HANDLE render_target = rtv_cpu(post_target_b_ ? kPostBRtv : kPostARtv);
        command_list_->OMSetRenderTargets(1, &render_target, FALSE, nullptr);
        set_viewport();
        const float clear[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        command_list_->ClearRenderTargetView(render_target, clear, 0, nullptr);
        post_current_ = target;
        return true;
    }

    void D3D12Preview::end_post_stage()
    {
        if (!post_active_)
        {
            return;
        }
        ID3D12Resource* target = post_target_b_ ? post_texture_b_.Get() : post_texture_a_.Get();
        D3D12_RESOURCE_STATES& target_state = post_target_b_ ? post_b_state_ : post_a_state_;
        transition(target, target_state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        post_source_ = post_target_b_ ? kPostBSrv : kPostASrv;
        post_target_b_ = !post_target_b_;
    }

    bool D3D12Preview::end_post_chain(std::string& error)
    {
        if (!post_active_ || !list_open_)
        {
            error = "the Direct3D 12 post chain is not active";
            return false;
        }
        if (device_->GetDeviceRemovedReason() != S_OK)
        {
            device_removed_ = true;
            error = "the Direct3D 12 device was removed";
            return false;
        }
        ID3D12Resource* final_resource = post_current_ ? post_current_.Get() : color_texture_.Get();
        D3D12_RESOURCE_STATES* final_state = &color_state_;
        if (post_current_ && post_current_.Get() == post_texture_a_.Get())
        {
            final_state = &post_a_state_;
        }
        else if (post_current_ && post_current_.Get() == post_texture_b_.Get())
        {
            final_state = &post_b_state_;
        }

        transition(final_resource, *final_state, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = readback_.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint.Offset = 0;
        destination.PlacedFootprint.Footprint.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        destination.PlacedFootprint.Footprint.Width = static_cast<UINT>(width_);
        destination.PlacedFootprint.Footprint.Height = static_cast<UINT>(height_);
        destination.PlacedFootprint.Footprint.Depth = 1;
        destination.PlacedFootprint.Footprint.RowPitch = readback_row_pitch_;
        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource = final_resource;
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex = 0;
        command_list_->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
        transition(final_resource, *final_state, D3D12_RESOURCE_STATE_COMMON);
        if (final_resource != color_texture_.Get())
        {
            transition(color_texture_.Get(), color_state_, D3D12_RESOURCE_STATE_COMMON);
        }
        if (post_texture_a_ && final_resource != post_texture_a_.Get())
        {
            transition(post_texture_a_.Get(), post_a_state_, D3D12_RESOURCE_STATE_COMMON);
        }
        if (post_texture_b_ && final_resource != post_texture_b_.Get())
        {
            transition(post_texture_b_.Get(), post_b_state_, D3D12_RESOURCE_STATE_COMMON);
        }
        transition(depth_texture_.Get(), depth_state_, D3D12_RESOURCE_STATE_COMMON);
        execute_and_wait();
        if (!publish_readback(error))
        {
            return false;
        }
        clear_pending_uploads();
        post_active_ = false;
        post_current_.Reset();
        post_source_ = 0;
        return true;
    }

    bool D3D12Preview::post_available() const
    {
        return color_texture_ && post_texture_a_ && post_texture_b_ && readback_;
    }

    bool D3D12Preview::render_material(
        const ShaderLibrary& library, const TextureLibrary& textures, const Mesh& mesh, uint64_t revision, const std::string& vertex_logical,
        const std::string& pixel_logical, const std::array<Vec4, 256>& vertex_registers, const std::array<Vec4, 224>& pixel_registers,
        const std::map<int, std::string>& samplers, const std::map<int, SamplerState>& sampler_states, const RenderState& state,
        const Vec3& clear_color, std::string& error, const StageExtras& extras)
    {
        if (!begin_scene(clear_color))
        {
            error = "the Direct3D 12 preview is not ready";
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

    bool D3D12Preview::render(const Mesh& mesh, uint64_t revision, const Mat4& view_projection, const Vec3& clear_color, std::string& error)
    {
        if (!begin_scene(clear_color))
        {
            error = "the Direct3D 12 preview is not ready";
            return false;
        }
        if (mesh.vertices.empty() || mesh.indices.empty())
        {
            return end_scene(error);
        }
        if (!upload_mesh(mesh, revision))
        {
            error = "could not upload the Direct3D 12 preview mesh";
            return false;
        }
        if (uploaded_indices_ == 0)
        {
            return end_scene(error);
        }

        std::vector<std::string> names;
        std::vector<D3D12_INPUT_ELEMENT_DESC> elements;
        if (!build_input_elements(scene_vertex_bytes_, names, elements, error))
        {
            return false;
        }
        const RenderState state;
        ComPtr<ID3D12PipelineState> pipeline;
        if (!ensure_pipeline("builtin_scene", scene_vertex_bytes_, scene_pixel_bytes_, elements, state, true, pipeline, error))
        {
            return false;
        }
        D3D12_GPU_VIRTUAL_ADDRESS camera_address = 0;
        void* camera_memory = frame_allocate(sizeof(Mat4), camera_address);
        if (!camera_memory)
        {
            error = "the Direct3D 12 frame constant buffer is full";
            return false;
        }
        std::memcpy(camera_memory, &view_projection, sizeof(Mat4));

        command_list_->SetPipelineState(pipeline.Get());
        D3D12_CPU_DESCRIPTOR_HANDLE render_target = rtv_cpu(kColorRtv);
        D3D12_CPU_DESCRIPTOR_HANDLE depth_target = dsv_cpu(0);
        command_list_->OMSetRenderTargets(1, &render_target, FALSE, &depth_target);
        set_viewport();
        command_list_->SetGraphicsRootConstantBufferView(0, camera_address);
        command_list_->SetGraphicsRootConstantBufferView(1, zero_pixel_registers_va_);
        command_list_->SetGraphicsRootConstantBufferView(2, zero_vertex_int_va_);
        command_list_->SetGraphicsRootConstantBufferView(3, zero_pixel_int_va_);
        command_list_->SetGraphicsRootConstantBufferView(4, zero_vertex_bool_va_);
        command_list_->SetGraphicsRootConstantBufferView(5, zero_pixel_bool_va_);
        const std::map<int, std::string> empty_bindings;
        const std::map<int, SamplerState> empty_states;
        bind_stage_descriptors(nullptr, nullptr, nullptr, empty_bindings, empty_states);

        D3D12_VERTEX_BUFFER_VIEW vertex_view{};
        vertex_view.BufferLocation = draw_vertex_address_;
        vertex_view.SizeInBytes = uploaded_vertices_ * static_cast<UINT>(sizeof(MeshVertex));
        vertex_view.StrideInBytes = static_cast<UINT>(sizeof(MeshVertex));
        command_list_->IASetVertexBuffers(0, 1, &vertex_view);
        D3D12_INDEX_BUFFER_VIEW index_view{};
        index_view.BufferLocation = draw_index_address_;
        index_view.SizeInBytes = uploaded_indices_ * static_cast<UINT>(sizeof(uint32_t));
        index_view.Format = DXGI_FORMAT_R32_UINT;
        command_list_->IASetIndexBuffer(&index_view);
        command_list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        command_list_->DrawIndexedInstanced(uploaded_indices_, 1, 0, 0, 0);
        return end_scene(error);
    }

    bool D3D12Preview::capture(std::vector<uint8_t>& bgra, int& width, int& height, std::string& error)
    {
        if (!last_bgra_valid_ || last_bgra_.empty())
        {
            error = "the Direct3D 12 preview has not rendered a frame";
            return false;
        }
        width = width_;
        height = height_;
        bgra = last_bgra_;
        return true;
    }
} // namespace psl
