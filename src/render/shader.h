#pragma once

#include <cstdint>
#include <d3d9.h>
#include <map>
#include <string>
#include <vector>
#include <wrl/client.h>

namespace psl
{
    using Microsoft::WRL::ComPtr;

    enum class ShaderStage
    {
        Vertex,
        Pixel,
    };

    struct ShaderDiscoveryRule
    {
        std::string glob;
        ShaderStage stage = ShaderStage::Pixel;
        std::string profile;
        std::string entry = "main";
        std::map<std::string, std::string> macros;
    };

    struct ShaderEntrySpec
    {
        std::string logical;
        std::string path;
        ShaderStage stage = ShaderStage::Pixel;
        std::string profile;
        std::string entry = "main";
        std::map<std::string, std::string> macros;
    };

    struct ShaderLibraryConfig
    {
        std::vector<std::string> roots;
        std::vector<std::string> include_roots;
        std::vector<std::string> exclude;
        std::vector<ShaderDiscoveryRule> discovery;
        std::vector<ShaderEntrySpec> entries;
        bool recursive_discovery = true;
        bool recursive_includes = true;
        std::string vertex_profile = "vs_3_0";
        std::string pixel_profile = "ps_3_0";
    };

    enum class ShaderExportFormat
    {
        Cso,
        Vcs,
        Asm,
    };

    struct ConstantInfo
    {
        std::string name;
        int register_set = 0;
        int register_index = 0;
        int register_count = 0;
        std::string type_name;
        bool is_float4 = false;
    };

    struct SamplerInfo
    {
        std::string name;
        int index = 0;
    };

    struct ShaderEntry
    {
        std::string logical;
        std::string path;
        std::string entry_point = "main";
        ShaderStage stage = ShaderStage::Pixel;
        std::string profile;
        std::map<std::string, std::string> macros;
        std::string error;
        bool compiled = false;
        bool stale = false;
        bool pending = false;
        size_t byte_count = 0;
        uint64_t compiled_at = 0;
        double compile_ms = 0.0;
        std::vector<ConstantInfo> constants;
        std::vector<SamplerInfo> samplers;
        std::vector<std::string> dependencies;
        std::map<std::string, uint64_t> dependency_stamps;
        ComPtr<IDirect3DVertexShader9> vertex_shader;
        ComPtr<IDirect3DPixelShader9> pixel_shader;
    };

    class ShaderLibrary
    {
    public:
        bool initialize(const ShaderLibraryConfig& config, std::string& error);
        void rescan();

        const ShaderLibraryConfig& config() const
        {
            return config_;
        }

        std::string roots_summary() const;

        std::vector<std::string> pixel_shaders() const;
        std::vector<std::string> vertex_shaders() const;
        std::vector<std::string> all_shaders() const;

        ShaderEntry* find(const std::string& logical);
        const ShaderEntry* find(const std::string& logical) const;

        bool compile(const std::string& logical, IDirect3DDevice9* device, std::string& error);
        bool compile_all(IDirect3DDevice9* device, std::vector<std::string>& failures);
        bool export_compiled(const std::string& logical, ShaderExportFormat format, const std::string& path, std::string& error);

        std::vector<std::string> poll_changes();
        std::string take_include_error();

        int compiled_count() const;
        int error_count() const;

    private:
        bool compile_entry(ShaderEntry& entry, IDirect3DDevice9* device);

        ShaderLibraryConfig config_;
        std::map<std::string, ShaderEntry> entries_;
        std::string include_error_;
        std::string duplicate_error_;
    };
} // namespace psl
