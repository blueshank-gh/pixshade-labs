#pragma once

#include "backends/d3d9/backend.h"
#include "core/math_types.h"
#include "render/shader.h"
#include "render/surfaces.h"
#include "render/textures.h"

#include <array>
#include <cstdint>
#include <d3d12.h>
#include <d3d9.h>
#include <map>
#include <string>
#include <vector>
#include <wrl/client.h>

namespace psl
{
    using Microsoft::WRL::ComPtr;

    class D3D12Preview
    {
    public:
        bool create(IDirect3DDevice9* display_device, int width, int height, std::string& error);
        void destroy();

        bool resize(int width, int height, std::string& error);
        bool render(const Mesh& mesh, uint64_t revision, const Mat4& view_projection, const Vec3& clear_color, std::string& error);
        void draw_background(const Vec3& horizon);
        void draw_water(double time, float aspect);

        struct StageExtras
        {
            const std::array<Int4, 256>* vertex_int = nullptr;
            const std::array<Int4, 224>* pixel_int = nullptr;
            const std::array<Bool4, 256>* vertex_bool = nullptr;
            const std::array<Bool4, 224>* pixel_bool = nullptr;
            const std::map<int, std::string>* vertex_samplers = nullptr;
            const std::map<int, SamplerState>* vertex_sampler_states = nullptr;
        };

        bool render_material(
            const ShaderLibrary& library, const TextureLibrary& textures, const Mesh& mesh, uint64_t revision, const std::string& vertex_logical,
            const std::string& pixel_logical, const std::array<Vec4, 256>& vertex_registers, const std::array<Vec4, 224>& pixel_registers,
            const std::map<int, std::string>& samplers, const std::map<int, SamplerState>& sampler_states, const RenderState& state,
            const Vec3& clear_color, std::string& error, const StageExtras& extras = {});
        bool begin_scene(const Vec3& clear_color);
        bool render_pass(
            const ShaderLibrary& library, const TextureLibrary& textures, const Mesh& mesh, uint64_t revision, const std::string& vertex_logical,
            const std::string& pixel_logical, const std::array<Vec4, 256>& vertex_registers, const std::array<Vec4, 224>& pixel_registers,
            const std::map<int, std::string>& samplers, const std::map<int, SamplerState>& sampler_states, const RenderState& state,
            std::string& error, bool post_mode = false, const StageExtras& extras = {});
        bool end_scene(std::string& error);

        bool begin_post_chain(std::string& error);
        bool begin_post_stage(std::string& error);
        void end_post_stage();
        bool end_post_chain(std::string& error);
        bool post_available() const;

        bool capture(std::vector<uint8_t>& bgra, int& width, int& height, std::string& error);

        bool available() const
        {
            return device_ && display_texture_ && !device_removed_;
        }

        int width() const
        {
            return width_;
        }

        int height() const
        {
            return height_;
        }

        IDirect3DTexture9* display_texture() const
        {
            return display_texture_.Get();
        }

    private:
        struct ScreenBinding
        {
            std::vector<uint8_t> bytecode;
            std::string key;
        };

        struct TextureEntry
        {
            ComPtr<ID3D12Resource> texture;
            int width = 0;
            int height = 0;
            UINT srv = 0;
        };

        struct PipelineEntry
        {
            ComPtr<ID3D12PipelineState> pso;
        };

        bool create_device(std::string& error);
        bool create_command_objects(std::string& error);
        bool create_heaps(std::string& error);
        bool create_root_signature(std::string& error);
        bool create_pipeline_resources(std::string& error);
        bool create_targets(int width, int height, std::string& error);
        void release_targets();

        bool create_texture_resource(
            UINT width, UINT height, DXGI_FORMAT format, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags, ComPtr<ID3D12Resource>& resource,
            std::string& error);
        bool create_buffer_resource(
            D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, UINT64 size, ComPtr<ID3D12Resource>& resource, std::string& error);
        bool create_white_texture(std::string& error);

        bool upload_mesh(const Mesh& mesh, uint64_t revision);

        bool ensure_screen_vertex(const ShaderEntry& pixel, ScreenBinding& binding, std::string& error);
        bool build_input_elements(
            const std::vector<uint8_t>& bytecode, std::vector<std::string>& names, std::vector<D3D12_INPUT_ELEMENT_DESC>& elements,
            std::string& error);
        bool ensure_pipeline(
            const std::string& key, const std::vector<uint8_t>& vertex_bytecode, const std::vector<uint8_t>& pixel_bytecode,
            const std::vector<D3D12_INPUT_ELEMENT_DESC>& elements, const RenderState& state, bool use_depth, ComPtr<ID3D12PipelineState>& pipeline,
            std::string& error);

        void set_viewport();
        void transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES& state, D3D12_RESOURCE_STATES after);
        void execute_and_wait();
        bool publish_readback(std::string& error);
        void clear_pending_uploads();

        UINT resolve_srv(const TextureLibrary* textures, const std::string& id);
        UINT texture_srv(const TextureLibrary& textures, const std::string& id);
        void sync_texture_cache(const TextureLibrary& textures);
        bool create_sampler_descriptor(UINT index, const SamplerState& state);
        void bind_stage_descriptors(
            const TextureLibrary* textures, const std::map<int, std::string>* vertex_samplers, const std::map<int, SamplerState>* vertex_states,
            const std::map<int, std::string>& pixel_samplers, const std::map<int, SamplerState>& pixel_states);
        void bind_zero_constant_buffers();
        void draw_fullscreen(const std::vector<uint8_t>& pixel_bytecode, const std::string& key, const Vec4* constants, int count);

        void* frame_allocate(size_t bytes, D3D12_GPU_VIRTUAL_ADDRESS& address);

        D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu(UINT index) const;
        D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu(UINT index) const;
        D3D12_CPU_DESCRIPTOR_HANDLE sampler_cpu(UINT index) const;
        D3D12_GPU_DESCRIPTOR_HANDLE sampler_gpu(UINT index) const;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv_cpu(UINT index) const;
        D3D12_CPU_DESCRIPTOR_HANDLE dsv_cpu(UINT index) const;

        IDirect3DDevice9* display_device_ = nullptr;
        int width_ = 0;
        int height_ = 0;
        bool pipeline_ready_ = false;
        bool device_removed_ = false;
        bool list_open_ = false;
        bool texture_reset_pending_ = false;

        ComPtr<ID3D12Device> device_;
        ComPtr<ID3D12CommandQueue> queue_;
        ComPtr<ID3D12CommandAllocator> allocator_;
        ComPtr<ID3D12GraphicsCommandList> command_list_;
        ComPtr<ID3D12Fence> fence_;
        UINT64 fence_value_ = 0;
        HANDLE fence_event_ = nullptr;

        ComPtr<ID3D12DescriptorHeap> srv_heap_;
        ComPtr<ID3D12DescriptorHeap> sampler_heap_;
        ComPtr<ID3D12DescriptorHeap> rtv_heap_;
        ComPtr<ID3D12DescriptorHeap> dsv_heap_;
        UINT srv_increment_ = 0;
        UINT sampler_increment_ = 0;
        UINT rtv_increment_ = 0;
        UINT dsv_increment_ = 0;

        ComPtr<ID3D12RootSignature> root_signature_;

        ComPtr<ID3D12Resource> color_texture_;
        ComPtr<ID3D12Resource> depth_texture_;
        ComPtr<ID3D12Resource> post_texture_a_;
        ComPtr<ID3D12Resource> post_texture_b_;
        ComPtr<ID3D12Resource> readback_;
        ComPtr<IDirect3DTexture9> display_texture_;
        D3D12_RESOURCE_STATES color_state_ = D3D12_RESOURCE_STATE_COMMON;
        D3D12_RESOURCE_STATES depth_state_ = D3D12_RESOURCE_STATE_COMMON;
        D3D12_RESOURCE_STATES post_a_state_ = D3D12_RESOURCE_STATE_COMMON;
        D3D12_RESOURCE_STATES post_b_state_ = D3D12_RESOURCE_STATE_COMMON;
        UINT readback_row_pitch_ = 0;
        UINT64 readback_size_ = 0;

        ComPtr<ID3D12Resource> white_texture_;

        ComPtr<ID3D12Resource> frame_upload_;
        uint8_t* frame_upload_map_ = nullptr;
        size_t frame_upload_size_ = 0;
        size_t frame_upload_cursor_ = 0;

        ComPtr<ID3D12Resource> zero_vertex_registers_;
        ComPtr<ID3D12Resource> zero_pixel_registers_;
        ComPtr<ID3D12Resource> zero_vertex_int_;
        ComPtr<ID3D12Resource> zero_pixel_int_;
        ComPtr<ID3D12Resource> zero_vertex_bool_;
        ComPtr<ID3D12Resource> zero_pixel_bool_;
        D3D12_GPU_VIRTUAL_ADDRESS zero_vertex_registers_va_ = 0;
        D3D12_GPU_VIRTUAL_ADDRESS zero_pixel_registers_va_ = 0;
        D3D12_GPU_VIRTUAL_ADDRESS zero_vertex_int_va_ = 0;
        D3D12_GPU_VIRTUAL_ADDRESS zero_pixel_int_va_ = 0;
        D3D12_GPU_VIRTUAL_ADDRESS zero_vertex_bool_va_ = 0;
        D3D12_GPU_VIRTUAL_ADDRESS zero_pixel_bool_va_ = 0;

        D3D12_GPU_VIRTUAL_ADDRESS draw_vertex_address_ = 0;
        D3D12_GPU_VIRTUAL_ADDRESS draw_index_address_ = 0;
        uint32_t uploaded_vertices_ = 0;
        uint32_t uploaded_indices_ = 0;

        ComPtr<ID3D12Resource> fullscreen_vertex_buffer_;
        ComPtr<ID3D12Resource> fullscreen_index_buffer_;
        UINT fullscreen_vertex_size_ = 0;
        UINT fullscreen_index_count_ = 0;

        std::vector<uint8_t> scene_vertex_bytes_;
        std::vector<uint8_t> scene_pixel_bytes_;
        std::vector<uint8_t> screen_vertex_bytes_;
        std::vector<uint8_t> background_pixel_bytes_;
        std::vector<uint8_t> water_pixel_bytes_;

        std::map<std::string, ScreenBinding> screen_cache_;
        std::map<std::string, TextureEntry> texture_cache_;
        std::map<std::string, PipelineEntry> pipeline_cache_;
        std::vector<ComPtr<ID3D12Resource>> pending_uploads_;

        UINT texture_srv_next_ = 0;
        uint64_t texture_revision_ = UINT64_MAX;
        UINT frame_srv_cursor_ = 0;
        UINT frame_sampler_cursor_ = 0;

        UINT post_source_ = 0;
        ComPtr<ID3D12Resource> post_current_;
        bool post_target_b_ = false;
        bool post_active_ = false;

        std::vector<uint8_t> last_bgra_;
        bool last_bgra_valid_ = false;
    };
} // namespace psl
