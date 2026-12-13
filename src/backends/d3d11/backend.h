#pragma once

#include "backends/d3d9/backend.h"
#include "core/math_types.h"
#include "render/shader.h"
#include "render/surfaces.h"
#include "render/textures.h"

#include <array>
#include <cstdint>
#include <d3d11.h>
#include <d3d9.h>
#include <map>
#include <string>
#include <vector>
#include <wrl/client.h>

namespace psl
{
    using Microsoft::WRL::ComPtr;

    class D3D11Preview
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

        ID3D11ShaderResourceView* scene_view() const
        {
            return color_srv_.Get();
        }

        ID3D11ShaderResourceView* previous_view() const
        {
            return post_source_;
        }

        ID3D11ShaderResourceView* depth_view() const
        {
            return depth_srv_.Get();
        }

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
        struct ScreenBinding;

        bool create_device(std::string& error);
        bool create_targets(int width, int height, std::string& error);
        void release_targets();
        bool create_pipeline(std::string& error);
        bool upload_mesh(const Mesh& mesh, uint64_t revision);
        bool present_to_display(ID3D11Texture2D* source, std::string& error);

        bool ensure_vertex_shader(const ShaderLibrary& library, const std::string& logical, std::string& error);
        bool ensure_pixel_shader(const ShaderLibrary& library, const std::string& logical, std::string& error);
        bool ensure_screen_vertex(const ShaderEntry& pixel, ScreenBinding& binding, std::string& error);
        bool build_input_layout(const ShaderEntry& entry, ComPtr<ID3D11InputLayout>& layout, std::string& error);
        void bind_common_state();
        void apply_render_state(const RenderState& state);
        void draw_fullscreen(ID3D11PixelShader* shader, const Vec4* constants, int count);
        ID3D11ShaderResourceView* texture_view(const TextureLibrary& textures, const std::string& id, bool srgb);
        ID3D11SamplerState* sampler_for_state(int index, const SamplerState& state);
        void sync_texture_cache(const TextureLibrary& textures);

        struct VertexBinding
        {
            ComPtr<ID3D11VertexShader> shader;
            ComPtr<ID3D11InputLayout> layout;
            uint64_t compiled_at = 0;
        };

        struct PixelBinding
        {
            ComPtr<ID3D11PixelShader> shader;
            uint64_t compiled_at = 0;
        };

        struct ScreenBinding
        {
            ComPtr<ID3D11VertexShader> shader;
            ComPtr<ID3D11InputLayout> layout;
        };

        struct TextureEntry
        {
            ComPtr<ID3D11Texture2D> texture;
            ComPtr<ID3D11ShaderResourceView> view;
            ComPtr<ID3D11ShaderResourceView> view_srgb;
            int width = 0;
            int height = 0;
        };

        struct SamplerEntry
        {
            SamplerState state;
            ComPtr<ID3D11SamplerState> sampler;
        };

        struct StateEntry
        {
            RenderState state;
            ComPtr<ID3D11BlendState> blend;
            ComPtr<ID3D11RasterizerState> raster;
            ComPtr<ID3D11DepthStencilState> depth;
        };

        IDirect3DDevice9* display_device_ = nullptr;
        int width_ = 0;
        int height_ = 0;
        bool pipeline_ready_ = false;
        bool device_removed_ = false;

        ComPtr<ID3D11Device> device_;
        ComPtr<ID3D11DeviceContext> context_;
        ComPtr<ID3D11Texture2D> color_texture_;
        ComPtr<ID3D11RenderTargetView> color_rtv_;
        ComPtr<ID3D11ShaderResourceView> color_srv_;
        ComPtr<ID3D11Texture2D> depth_texture_;
        ComPtr<ID3D11DepthStencilView> depth_dsv_;
        ComPtr<ID3D11ShaderResourceView> depth_srv_;
        ComPtr<ID3D11Texture2D> staging_texture_;
        ComPtr<IDirect3DTexture9> display_texture_;
        ComPtr<ID3D11Texture2D> post_texture_a_;
        ComPtr<ID3D11Texture2D> post_texture_b_;
        ComPtr<ID3D11RenderTargetView> post_rtv_a_;
        ComPtr<ID3D11RenderTargetView> post_rtv_b_;
        ComPtr<ID3D11ShaderResourceView> post_srv_a_;
        ComPtr<ID3D11ShaderResourceView> post_srv_b_;
        ID3D11ShaderResourceView* post_source_ = nullptr;
        ID3D11Texture2D* post_current_ = nullptr;
        bool post_target_b_ = false;
        bool post_active_ = false;
        bool shared_display_ = false;
        ID3D11Texture2D* last_presented_ = nullptr;

        ComPtr<ID3D11VertexShader> vertex_shader_;
        ComPtr<ID3D11PixelShader> pixel_shader_;
        ComPtr<ID3D11InputLayout> input_layout_;
        ComPtr<ID3D11VertexShader> screen_vertex_shader_;
        ComPtr<ID3D11InputLayout> screen_input_layout_;
        ComPtr<ID3D11PixelShader> background_pixel_shader_;
        ComPtr<ID3D11PixelShader> water_pixel_shader_;
        ComPtr<ID3D11Buffer> fullscreen_buffer_;
        ComPtr<ID3D11Buffer> background_vertex_buffer_;
        ComPtr<ID3D11Buffer> background_index_buffer_;
        ComPtr<ID3D11DepthStencilState> background_depth_state_;
        ComPtr<ID3D11Buffer> camera_buffer_;
        ComPtr<ID3D11Buffer> vertex_buffer_;
        ComPtr<ID3D11Buffer> index_buffer_;
        ComPtr<ID3D11DepthStencilState> depth_state_;
        ComPtr<ID3D11RasterizerState> raster_state_;
        ComPtr<ID3D11Buffer> vertex_register_buffer_;
        ComPtr<ID3D11Buffer> pixel_register_buffer_;
        ComPtr<ID3D11Buffer> vertex_int_buffer_;
        ComPtr<ID3D11Buffer> pixel_int_buffer_;
        ComPtr<ID3D11Buffer> vertex_bool_buffer_;
        ComPtr<ID3D11Buffer> pixel_bool_buffer_;
        ComPtr<ID3D11ShaderResourceView> white_view_;
        ComPtr<ID3D11SamplerState> default_sampler_;
        std::map<std::string, VertexBinding> vertex_cache_;
        std::map<std::string, PixelBinding> pixel_cache_;
        std::map<std::string, ScreenBinding> screen_cache_;
        std::map<std::string, TextureEntry> texture_cache_;
        std::map<int, SamplerEntry> sampler_cache_;
        std::vector<StateEntry> state_cache_;

        uint32_t vertex_capacity_ = 0;
        uint32_t index_capacity_ = 0;
        uint64_t uploaded_revision_ = UINT64_MAX;
        uint64_t texture_revision_ = UINT64_MAX;
        const Mesh* uploaded_mesh_ = nullptr;
        uint32_t uploaded_vertices_ = 0;
        uint32_t uploaded_indices_ = 0;
        UINT background_index_count_ = 0;
    };
} // namespace psl
