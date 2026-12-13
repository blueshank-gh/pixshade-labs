#pragma once

#include "core/math_types.h"
#include "core/sampler.h"
#include "render/surfaces.h"

#include <array>
#include <cstdint>
#include <d3d9.h>
#include <string>
#include <vector>
#include <wrl/client.h>

namespace psl
{
    using Microsoft::WRL::ComPtr;

    enum class BlendMode
    {
        Opaque,
        Alpha,
        Additive,
        Premultiplied,
    };

    const char* blend_name(BlendMode mode);
    BlendMode blend_from_name(const std::string& name);

    enum class CullMode
    {
        None,
        Back,
        Front,
    };

    const char* cull_name(CullMode mode);
    CullMode cull_from_name(const std::string& name);

    struct RenderState
    {
        BlendMode blend = BlendMode::Opaque;
        CullMode cull = CullMode::None;
        bool depth_test = true;
        bool depth_write = true;
        bool wireframe = false;
        Vec3 clear_color{ 0.035f, 0.040f, 0.050f };

        bool operator==(const RenderState& other) const
        {
            return blend == other.blend && cull == other.cull && depth_test == other.depth_test && depth_write == other.depth_write
                && wireframe == other.wireframe;
        }
    };

    struct Int4
    {
        int x = 0;
        int y = 0;
        int z = 0;
        int w = 0;
    };

    struct Bool4
    {
        bool x = false;
        bool y = false;
        bool z = false;
        bool w = false;
    };

    struct DrawRequest
    {
        IDirect3DVertexShader9* vertex_shader = nullptr;
        IDirect3DPixelShader9* pixel_shader = nullptr;
        const std::array<Vec4, 256>* vertex_constants = nullptr;
        const std::array<Vec4, 224>* pixel_constants = nullptr;
        std::array<IDirect3DTexture9*, 16> textures{};
        RenderState state;
        bool screen = false;
        const std::array<Int4, 256>* vertex_int_constants = nullptr;
        const std::array<Int4, 224>* pixel_int_constants = nullptr;
        const std::array<Bool4, 256>* vertex_bool_constants = nullptr;
        const std::array<Bool4, 224>* pixel_bool_constants = nullptr;
        std::array<IDirect3DTexture9*, 16> vertex_textures{};
        std::array<SamplerState, 16> sampler_states{};
        std::array<SamplerState, 16> vertex_sampler_states{};
    };

    struct FrameCounters
    {
        std::uint32_t draw_calls = 0;
        std::uint32_t triangles = 0;
        std::uint32_t texture_binds = 0;
        std::uint32_t constant_bytes = 0;
        std::uint32_t mesh_uploads = 0;
        std::uint32_t state_changes = 0;
        std::uint32_t shader_switches = 0;
    };

    struct GpuTimings
    {
        bool supported = false;
        bool available = false;
        bool draw_available = false;
        double draw_ms = 0.0;
        double scene_ms = 0.0;
        double frame_ms = 0.0;
        std::uint64_t sequence = 0;
    };

    class Renderer
    {
    public:
        bool create(HWND window, int window_width, int window_height, int scene_width, int scene_height, std::string& error);
        void destroy();

        bool begin_scene(const RenderState& state, bool render_to_source = false);
        bool begin_depth(float near_plane, float far_plane, std::string& error);
        void draw_depth(const Mesh& mesh, uint64_t revision, const DrawRequest& request);
        bool restore_scene_target(std::string& error);
        bool begin_post(std::string& error);
        bool begin_post_chain(std::string& error);
        bool begin_post_stage(std::string& error);
        void end_post_stage();
        bool end_post_chain(std::string& error);
        void draw_background(const Vec3& horizon);
        void draw_water_background(double time, float aspect = 0.0f);
        void draw(const Mesh& mesh, uint64_t revision, const DrawRequest& request);
        bool begin_overlay(const RenderState& state);
        bool end_scene_and_present(bool present);

        bool set_scene_size(int width, int height, std::string& error);
        bool set_presentation_interval(DWORD interval, std::string& error);
        bool on_window_resize(int width, int height, std::string& error);
        bool snapshot_scene(std::string& error);
        bool snapshot_bgra(const std::vector<uint8_t>& bgra, int width, int height, std::string& error);

        bool capture(std::vector<uint8_t>& bgra, int& width, int& height, std::string& error);
        bool recover_device(std::string& error);

        IDirect3DDevice9* device() const
        {
            return device_.Get();
        }

        IDirect3DTexture9* scene_texture() const
        {
            return scene_texture_.Get();
        }

        IDirect3DTexture9* scene_source_texture() const
        {
            return scene_source_texture_.Get();
        }

        IDirect3DTexture9* depth_texture() const
        {
            return depth_target_texture_.Get();
        }

        bool post_process_available() const
        {
            return scene_source_surface_ && depth_target_surface_ && depth_target_texture_ && post_surface_a_ && post_surface_b_;
        }

        IDirect3DTexture9* post_input_texture() const
        {
            return post_input_texture_;
        }

        IDirect3DTexture9* intro_texture() const
        {
            return intro_texture_.Get();
        }

        const D3DCAPS9& caps() const
        {
            return caps_;
        }

        IDirect3DVertexShader9* mesh_vertex_shader() const
        {
            return mesh_vertex_shader_.Get();
        }

        IDirect3DPixelShader9* mesh_pixel_shader() const
        {
            return mesh_pixel_shader_.Get();
        }

        int scene_width() const
        {
            return scene_width_;
        }

        int scene_height() const
        {
            return scene_height_;
        }

        int window_width() const
        {
            return window_width_;
        }

        int window_height() const
        {
            return window_height_;
        }

        bool device_lost() const
        {
            return device_lost_;
        }

        std::uint64_t reset_count() const
        {
            return reset_count_;
        }

        double frame_ms() const
        {
            return frame_ms_;
        }

        void reset_frame_counters()
        {
            frame_counters_ = FrameCounters{};
        }

        const FrameCounters& frame_counters() const
        {
            return frame_counters_;
        }

        bool gpu_timing_supported() const
        {
            return gpu_timings_.supported;
        }

        const GpuTimings& gpu_timings() const
        {
            return gpu_timings_;
        }

        void poll_gpu_timings();

    private:
        struct GpuQueryFrame
        {
            ComPtr<IDirect3DQuery9> draw_begin;
            ComPtr<IDirect3DQuery9> draw_end;
            ComPtr<IDirect3DQuery9> scene_begin;
            ComPtr<IDirect3DQuery9> scene_end;
            ComPtr<IDirect3DQuery9> frame_end;
            bool pending = false;
            bool draw_started = false;
            bool draw_ended = false;
            bool scene_started = false;
            bool scene_ended = false;
            bool frame_ended = false;
        };

        bool create_device(std::string& error);
        bool create_gpu_queries();
        void release_gpu_queries();
        void begin_gpu_scene();
        void end_gpu_scene();
        void begin_gpu_draw();
        void end_gpu_draw();
        void end_gpu_frame();
        bool issue_gpu_query(IDirect3DQuery9* query);
        bool create_scene_targets(int width, int height, std::string& error);
        bool create_post_targets(int width, int height, std::string& error);
        void release_scene_targets();
        void apply_state(const RenderState& state);
        bool upload_mesh(const Mesh& mesh, uint64_t revision);
        bool create_screen_shader(std::string& error);
        bool create_background_resources(std::string& error);
        bool create_background_buffers(std::string& error);
        bool recreate_default_resources(std::string& error);
        void set_render_state(D3DRENDERSTATETYPE state, DWORD value);
        void set_texture(DWORD stage, IDirect3DTexture9* texture);
        void set_vertex_shader(IDirect3DVertexShader9* shader);
        void set_pixel_shader(IDirect3DPixelShader9* shader);

        HWND window_ = nullptr;
        int window_width_ = 1280;
        int window_height_ = 720;
        int scene_width_ = 1280;
        int scene_height_ = 720;
        bool device_lost_ = false;
        std::uint64_t reset_count_ = 0;

        ComPtr<IDirect3D9Ex> d3d_;
        ComPtr<IDirect3DDevice9Ex> device_;
        ComPtr<IDirect3DSurface9> scene_surface_;
        ComPtr<IDirect3DTexture9> scene_texture_;
        ComPtr<IDirect3DTexture9> scene_source_texture_;
        ComPtr<IDirect3DSurface9> scene_source_surface_;
        ComPtr<IDirect3DTexture9> depth_target_texture_;
        ComPtr<IDirect3DSurface9> depth_target_surface_;
        ComPtr<IDirect3DSurface9> depth_target_stencil_;
        ComPtr<IDirect3DTexture9> post_texture_a_;
        ComPtr<IDirect3DTexture9> post_texture_b_;
        ComPtr<IDirect3DSurface9> post_surface_a_;
        ComPtr<IDirect3DSurface9> post_surface_b_;
        IDirect3DTexture9* post_input_texture_ = nullptr;
        bool post_target_b_ = false;
        bool post_chain_active_ = false;
        Vec4 depth_params_{ 1.0f, 12000.0f, 0.0f, 0.0f };
        bool scene_to_source_ = false;
        ComPtr<IDirect3DTexture9> intro_texture_;
        ComPtr<IDirect3DSurface9> depth_surface_;
        D3DCAPS9 caps_{};
        D3DPRESENT_PARAMETERS present_{};

        static constexpr int kGpuQueryFrames = 8;
        std::array<GpuQueryFrame, kGpuQueryFrames> gpu_queries_{};
        int gpu_next_query_ = 0;
        int gpu_active_query_ = -1;
        std::uint64_t gpu_timestamp_frequency_ = 0;
        std::uint64_t gpu_sequence_ = 0;
        GpuTimings gpu_timings_{};

        ComPtr<IDirect3DVertexDeclaration9> vertex_declaration_;
        ComPtr<IDirect3DVertexBuffer9> vertex_buffer_;
        ComPtr<IDirect3DIndexBuffer9> index_buffer_;
        uint32_t vertex_capacity_ = 0;
        uint32_t index_capacity_ = 0;
        uint64_t uploaded_revision_ = 0;
        uint32_t uploaded_vertices_ = 0;
        uint32_t uploaded_indices_ = 0;

        ComPtr<IDirect3DVertexShader9> screen_shader_;
        ComPtr<IDirect3DVertexShader9> mesh_vertex_shader_;
        ComPtr<IDirect3DPixelShader9> mesh_pixel_shader_;
        ComPtr<IDirect3DVertexShader9> depth_vertex_shader_;
        ComPtr<IDirect3DPixelShader9> depth_shader_;
        ComPtr<IDirect3DPixelShader9> background_shader_;
        ComPtr<IDirect3DPixelShader9> water_shader_;
        ComPtr<IDirect3DVertexBuffer9> background_vertex_buffer_;
        ComPtr<IDirect3DIndexBuffer9> background_index_buffer_;
        double frame_ms_ = 0.0;
        FrameCounters frame_counters_{};
    };
} // namespace psl
