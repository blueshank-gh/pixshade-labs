#pragma once

#include "data/json.h"
#include "render/shader.h"

#include <cstddef>
#include <string>
#include <vector>

namespace psl
{
    struct ProjectManifest
    {
        int schema = 1;
        std::string name;
        std::string id;
        std::string target_api = "d3d9";
        std::string vertex_profile = "vs_3_0";
        std::string pixel_profile = "ps_3_0";
        bool dx9_compatibility = false;
        ShaderCompileOptions compile_options;
        std::string profile = "generic";
        std::vector<std::string> shader_roots;
        std::vector<std::string> include_roots;
        std::vector<std::string> asset_roots;
        std::vector<std::string> script_roots;
        std::vector<std::string> exclude;
        bool recursive_discovery = true;
        bool recursive_includes = true;
        std::vector<ShaderDiscoveryRule> discovery;
        std::vector<ShaderEntrySpec> entries;
        std::vector<std::string> scenarios;
        bool has_scenarios = false;
        std::string default_scenario;
        std::string scene_graph;
        std::vector<std::string> shader_graphs;
        std::string captures_path;
        std::string state_path;
    };

    struct ProjectCreateOptions
    {
        std::string directory;
        std::string name;
        std::string shader_root = "shaders";
        std::string vertex_profile = "vs_3_0";
        std::string pixel_profile = "ps_3_0";
        bool starter_shaders = true;
        bool starter_graphs = true;
    };

    struct ProjectFileNode
    {
        std::string name;
        std::string path;
        std::string relative;
        bool directory = false;
        bool text = false;
        std::string kind;
        std::vector<ProjectFileNode> children;
    };

    struct ProjectExplorer
    {
        ProjectFileNode root;
        std::size_t files = 0;
        std::size_t directories = 0;
        std::vector<std::string> errors;
    };

    class Project
    {
    public:
        bool open(const std::string& path, std::string& error);
        bool create(const ProjectCreateOptions& options, std::string& error);
        bool save_manifest(std::string& error);
        bool set_target_api(const std::string& api_name, std::string& error);
        bool set_dx9_compatibility(bool enabled, std::string& error);
        bool set_compile_options(const ShaderCompileOptions& options, std::string& error);
        bool copy_to(const std::string& destination, std::string& error) const;
        bool build_explorer(ProjectExplorer& out, std::string& error) const;
        bool add_shader_entries(const std::vector<ShaderEntrySpec>& entries, std::string& error);
        void set_scene_graph(const std::string& path);
        void set_shader_graphs(const std::vector<std::string>& paths);
        void set_scenarios(const std::vector<std::string>& paths);
        void set_default_scenario(const std::string& id);
        void close();
        bool is_open() const;
        bool is_scratch() const;

        const std::string& root() const;
        const std::string& manifest_path() const;
        const std::string& name() const;
        const ProjectManifest& manifest() const;
        Json manifest_json() const;

        ShaderLibraryConfig shader_config() const;
        std::vector<std::string> scenario_paths() const;
        std::string state_path() const;
        std::string captures_directory() const;
        std::string resolve(const std::string& path) const;
        bool resolve_write(const std::string& path, std::string& out, std::string& error) const;
        bool is_inside_root(const std::string& path) const;

        static bool find_manifest_in(const std::string& directory, std::string& manifest_path);

    private:
        bool load_manifest(const std::string& path, std::string& error);
        void make_scratch(const std::string& file_path);

        std::string root_;
        std::string manifest_path_;
        ProjectManifest manifest_;
        Json raw_;
        bool scratch_ = false;
    };
} // namespace psl
