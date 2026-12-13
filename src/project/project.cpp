#include "project.h"

#include "core/graphics_api.h"
#include "data/json.h"
#include "data/util.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>

namespace psl
{
    namespace fs = std::filesystem;

    namespace
    {
        std::vector<std::string> read_string_list(const Json* value)
        {
            std::vector<std::string> result;
            if (!value)
            {
                return result;
            }
            if (value->is_string())
            {
                std::string text = trim_string(value->as_string());
                if (!text.empty())
                {
                    result.push_back(text);
                }
            }
            else if (value->is_array())
            {
                for (const Json& item : value->as_array())
                {
                    if (!item.is_string())
                    {
                        continue;
                    }
                    std::string text = trim_string(item.as_string());
                    if (!text.empty())
                    {
                        result.push_back(text);
                    }
                }
            }
            return result;
        }

        ShaderStage stage_from_text(const std::string& text, ShaderStage fallback)
        {
            std::string value = lowercase(text);
            if (value == "ps" || value == "pixel" || value == "pixelshader")
            {
                return ShaderStage::Pixel;
            }
            if (value == "vs" || value == "vertex" || value == "vertexshader")
            {
                return ShaderStage::Vertex;
            }
            return fallback;
        }

        std::map<std::string, std::string> read_macros(const Json* value)
        {
            std::map<std::string, std::string> macros;
            if (!value || !value->is_object())
            {
                return macros;
            }
            for (const Json::Member& member : value->as_object())
            {
                if (member.second.is_string())
                {
                    macros[member.first] = member.second.as_string();
                }
                else if (member.second.is_number())
                {
                    macros[member.first] = format_float(static_cast<float>(member.second.as_number()));
                }
                else if (member.second.is_bool())
                {
                    macros[member.first] = member.second.as_bool() ? "1" : "0";
                }
            }
            return macros;
        }

        std::string default_profile_for_stage(ShaderStage stage)
        {
            return stage == ShaderStage::Pixel ? "ps_3_0" : "vs_3_0";
        }

        std::string temp_directory()
        {
            std::error_code code;
            fs::path path = fs::temp_directory_path(code);
            return code ? std::string(".") : path.string();
        }

        std::string scratch_profile(const std::string& file_name, ShaderStage stage)
        {
            std::string name = lowercase(file_name);
            if (name.find("2x") != std::string::npos || name.find("_2_") != std::string::npos || name.find("2_b") != std::string::npos)
            {
                return stage == ShaderStage::Pixel ? "ps_2_b" : "vs_2_0";
            }
            return default_profile_for_stage(stage);
        }

        std::string stage_text(ShaderStage stage)
        {
            return stage == ShaderStage::Pixel ? "ps" : "vs";
        }

        bool validate_shader_profile(GraphicsApi api, ShaderStage stage, const std::string& profile, std::string& message)
        {
            if (profile.empty())
            {
                return true;
            }
            const bool vertex = is_vertex_profile(profile);
            if (!vertex && !is_pixel_profile(profile))
            {
                message = "shader profile \"" + profile + "\" must start with vs_ or ps_";
                return false;
            }
            if ((stage == ShaderStage::Vertex) != vertex)
            {
                message = "shader profile \"" + profile + "\" does not match its stage";
                return false;
            }
            if (!graphics_api_supports_profile(api, profile))
            {
                message = "shader profile \"" + profile + "\" is not valid for " + graphics_api_label(api);
                return false;
            }
            return true;
        }

        Json string_array_json(const std::vector<std::string>& values)
        {
            Json array = Json::Array{};
            for (const std::string& value : values)
            {
                array.push(value);
            }
            return array;
        }

        Json macros_json(const std::map<std::string, std::string>& macros)
        {
            Json object = Json::Object{};
            for (const auto& [name, value] : macros)
            {
                object.set(name, value);
            }
            return object;
        }

        Json manifest_json_for(const ProjectManifest& manifest, const Json& raw)
        {
            Json document = raw.is_object() ? raw : Json(Json::Object{});
            document.set("schema", manifest.schema);
            document.set("name", manifest.name);
            document.set("id", manifest.id);
            document.set("profile", manifest.profile);

            Json target = Json::Object{};
            target.set("api", manifest.target_api);
            target.set("vs", manifest.vertex_profile);
            target.set("ps", manifest.pixel_profile);
            target.set("dx9Compatibility", manifest.dx9_compatibility);
            target.set("optimization", manifest.compile_options.optimization);
            target.set("columnMajor", manifest.compile_options.column_major);
            target.set("debugInfo", manifest.compile_options.debug_info);
            target.set("warningsAsErrors", manifest.compile_options.warnings_as_errors);
            target.set("ieeeStrict", manifest.compile_options.ieee_strict);
            target.set("avoidFlowControl", manifest.compile_options.avoid_flow_control);
            target.set("preferFlowControl", manifest.compile_options.prefer_flow_control);
            target.set("partialPrecision", manifest.compile_options.partial_precision);
            document.set("target", target);

            document.set("shaderRoots", string_array_json(manifest.shader_roots));
            document.set("includeRoots", string_array_json(manifest.include_roots));
            document.set("assetRoots", string_array_json(manifest.asset_roots));
            document.set("scriptRoots", string_array_json(manifest.script_roots));
            document.set("exclude", string_array_json(manifest.exclude));
            document.set("recursiveDiscovery", manifest.recursive_discovery);
            document.set("recursiveIncludes", manifest.recursive_includes);

            Json discovery = Json::Array{};
            for (const ShaderDiscoveryRule& rule : manifest.discovery)
            {
                Json item = Json::Object{};
                item.set("glob", rule.glob);
                item.set("stage", stage_text(rule.stage));
                item.set("profile", rule.profile);
                item.set("entry", rule.entry);
                item.set("macros", macros_json(rule.macros));
                discovery.push(item);
            }
            document.set("discovery", discovery);

            Json entries = Json::Array{};
            for (const ShaderEntrySpec& spec : manifest.entries)
            {
                Json item = Json::Object{};
                item.set("name", spec.logical);
                item.set("file", spec.path);
                item.set("stage", stage_text(spec.stage));
                item.set("profile", spec.profile);
                item.set("entry", spec.entry);
                item.set("macros", macros_json(spec.macros));
                entries.push(item);
            }
            document.set("entries", entries);

            document.set("scenarios", string_array_json(manifest.scenarios));
            document.set("defaultScenario", manifest.default_scenario);
            document.set("sceneGraph", manifest.scene_graph);
            document.set("shaderGraphs", string_array_json(manifest.shader_graphs));
            document.set("captures", manifest.captures_path);
            document.set("state", manifest.state_path);
            return document;
        }

        bool inside_root(const std::string& path, const std::string& root)
        {
            std::error_code code;
            fs::path relative = fs::relative(fs::path(path), fs::path(root), code);
            if (code || relative.empty())
            {
                return false;
            }
            std::string text = relative.generic_string();
            return text != ".." && text.rfind("../", 0) != 0;
        }

        void absolutize_outside_root(Json& list, const std::string& root, const std::string& resolve_root)
        {
            if (!list.is_array())
            {
                return;
            }
            for (Json& item : list.array())
            {
                if (!item.is_string())
                {
                    continue;
                }
                std::string value = item.as_string();
                if (value.empty() || fs::path(value).is_absolute())
                {
                    continue;
                }
                std::string resolved = normalized_path(path_join(resolve_root, value));
                if (!inside_root(resolved, root))
                {
                    item = Json(resolved);
                }
            }
        }

        bool copy_project_tree(const std::string& source, const std::string& destination, std::string& error)
        {
            std::error_code code;
            fs::create_directories(fs::path(destination), code);
            if (code)
            {
                error = "could not create " + destination;
                return false;
            }
            fs::recursive_directory_iterator iterator(source, fs::directory_options::skip_permission_denied, code);
            if (code)
            {
                error = "could not read " + source;
                return false;
            }
            for (const fs::directory_entry& entry : iterator)
            {
                std::error_code relative_error;
                fs::path relative = fs::relative(entry.path(), source, relative_error);
                if (relative_error)
                {
                    continue;
                }
                std::string first = relative.generic_string();
                std::string top = first.substr(0, first.find('/'));
                if (top == ".psl" || top == "captures")
                {
                    if (entry.is_directory(code))
                    {
                        iterator.disable_recursion_pending();
                    }
                    continue;
                }
                if (lowercase(relative.filename().string()) == "psl.project.json")
                {
                    continue;
                }
                fs::path target = fs::path(destination) / relative;
                if (entry.is_directory(code))
                {
                    fs::create_directories(target, code);
                }
                else if (entry.is_regular_file(code))
                {
                    fs::create_directories(target.parent_path(), code);
                    fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing, code);
                }
                if (code)
                {
                    error = "could not copy " + normalized_path(entry.path().string());
                    return false;
                }
            }
            return true;
        }

        struct ExplorerNode
        {
            std::string name;
            std::string path;
            std::string relative;
            bool directory = false;
            bool text = false;
            std::string kind;
            std::map<std::string, ExplorerNode> children;
        };

        struct ExplorerFile
        {
            std::string canonical;
            std::string path;
            std::string relative;
            std::string kind;
            bool text = false;
        };

        std::string explorer_display_path(const fs::path& path)
        {
            std::error_code code;
            fs::path canonical = fs::weakly_canonical(path, code);
            if (code)
            {
                canonical = fs::absolute(path, code);
                if (code)
                {
                    return path.string();
                }
            }
            std::string text = canonical.string();
            std::replace(text.begin(), text.end(), '/', '\\');
            return text;
        }

        std::vector<std::string> split_path_label(const std::string& label)
        {
            std::vector<std::string> parts;
            std::string current;
            for (char character : label)
            {
                if (character == '/' || character == '\\')
                {
                    if (!current.empty())
                    {
                        parts.push_back(current);
                        current.clear();
                    }
                }
                else
                {
                    current.push_back(character);
                }
            }
            if (!current.empty())
            {
                parts.push_back(current);
            }
            return parts;
        }

        std::string explorer_relative_label(const std::string& project_root, const std::string& absolute)
        {
            std::error_code code;
            fs::path relative = fs::relative(fs::path(normalized_path(absolute)), fs::path(normalized_path(project_root)), code);
            if (!code && !relative.empty())
            {
                std::string generic = relative.generic_string();
                std::size_t relative_parts = 0;
                for (const fs::path& part : relative)
                {
                    (void)part;
                    ++relative_parts;
                }
                if (generic != ".." && generic.rfind("../", 0) != 0 && relative_parts > 0)
                {
                    std::vector<fs::path> parts;
                    for (const fs::path& part : fs::path(absolute))
                    {
                        parts.push_back(part);
                    }
                    if (relative_parts <= parts.size())
                    {
                        std::string label;
                        for (std::size_t index = parts.size() - relative_parts; index < parts.size(); ++index)
                        {
                            if (!label.empty())
                            {
                                label.push_back('/');
                            }
                            label += parts[index].generic_string();
                        }
                        return label;
                    }
                }
            }
            return fs::path(absolute).generic_string();
        }

        bool explorer_editable_extension(const std::string& extension)
        {
            static const std::set<std::string> editable = { ".hlsl", ".hlsli", ".fx",   ".h",  ".hpp", ".c",   ".cpp",
                                                            ".cc",   ".lua",   ".json", ".md", ".txt", ".ini", ".asm" };
            return editable.find(extension) != editable.end();
        }

        std::string explorer_kind(const std::string& extension)
        {
            if (extension == ".hlsl" || extension == ".hlsli" || extension == ".fx")
            {
                return "shader";
            }
            if (extension == ".h" || extension == ".hpp")
            {
                return "include";
            }
            if (extension == ".lua")
            {
                return "script";
            }
            if (extension == ".obj" || extension == ".mtl")
            {
                return "mesh";
            }
            if (extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".dds" || extension == ".tga")
            {
                return "image";
            }
            if (extension == ".json" || extension == ".ini")
            {
                return "config";
            }
            if (extension == ".txt" || extension == ".md" || extension == ".asm")
            {
                return "text";
            }
            return "other";
        }

        bool explorer_skipped_directory(const std::string& name)
        {
            static const std::set<std::string> skipped = { ".git", ".psl", "build", "captures",        "third_party", "node_modules",
                                                           ".vs",  "bin",  "obj",   "_cpack_packages", "dist" };
            return skipped.find(lowercase(name)) != skipped.end();
        }

        bool explorer_node_less(const ProjectFileNode& left, const ProjectFileNode& right)
        {
            if (left.directory != right.directory)
            {
                return left.directory && !right.directory;
            }
            std::string left_name = lowercase(left.name);
            std::string right_name = lowercase(right.name);
            if (left_name != right_name)
            {
                return left_name < right_name;
            }
            return left.name < right.name;
        }

        const std::size_t kExplorerMaxFiles = 4000;
        const int kExplorerMaxDepth = 12;

        class ExplorerBuilder
        {
        public:
            ExplorerBuilder(const std::string& project_root, ProjectExplorer& out)
                : project_root_(project_root)
                , out_(out)
            {
            }

            void add_root(const std::string& path, const std::set<std::string>& extensions)
            {
                if (path.empty())
                {
                    return;
                }
                std::error_code code;
                fs::path candidate(path);
                if (fs::is_directory(candidate, code))
                {
                    walk(path, extensions);
                    return;
                }
                if (code)
                {
                    report("could not inspect root " + path + ": " + code.message());
                    return;
                }
                code.clear();
                if (fs::is_regular_file(candidate, code))
                {
                    if (extensions.find(lowercase(candidate.extension().string())) != extensions.end())
                    {
                        add_file(candidate, std::string(), std::string());
                    }
                    return;
                }
                report("missing root " + path);
            }

            bool add_file(const fs::path& path, const std::string& kind, const std::string& relative)
            {
                std::string extension = lowercase(path.extension().string());
                std::string absolute = explorer_display_path(path);
                std::string label = relative;
                if (label.empty())
                {
                    label = explorer_relative_label(project_root_, absolute);
                }
                std::string canonical = normalized_path(absolute);
                if (!seen_.insert(canonical).second)
                {
                    return true;
                }
                if (files_.size() >= kExplorerMaxFiles)
                {
                    note_file_cap();
                    return false;
                }
                ExplorerFile file;
                file.canonical = canonical;
                file.path = absolute;
                file.relative = label;
                file.kind = kind.empty() ? explorer_kind(extension) : kind;
                file.text = explorer_editable_extension(extension);
                files_.push_back(std::move(file));
                return true;
            }

            bool add_directory(const fs::path& path)
            {
                std::string absolute = explorer_display_path(path);
                std::string canonical = normalized_path(absolute);
                if (!seen_directories_.insert(canonical).second)
                {
                    return true;
                }
                ExplorerFile directory;
                directory.canonical = canonical;
                directory.path = absolute;
                directory.relative = explorer_relative_label(project_root_, absolute);
                directory.kind = "folder";
                directory.text = false;
                directories_.push_back(std::move(directory));
                return true;
            }

            void finish(ProjectExplorer& out, const std::string& root_name, const std::string& root_path)
            {
                ExplorerNode root;
                root.name = root_name;
                root.path = root_path;
                root.directory = true;
                for (const ExplorerFile& file : files_)
                {
                    insert_file(root, file);
                }
                for (const ExplorerFile& directory : directories_)
                {
                    insert_directory(root, directory);
                }
                out.root = convert_node(root);
                out.files = 0;
                out.directories = 0;
                count_nodes(out.root, out.files, out.directories);
            }

        private:
            void walk(const std::string& path, const std::set<std::string>& extensions)
            {
                std::error_code code;
                fs::recursive_directory_iterator iterator(fs::path(path), fs::directory_options::skip_permission_denied, code);
                if (code)
                {
                    report("could not read " + path + ": " + code.message());
                    return;
                }
                fs::recursive_directory_iterator end;
                for (; iterator != end; iterator.increment(code))
                {
                    if (code)
                    {
                        report("could not read " + path + ": " + code.message());
                        code.clear();
                        break;
                    }
                    if (file_cap_hit_)
                    {
                        break;
                    }
                    const fs::directory_entry& entry = *iterator;
                    std::string name = entry.path().filename().string();
                    if (name.empty())
                    {
                        continue;
                    }
                    if (name.front() == '.')
                    {
                        std::error_code hidden_code;
                        if (entry.is_directory(hidden_code))
                        {
                            iterator.disable_recursion_pending();
                        }
                        continue;
                    }
                    std::error_code entry_code;
                    bool directory = entry.is_directory(entry_code);
                    if (entry_code)
                    {
                        report("could not inspect " + explorer_display_path(entry.path()));
                        continue;
                    }
                    if (directory)
                    {
                        if (explorer_skipped_directory(name))
                        {
                            iterator.disable_recursion_pending();
                            continue;
                        }
                        if (iterator.depth() >= kExplorerMaxDepth)
                        {
                            iterator.disable_recursion_pending();
                            note_depth_cap();
                            continue;
                        }
                        add_directory(entry.path());
                        std::error_code symlink_code;
                        if (entry.is_symlink(symlink_code))
                        {
                            iterator.disable_recursion_pending();
                        }
                        continue;
                    }
                    bool regular = entry.is_regular_file(entry_code);
                    if (entry_code || !regular)
                    {
                        continue;
                    }
                    if (iterator.depth() >= kExplorerMaxDepth)
                    {
                        note_depth_cap();
                        continue;
                    }
                    std::string extension = lowercase(entry.path().extension().string());
                    if (!extensions.empty() && extensions.find(extension) == extensions.end())
                    {
                        continue;
                    }
                    if (!add_file(entry.path(), std::string(), std::string()))
                    {
                        break;
                    }
                }
                if (code)
                {
                    report("could not read " + path + ": " + code.message());
                }
            }

            void insert_file(ExplorerNode& root, const ExplorerFile& file)
            {
                std::vector<std::string> parts = split_path_label(file.relative);
                if (parts.empty())
                {
                    return;
                }
                std::size_t count = parts.size();
                std::vector<std::string> directory_paths(count);
                fs::path current(file.path);
                for (std::size_t index = count - 1; index > 0; --index)
                {
                    current = current.parent_path();
                    directory_paths[index - 1] = explorer_display_path(current);
                }
                ExplorerNode* node = &root;
                std::string accumulated;
                for (std::size_t index = 0; index < count; ++index)
                {
                    if (!accumulated.empty())
                    {
                        accumulated.push_back('/');
                    }
                    accumulated += parts[index];
                    bool leaf = index + 1 == count;
                    std::string key = leaf ? file.canonical : normalized_path(directory_paths[index]);
                    std::map<std::string, ExplorerNode>::iterator found = node->children.find(key);
                    if (found == node->children.end())
                    {
                        ExplorerNode child;
                        child.name = parts[index];
                        child.relative = accumulated;
                        child.directory = !leaf;
                        if (leaf)
                        {
                            child.path = file.path;
                            child.kind = file.kind;
                            child.text = file.text;
                        }
                        else
                        {
                            child.path = directory_paths[index];
                        }
                        found = node->children.emplace(key, std::move(child)).first;
                    }
                    node = &found->second;
                }
            }

            void insert_directory(ExplorerNode& root, const ExplorerFile& directory)
            {
                std::vector<std::string> parts = split_path_label(directory.relative);
                if (parts.empty())
                {
                    return;
                }
                std::size_t count = parts.size();
                std::vector<std::string> directory_paths(count);
                fs::path current(directory.path);
                for (std::size_t index = count; index > 0; --index)
                {
                    directory_paths[index - 1] = explorer_display_path(current);
                    current = current.parent_path();
                }
                ExplorerNode* node = &root;
                std::string accumulated;
                for (std::size_t index = 0; index < count; ++index)
                {
                    if (!accumulated.empty())
                    {
                        accumulated.push_back('/');
                    }
                    accumulated += parts[index];
                    bool leaf = index + 1 == count;
                    std::string key = normalized_path(directory_paths[index]);
                    std::map<std::string, ExplorerNode>::iterator found = node->children.find(key);
                    if (found == node->children.end())
                    {
                        ExplorerNode child;
                        child.name = parts[index];
                        child.relative = accumulated;
                        child.directory = true;
                        child.path = directory_paths[index];
                        child.kind = "folder";
                        found = node->children.emplace(key, std::move(child)).first;
                    }
                    else if (leaf)
                    {
                        found->second.directory = true;
                        found->second.path = directory_paths[index];
                        found->second.kind = "folder";
                    }
                    node = &found->second;
                }
            }

            ProjectFileNode convert_node(const ExplorerNode& node) const
            {
                ProjectFileNode result;
                result.name = node.name;
                result.path = node.path;
                result.relative = node.relative;
                result.directory = node.directory;
                result.text = node.text;
                result.kind = node.kind;
                result.children.reserve(node.children.size());
                for (const auto& item : node.children)
                {
                    result.children.push_back(convert_node(item.second));
                }
                std::sort(result.children.begin(), result.children.end(), explorer_node_less);
                return result;
            }

            void count_nodes(const ProjectFileNode& node, std::size_t& files, std::size_t& directories) const
            {
                for (const ProjectFileNode& child : node.children)
                {
                    if (child.directory)
                    {
                        ++directories;
                    }
                    else
                    {
                        ++files;
                    }
                    count_nodes(child, files, directories);
                }
            }

            void report(const std::string& message)
            {
                out_.errors.push_back(message);
            }

            void note_file_cap()
            {
                if (!file_cap_hit_)
                {
                    file_cap_hit_ = true;
                    report("explorer file limit (4000) reached. The tree is incomplete");
                }
            }

            void note_depth_cap()
            {
                if (!depth_cap_hit_)
                {
                    depth_cap_hit_ = true;
                    report("explorer depth limit (12) reached. The tree is incomplete");
                }
            }

            std::string project_root_;
            ProjectExplorer& out_;
            std::set<std::string> seen_;
            std::set<std::string> seen_directories_;
            std::vector<ExplorerFile> files_;
            std::vector<ExplorerFile> directories_;
            bool file_cap_hit_ = false;
            bool depth_cap_hit_ = false;
        };

        const char* kStarterVertexShader = R"(struct VS_INPUT
{
    float4 pos : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

struct VS_OUTPUT
{
    float4 pos : POSITION;
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
};

float4x4 cModelViewProj : register(c4);

VS_OUTPUT main(const VS_INPUT input)
{
    VS_OUTPUT output;
    output.pos = mul(float4(input.pos.xyz, 1.0f), cModelViewProj);
    output.normal = input.normal;
    output.uv = input.uv;
    return output;
}
)";

        const char* kStarterPixelShader = R"(struct PS_INPUT
{
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
};

float4 main(const PS_INPUT input) : COLOR
{
    float3 normal = normalize(input.normal);
    float light = saturate(dot(normal, normalize(float3(0.4f, 0.8f, 0.2f))) * 0.5f + 0.5f);
    float3 base = lerp(float3(0.035f, 0.055f, 0.095f), float3(0.35f, 0.62f, 0.92f), light);
    float bands = 0.5f + 0.5f * sin((input.uv.x + input.uv.y) * 24.0f);
    base += float3(0.02f, 0.05f, 0.08f) * bands;
    return float4(base, 1.0f);
}
)";

        const char* kStarterShaderGraph = R"({
  "schema": 3,
  "kind": "shader",
  "name": "starter",
  "nodes": [
    {
      "id": 1,
      "type": "shader.program",
      "pos": [ 80, 120 ],
      "params": { "name": "Main", "pixel": "starter_ps30", "vertex": "starter_vs30" }
    },
    {
      "id": 2,
      "type": "shader.material_output",
      "pos": [ 420, 120 ],
      "params": {}
    }
  ],
  "links": [
    { "from": { "node": 1, "port": 0 }, "to": { "node": 2, "port": 0 } }
  ]
}
)";

        const char* kStarterSceneGraph = R"({
  "schema": 3,
  "kind": "scene",
  "name": "starter-scene",
  "nodes": [
    {
      "id": 1,
      "type": "scene.sphere",
      "pos": [ 80, 120 ],
      "params": { "radius": 100.0, "segments": 48, "rings": 24 }
    },
    {
      "id": 3,
      "type": "scene.object",
      "pos": [ 300, 120 ],
      "params": { "material": "starter", "surface": "object", "translation": [ 0, 0, 0 ], "rotation": [ 0, 0, 0 ], "scale": [ 1, 1, 1 ] }
    },
    {
      "id": 2,
      "type": "scene.output",
      "pos": [ 540, 120 ],
      "params": {}
    }
  ],
  "links": [
    { "from": { "node": 1, "port": 0 }, "to": { "node": 3, "port": 0 } },
    { "from": { "node": 3, "port": 0 }, "to": { "node": 2, "port": 0 } }
  ]
}
)";

        const char* kStarterScenario = R"({
  "id": "starter",
  "label": "Starter",
  "pixel": "starter_ps30",
  "vertex": "starter_vs30",
  "surface": "object",
  "render": {
    "blend": "opaque",
    "cull": "none",
    "depth_test": true,
    "depth_write": true,
    "wireframe": false,
    "clear_color": [ 0.035, 0.04, 0.05 ]
  },
  "surface_params": {
    "auto_model_translation": false
  },
  "pixel_registers": {},
  "vertex_registers": {},
  "samplers": {},
  "animation": "none"
}
)";
    } // namespace

    bool Project::open(const std::string& path, std::string& error)
    {
        close();
        if (path.empty())
        {
            error = "no project path was provided";
            return false;
        }

        std::string absolute = absolute_path(path);
        if (!file_exists(absolute) && !directory_exists(absolute))
        {
            error = "project path does not exist: " + absolute;
            return false;
        }

        if (directory_exists(absolute))
        {
            std::string manifest;
            if (!find_manifest_in(absolute, manifest))
            {
                error = "no psl.project.json found in " + absolute;
                return false;
            }
            return load_manifest(manifest, error);
        }

        std::string extension = lowercase(fs::path(absolute).extension().string());
        std::string name = file_name(absolute);

        if (extension == ".pslproj" || lowercase(name) == "psl.project.json" || lowercase(name) == "psl.project")
        {
            return load_manifest(absolute, error);
        }

        if (extension == ".hlsl" || extension == ".hlsli" || extension == ".fx" || extension == ".cg" || extension == ".glsl")
        {
            make_scratch(absolute);
            return true;
        }

        if (extension == ".json")
        {
            Json document;
            std::string parse_error;
            if (!Json::load_file(absolute, document, parse_error))
            {
                error = parse_error;
                return false;
            }

            if (document.has("project"))
            {
                std::string referenced = document.get_string("project");
                if (!referenced.empty())
                {
                    std::string resolved = referenced;
                    if (!fs::path(referenced).is_absolute())
                    {
                        resolved = path_join(parent_path(absolute), referenced);
                    }
                    return open(resolved, error);
                }
            }

            if (document.has("shaderRoots") || document.has("discovery") || document.has("entries") || document.has("schema"))
            {
                return load_manifest(absolute, error);
            }

            std::string directory = parent_path(absolute);
            for (int depth = 0; depth < 4 && !directory.empty(); ++depth)
            {
                std::string manifest;
                if (find_manifest_in(directory, manifest))
                {
                    return load_manifest(manifest, error);
                }
                std::string parent = parent_path(directory);
                if (parent == directory)
                {
                    break;
                }
                directory = parent;
            }

            error = "could not find a project manifest for " + absolute;
            return false;
        }

        error = "unsupported project path: " + absolute;
        return false;
    }

    void Project::close()
    {
        root_.clear();
        manifest_path_.clear();
        manifest_ = ProjectManifest{};
        scratch_ = false;
    }

    bool Project::is_open() const
    {
        return !root_.empty();
    }

    bool Project::is_scratch() const
    {
        return scratch_;
    }

    const std::string& Project::root() const
    {
        return root_;
    }

    const std::string& Project::manifest_path() const
    {
        return manifest_path_;
    }

    const std::string& Project::name() const
    {
        return manifest_.name;
    }

    const ProjectManifest& Project::manifest() const
    {
        return manifest_;
    }

    bool Project::load_manifest(const std::string& path, std::string& error)
    {
        Json document;
        if (!Json::load_file(path, document, error))
        {
            return false;
        }
        if (!document.is_object())
        {
            error = path + ": the project manifest must be a JSON object";
            return false;
        }

        int schema = document.get_int("schema", 1);
        if (schema != 1)
        {
            error = path + ": unsupported project schema " + std::to_string(schema);
            return false;
        }

        std::string root = parent_path(absolute_path(path));
        ProjectManifest manifest;
        manifest.schema = schema;
        manifest.name = document.get_string("name", fs::path(root).filename().string());
        manifest.id = document.get_string("id");
        manifest.profile = document.get_string("profile", "generic");
        const Json* target = document.find("target");
        GraphicsApi default_api = GraphicsApi::D3d9;
        if (target && target->is_object())
        {
            manifest.target_api = target->get_string("api", "d3d9");
            graphics_api_from_name(lowercase(manifest.target_api), default_api);
            manifest.vertex_profile = target->get_string("vs", graphics_api_default_vertex_profile(default_api));
            manifest.pixel_profile = target->get_string("ps", graphics_api_default_pixel_profile(default_api));
            manifest.dx9_compatibility = target->get_bool("dx9Compatibility", false);
            manifest.compile_options.optimization = target->get_int("optimization", 1);
            manifest.compile_options.column_major = target->get_bool("columnMajor", false);
            manifest.compile_options.debug_info = target->get_bool("debugInfo", false);
            manifest.compile_options.warnings_as_errors = target->get_bool("warningsAsErrors", false);
            manifest.compile_options.ieee_strict = target->get_bool("ieeeStrict", false);
            manifest.compile_options.avoid_flow_control = target->get_bool("avoidFlowControl", false);
            manifest.compile_options.prefer_flow_control = target->get_bool("preferFlowControl", false);
            manifest.compile_options.partial_precision = target->get_bool("partialPrecision", false);
        }
        else
        {
            manifest.target_api = document.get_string("api", "d3d9");
            graphics_api_from_name(lowercase(manifest.target_api), default_api);
            manifest.vertex_profile = document.get_string("vertexProfile", graphics_api_default_vertex_profile(default_api));
            manifest.pixel_profile = document.get_string("pixelProfile", graphics_api_default_pixel_profile(default_api));
            manifest.dx9_compatibility = document.get_bool("dx9Compatibility", false);
            manifest.compile_options.optimization = document.get_int("optimization", 1);
            manifest.compile_options.column_major = document.get_bool("columnMajor", false);
            manifest.compile_options.debug_info = document.get_bool("debugInfo", false);
            manifest.compile_options.warnings_as_errors = document.get_bool("warningsAsErrors", false);
            manifest.compile_options.ieee_strict = document.get_bool("ieeeStrict", false);
            manifest.compile_options.avoid_flow_control = document.get_bool("avoidFlowControl", false);
            manifest.compile_options.prefer_flow_control = document.get_bool("preferFlowControl", false);
            manifest.compile_options.partial_precision = document.get_bool("partialPrecision", false);
        }
        manifest.shader_roots = read_string_list(document.find("shaderRoots"));
        manifest.include_roots = read_string_list(document.find("includeRoots"));
        manifest.asset_roots = read_string_list(document.find("assetRoots"));
        manifest.script_roots = read_string_list(document.find("scriptRoots"));
        manifest.exclude = read_string_list(document.find("exclude"));
        manifest.recursive_discovery = document.get_bool("recursiveDiscovery", true);
        manifest.recursive_includes = document.get_bool("recursiveIncludes", true);
        manifest.default_scenario = document.get_string("defaultScenario");
        manifest.scene_graph = document.get_string("sceneGraph");
        manifest.shader_graphs = read_string_list(document.find("shaderGraphs"));
        manifest.captures_path = document.get_string("captures");
        manifest.state_path = document.get_string("state");

        const Json* scenarios = document.find("scenarios");
        if (scenarios)
        {
            manifest.has_scenarios = true;
            manifest.scenarios = read_string_list(scenarios);
        }

        const Json* discovery = document.find("discovery");
        if (discovery)
        {
            if (!discovery->is_array())
            {
                error = path + ": discovery must be an array";
                return false;
            }
            for (const Json& item : discovery->as_array())
            {
                if (!item.is_object())
                {
                    error = path + ": each discovery rule must be an object";
                    return false;
                }
                ShaderDiscoveryRule rule;
                rule.glob = item.get_string("glob");
                if (rule.glob.empty())
                {
                    error = path + ": a discovery rule is missing its glob";
                    return false;
                }
                rule.stage = stage_from_text(item.get_string("stage"), ShaderStage::Pixel);
                rule.profile = item.get_string("profile");
                if (rule.profile.empty())
                {
                    rule.profile = rule.stage == ShaderStage::Pixel ? manifest.pixel_profile : manifest.vertex_profile;
                }
                rule.entry = item.get_string("entry", "main");
                rule.macros = read_macros(item.find("macros"));
                manifest.discovery.push_back(std::move(rule));
            }
        }

        const Json* entries = document.find("entries");
        if (entries)
        {
            if (!entries->is_array())
            {
                error = path + ": entries must be an array";
                return false;
            }
            for (const Json& item : entries->as_array())
            {
                if (!item.is_object())
                {
                    error = path + ": each shader entry must be an object";
                    return false;
                }
                ShaderEntrySpec spec;
                spec.logical = item.get_string("name", item.get_string("logical"));
                spec.path = item.get_string("file", item.get_string("path"));
                if (spec.path.empty())
                {
                    error = path + ": a shader entry is missing its file";
                    return false;
                }
                spec.stage = stage_from_text(item.get_string("stage"), ShaderStage::Pixel);
                spec.profile = item.get_string("profile");
                if (spec.profile.empty())
                {
                    spec.profile = spec.stage == ShaderStage::Pixel ? manifest.pixel_profile : manifest.vertex_profile;
                }
                spec.entry = item.get_string("entry", "main");
                spec.macros = read_macros(item.find("macros"));
                if (spec.logical.empty())
                {
                    spec.logical = fs::path(spec.path).stem().string();
                }
                manifest.entries.push_back(std::move(spec));
            }
        }

        GraphicsApi api = GraphicsApi::D3d9;
        if (!graphics_api_from_name(lowercase(manifest.target_api), api))
        {
            error = path + ": unknown renderer target \"" + manifest.target_api + "\"";
            return false;
        }
        std::string profile_error;
        if (!validate_shader_profile(api, ShaderStage::Vertex, manifest.vertex_profile, profile_error)
            || !validate_shader_profile(api, ShaderStage::Pixel, manifest.pixel_profile, profile_error))
        {
            error = path + ": " + profile_error;
            return false;
        }
        for (const ShaderDiscoveryRule& rule : manifest.discovery)
        {
            if (!validate_shader_profile(api, rule.stage, rule.profile, profile_error))
            {
                error = path + ": " + profile_error;
                return false;
            }
        }
        for (const ShaderEntrySpec& spec : manifest.entries)
        {
            if (!validate_shader_profile(api, spec.stage, spec.profile, profile_error))
            {
                error = path + ": " + profile_error;
                return false;
            }
        }
        if (manifest.shader_roots.empty() && manifest.entries.empty())
        {
            error = path + ": the project does not declare shaderRoots or entries";
            return false;
        }

        root_ = root;
        manifest_path_ = normalized_path(path);
        manifest_ = std::move(manifest);
        raw_ = std::move(document);
        scratch_ = false;

        auto validate_write = [&](const std::string& value, const char* field) -> bool {
            if (value.empty())
            {
                return true;
            }
            std::string resolved;
            std::string write_error;
            if (!resolve_write(value, resolved, write_error))
            {
                error = path + ": " + field + ": " + write_error;
                return false;
            }
            return true;
        };
        if (!validate_write(manifest_.state_path, "state") || !validate_write(manifest_.captures_path, "captures"))
        {
            return false;
        }
        return true;
    }

    bool Project::create(const ProjectCreateOptions& options, std::string& error)
    {
        close();
        if (options.directory.empty())
        {
            error = "no project directory was provided";
            return false;
        }

        std::string root = absolute_path(options.directory);
        if (directory_exists(root))
        {
            std::error_code code;
            if (fs::directory_iterator(root, code) != fs::directory_iterator())
            {
                error = "the project directory is not empty: " + root;
                return false;
            }
        }
        std::error_code code;
        fs::create_directories(fs::path(root), code);
        if (code)
        {
            error = "could not create " + root;
            return false;
        }

        ProjectManifest manifest;
        manifest.schema = 1;
        manifest.name = options.name.empty() ? fs::path(root).filename().string() : options.name;
        manifest.id = lowercase(manifest.name);
        for (char& character : manifest.id)
        {
            if (!std::isalnum(static_cast<unsigned char>(character)) && character != '-')
            {
                character = '-';
            }
        }
        manifest.profile = "d3d9-sm3";
        manifest.target_api = "d3d9";
        manifest.vertex_profile = options.vertex_profile;
        manifest.pixel_profile = options.pixel_profile;
        manifest.shader_roots = { options.shader_root };
        manifest.include_roots = { options.shader_root };
        manifest.exclude = { ".psl", "captures", "build" };
        manifest.recursive_discovery = true;
        manifest.recursive_includes = true;

        ShaderDiscoveryRule pixel_rule;
        pixel_rule.glob = "**/*_ps30.hlsl";
        pixel_rule.stage = ShaderStage::Pixel;
        pixel_rule.profile = options.pixel_profile;
        manifest.discovery.push_back(pixel_rule);

        ShaderDiscoveryRule vertex_rule;
        vertex_rule.glob = "**/*_vs30.hlsl";
        vertex_rule.stage = ShaderStage::Vertex;
        vertex_rule.profile = options.vertex_profile;
        manifest.discovery.push_back(vertex_rule);

        if (options.starter_graphs)
        {
            manifest.scene_graph = "graphs/scene.json";
            manifest.shader_graphs = { "graphs/starter.json" };
        }
        manifest.scenarios = { "scenarios" };
        if (options.starter_shaders)
        {
            manifest.default_scenario = "starter";
        }
        manifest.captures_path = "captures";
        manifest.state_path = ".psl/state.ini";

        root_ = normalized_path(root);
        manifest_path_ = path_join(root_, "psl.project.json");
        manifest_ = std::move(manifest);
        raw_ = Json(Json::Object{});
        scratch_ = false;

        fs::create_directories(fs::path(path_join(root_, options.shader_root)), code);
        fs::create_directories(fs::path(path_join(root_, "graphs")), code);
        fs::create_directories(fs::path(path_join(root_, "scenarios")), code);
        fs::create_directories(fs::path(path_join(root_, "scripts")), code);
        fs::create_directories(fs::path(path_join(root_, ".psl")), code);
        fs::create_directories(fs::path(path_join(root_, "captures")), code);

        if (options.starter_shaders)
        {
            std::string shader_root = path_join(root_, options.shader_root);
            if (!write_text_file(path_join(shader_root, "starter_ps30.hlsl"), kStarterPixelShader, error))
            {
                return false;
            }
            if (!write_text_file(path_join(shader_root, "starter_vs30.hlsl"), kStarterVertexShader, error))
            {
                return false;
            }
            if (!write_text_file(path_join(root_, "scenarios/starter.json"), kStarterScenario, error))
            {
                return false;
            }
        }
        if (options.starter_graphs)
        {
            if (!write_text_file(path_join(root_, "graphs/starter.json"), kStarterShaderGraph, error))
            {
                return false;
            }
            if (!write_text_file(path_join(root_, "graphs/scene.json"), kStarterSceneGraph, error))
            {
                return false;
            }
        }
        return save_manifest(error);
    }

    bool Project::save_manifest(std::string& error)
    {
        if (is_scratch())
        {
            error = "scratch projects cannot be saved as manifests";
            return false;
        }
        if (manifest_path_.empty())
        {
            error = "the project has no manifest path";
            return false;
        }
        Json document = manifest_json();
        if (!Json::save_file(manifest_path_, document, error, 2))
        {
            return false;
        }
        raw_ = std::move(document);
        return true;
    }

    bool Project::set_target_api(const std::string& api_name, std::string& error)
    {
        GraphicsApi api = GraphicsApi::D3d9;
        if (!graphics_api_from_name(lowercase(api_name), api))
        {
            error = "unknown renderer target \"" + api_name + "\"";
            return false;
        }

        const std::string vertex_default = graphics_api_default_vertex_profile(api);
        const std::string pixel_default = graphics_api_default_pixel_profile(api);
        if (!graphics_api_supports_profile(api, manifest_.vertex_profile))
        {
            manifest_.vertex_profile = vertex_default;
        }
        if (!graphics_api_supports_profile(api, manifest_.pixel_profile))
        {
            manifest_.pixel_profile = pixel_default;
        }
        auto remap = [&](ShaderStage stage, std::string& profile) {
            if (!profile.empty() && !graphics_api_supports_profile(api, profile))
            {
                profile = stage == ShaderStage::Pixel ? pixel_default : vertex_default;
            }
        };
        for (ShaderDiscoveryRule& rule : manifest_.discovery)
        {
            remap(rule.stage, rule.profile);
        }
        for (ShaderEntrySpec& spec : manifest_.entries)
        {
            remap(spec.stage, spec.profile);
        }
        manifest_.target_api = graphics_api_name(api);

        if (is_scratch())
        {
            return true;
        }
        return save_manifest(error);
    }

    bool Project::set_dx9_compatibility(bool enabled, std::string& error)
    {
        manifest_.dx9_compatibility = enabled;
        if (is_scratch())
        {
            return true;
        }
        return save_manifest(error);
    }

    bool Project::set_compile_options(const ShaderCompileOptions& options, std::string& error)
    {
        manifest_.compile_options = options;
        if (is_scratch())
        {
            return true;
        }
        return save_manifest(error);
    }

    bool Project::copy_to(const std::string& destination, std::string& error) const
    {
        if (!is_open() || root_.empty())
        {
            error = "no project is open";
            return false;
        }
        std::string target = absolute_path(destination);
        if (directory_exists(target))
        {
            std::error_code check_code;
            if (fs::directory_iterator(target, check_code) != fs::directory_iterator())
            {
                error = "the destination directory is not empty: " + target;
                return false;
            }
        }
        if (!copy_project_tree(root_, target, error))
        {
            return false;
        }

        auto is_project_relative = [&](const std::string& value) {
            if (value.empty())
            {
                return true;
            }
            fs::path candidate(value);
            if (candidate.is_absolute() || candidate.has_root_name() || candidate.has_root_directory())
            {
                return false;
            }
            return inside_root(normalized_path(path_join(root_, value)), root_);
        };

        std::string source_state = state_path();
        std::string relative_state = manifest_.state_path.empty() ? ".psl/state.ini" : manifest_.state_path;
        if (!is_project_relative(relative_state))
        {
            relative_state = ".psl/state.ini";
        }
        if (file_exists(source_state) && inside_root(source_state, root_))
        {
            std::string target_state = path_join(target, relative_state);
            std::error_code code;
            fs::create_directories(fs::path(target_state).parent_path(), code);
            fs::copy_file(fs::path(source_state), fs::path(target_state), fs::copy_options::overwrite_existing, code);
            if (code)
            {
                error = "could not copy project state";
                return false;
            }
        }

        Json document = manifest_json();
        document.set("state", relative_state);
        if (!is_project_relative(manifest_.captures_path))
        {
            document.set("captures", "captures");
        }
        absolutize_outside_root(document["shaderRoots"], root_, root_);
        absolutize_outside_root(document["includeRoots"], root_, root_);
        absolutize_outside_root(document["assetRoots"], root_, root_);
        absolutize_outside_root(document["scriptRoots"], root_, root_);
        absolutize_outside_root(document["scenarios"], root_, root_);
        absolutize_outside_root(document["shaderGraphs"], root_, root_);
        const Json* scene_graph = document.find("sceneGraph");
        if (scene_graph && scene_graph->is_string())
        {
            std::string value = scene_graph->as_string();
            if (!value.empty() && !fs::path(value).is_absolute())
            {
                std::string resolved = normalized_path(path_join(root_, value));
                if (!inside_root(resolved, root_))
                {
                    document.set("sceneGraph", resolved);
                }
            }
        }
        return Json::save_file(path_join(target, "psl.project.json"), document, error, 2);
    }

    bool Project::build_explorer(ProjectExplorer& out, std::string& error) const
    {
        out = ProjectExplorer{};
        error.clear();
        if (!is_open() || root_.empty())
        {
            error = "no project is open";
            return false;
        }

        std::error_code code;
        fs::path root_path(root_);
        if (!fs::is_directory(root_path, code) || code)
        {
            error = "could not read project root: " + root_;
            return false;
        }

        ExplorerBuilder builder(root_, out);

        if (!is_scratch() && !manifest_path_.empty())
        {
            fs::path manifest(manifest_path_);
            std::error_code manifest_code;
            if (fs::is_regular_file(manifest, manifest_code))
            {
                std::string display = explorer_display_path(manifest);
                builder.add_file(manifest, "manifest", fs::path(display).filename().string());
            }
            else
            {
                out.errors.push_back("missing manifest: " + manifest_path_);
            }
        }

        const std::set<std::string> shader_extensions = { ".hlsl", ".hlsli", ".fx", ".h", ".hpp" };
        const std::set<std::string> script_extensions = { ".lua" };
        const std::set<std::string> asset_extensions = { ".obj", ".mtl", ".png", ".jpg", ".jpeg", ".dds", ".tga", ".json", ".txt" };

        auto add_reference = [&](const std::string& item, const std::string& kind) {
            fs::path candidate(item);
            if (!candidate.is_absolute())
            {
                candidate = fs::path(root_) / candidate;
            }
            std::error_code reference_code;
            if (fs::is_regular_file(candidate, reference_code))
            {
                builder.add_file(candidate, kind, std::string());
            }
            else
            {
                out.errors.push_back("missing " + kind + ": " + item);
            }
        };

        if (!manifest_.scene_graph.empty())
        {
            add_reference(manifest_.scene_graph, "graph");
        }
        for (const std::string& item : manifest_.shader_graphs)
        {
            add_reference(item, "graph");
        }
        for (const std::string& item : manifest_.scenarios)
        {
            std::string resolved = resolve(item);
            std::error_code scenario_code;
            bool directory = fs::is_directory(fs::path(resolved), scenario_code);
            if (scenario_code)
            {
                scenario_code.clear();
            }
            bool file = fs::is_regular_file(fs::path(resolved), scenario_code);
            if (!directory && !file)
            {
                out.errors.push_back("missing scenario: " + item);
            }
        }
        for (const std::string& item : scenario_paths())
        {
            add_reference(item, "scenario");
        }

        for (const std::string& item : manifest_.shader_roots)
        {
            builder.add_root(resolve(item), shader_extensions);
        }
        for (const std::string& item : manifest_.include_roots)
        {
            builder.add_root(resolve(item), shader_extensions);
        }
        for (const std::string& item : manifest_.script_roots)
        {
            builder.add_root(resolve(item), script_extensions);
        }
        for (const std::string& item : manifest_.asset_roots)
        {
            builder.add_root(resolve(item), asset_extensions);
        }
        builder.add_root(root_, std::set<std::string>{});

        std::string root_name = manifest_.name;
        if (root_name.empty())
        {
            root_name = fs::path(root_).filename().string();
        }
        if (root_name.empty())
        {
            root_name = root_;
        }
        builder.finish(out, root_name, root_);
        return true;
    }

    bool Project::add_shader_entries(const std::vector<ShaderEntrySpec>& entries, std::string& error)
    {
        if (!is_open() || is_scratch())
        {
            error = "shader import requires a project manifest";
            return false;
        }
        if (!entries.empty())
        {
            bool has_shader_root = false;
            for (const std::string& root : manifest_.shader_roots)
            {
                if (lowercase(root) == "shaders" || normalized_path(resolve(root)) == normalized_path(resolve("shaders")))
                {
                    has_shader_root = true;
                    break;
                }
            }
            if (!has_shader_root && directory_exists(path_join(root_, "shaders")))
            {
                manifest_.shader_roots.push_back("shaders");
            }
            bool has_include_root = false;
            for (const std::string& root : manifest_.include_roots)
            {
                if (lowercase(root) == "shaders" || normalized_path(resolve(root)) == normalized_path(resolve("shaders")))
                {
                    has_include_root = true;
                    break;
                }
            }
            if (!has_include_root && directory_exists(path_join(root_, "shaders")))
            {
                manifest_.include_roots.push_back("shaders");
            }
        }
        for (ShaderEntrySpec spec : entries)
        {
            if (spec.logical.empty())
            {
                spec.logical = fs::path(spec.path).stem().string();
            }
            if (spec.profile.empty())
            {
                spec.profile = spec.stage == ShaderStage::Pixel ? manifest_.pixel_profile : manifest_.vertex_profile;
            }
            GraphicsApi api = GraphicsApi::D3d9;
            graphics_api_from_name(lowercase(manifest_.target_api), api);
            std::string profile_error;
            if (!validate_shader_profile(api, spec.stage, spec.profile, profile_error))
            {
                error = profile_error;
                return false;
            }
            std::string logical = lowercase(spec.logical);
            manifest_.entries.erase(
                std::remove_if(
                    manifest_.entries.begin(), manifest_.entries.end(),
                    [&](const ShaderEntrySpec& existing) { return lowercase(existing.logical) == logical; }),
                manifest_.entries.end());
            manifest_.entries.push_back(std::move(spec));
        }
        return save_manifest(error);
    }

    void Project::set_scene_graph(const std::string& path)
    {
        manifest_.scene_graph = path;
    }

    void Project::set_shader_graphs(const std::vector<std::string>& paths)
    {
        manifest_.shader_graphs = paths;
    }

    void Project::set_scenarios(const std::vector<std::string>& paths)
    {
        manifest_.scenarios = paths;
        manifest_.has_scenarios = true;
    }

    void Project::set_default_scenario(const std::string& id)
    {
        manifest_.default_scenario = id;
    }

    Json Project::manifest_json() const
    {
        return manifest_json_for(manifest_, raw_);
    }

    void Project::make_scratch(const std::string& file_path)
    {
        std::string absolute = absolute_path(file_path);
        std::string root = parent_path(absolute);
        std::string name = fs::path(absolute).stem().string();
        std::string file_name_only = fs::path(absolute).filename().string();
        std::string lower = lowercase(file_name_only);

        ShaderStage stage = ShaderStage::Pixel;
        if (lower.find("_vs") != std::string::npos || lower.rfind("vs", 0) == 0)
        {
            stage = ShaderStage::Vertex;
        }

        ProjectManifest manifest;
        manifest.name = name;
        manifest.id = "scratch";
        manifest.profile = "scratch";
        manifest.shader_roots = { root };
        manifest.include_roots = { root };
        std::string include = path_join(root, "include");
        if (directory_exists(include))
        {
            manifest.include_roots.push_back(include);
        }
        manifest.recursive_discovery = false;
        manifest.recursive_includes = true;
        manifest.exclude = { ".psl", "captures" };

        ShaderEntrySpec spec;
        spec.logical = name;
        spec.path = absolute;
        spec.stage = stage;
        spec.profile = scratch_profile(file_name_only, stage);
        spec.entry = "main";
        manifest.entries.push_back(std::move(spec));

        root_ = root;
        manifest_path_ = absolute;
        manifest_ = std::move(manifest);
        scratch_ = true;
    }

    ShaderLibraryConfig Project::shader_config() const
    {
        ShaderLibraryConfig config;
        GraphicsApi api = GraphicsApi::D3d9;
        graphics_api_from_name(lowercase(manifest_.target_api), api);
        config.api = api;
        config.dx9_compatibility = manifest_.dx9_compatibility;
        config.options = manifest_.compile_options;
        config.vertex_profile = manifest_.vertex_profile;
        config.pixel_profile = manifest_.pixel_profile;
        config.recursive_discovery = manifest_.recursive_discovery;
        config.recursive_includes = manifest_.recursive_includes;
        config.exclude = manifest_.exclude;
        config.discovery = manifest_.discovery;
        for (const std::string& root : manifest_.shader_roots)
        {
            config.roots.push_back(resolve(root));
        }
        for (const std::string& root : manifest_.include_roots)
        {
            config.include_roots.push_back(resolve(root));
        }
        for (ShaderEntrySpec spec : manifest_.entries)
        {
            spec.path = resolve(spec.path);
            if (spec.logical.empty())
            {
                spec.logical = fs::path(spec.path).stem().string();
            }
            if (spec.profile.empty())
            {
                spec.profile = spec.stage == ShaderStage::Pixel ? manifest_.pixel_profile : manifest_.vertex_profile;
            }
            config.entries.push_back(std::move(spec));
        }
        return config;
    }

    std::vector<std::string> Project::scenario_paths() const
    {
        std::vector<std::string> paths;
        for (const std::string& item : manifest_.scenarios)
        {
            std::string resolved = resolve(item);
            if (directory_exists(resolved))
            {
                std::error_code code;
                for (const fs::directory_entry& entry : fs::directory_iterator(resolved, code))
                {
                    if (code || !entry.is_regular_file())
                    {
                        continue;
                    }
                    if (lowercase(entry.path().extension().string()) == ".json")
                    {
                        paths.push_back(normalized_path(entry.path().string()));
                    }
                }
            }
            else if (file_exists(resolved))
            {
                paths.push_back(normalized_path(resolved));
            }
        }
        std::sort(paths.begin(), paths.end());
        paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
        return paths;
    }

    std::string Project::state_path() const
    {
        if (scratch_)
        {
            return path_join(path_join(temp_directory(), "PSL"), "scratch.ini");
        }
        if (!manifest_.state_path.empty())
        {
            std::string resolved;
            std::string error;
            if (resolve_write(manifest_.state_path, resolved, error))
            {
                return resolved;
            }
        }
        return path_join(path_join(root_, ".psl"), "state.ini");
    }

    std::string Project::captures_directory() const
    {
        if (scratch_)
        {
            return path_join(path_join(temp_directory(), "PSL"), "captures");
        }
        if (!manifest_.captures_path.empty())
        {
            std::string resolved;
            std::string error;
            if (resolve_write(manifest_.captures_path, resolved, error))
            {
                return resolved;
            }
        }
        return path_join(root_, "captures");
    }

    std::string Project::resolve(const std::string& path) const
    {
        fs::path candidate(path);
        if (candidate.is_absolute())
        {
            return normalized_path(path);
        }
        return normalized_path(path_join(root_, path));
    }

    bool Project::resolve_write(const std::string& path, std::string& out, std::string& error) const
    {
        if (path.empty())
        {
            error = "path is empty";
            return false;
        }
        fs::path candidate(path);
        if (candidate.is_absolute() || candidate.has_root_name() || candidate.has_root_directory() || path.find(':') != std::string::npos)
        {
            error = "absolute paths are not allowed: " + path;
            return false;
        }
        std::string resolved = normalized_path(path_join(root_, path));
        if (!inside_root(resolved, root_))
        {
            error = "path is outside the project: " + path;
            return false;
        }
        out = resolved;
        return true;
    }

    bool Project::is_inside_root(const std::string& path) const
    {
        if (root_.empty() || path.empty())
        {
            return false;
        }
        return inside_root(normalized_path(path), root_);
    }

    bool Project::find_manifest_in(const std::string& directory, std::string& manifest_path)
    {
        if (!directory_exists(directory))
        {
            return false;
        }
        const char* names[] = { "psl.project.json", "psl.project", "project.psl" };
        for (const char* name : names)
        {
            std::string candidate = path_join(directory, name);
            if (file_exists(candidate))
            {
                manifest_path = normalized_path(candidate);
                return true;
            }
        }

        std::vector<std::string> projects;
        std::error_code code;
        for (const fs::directory_entry& entry : fs::directory_iterator(directory, code))
        {
            if (code || !entry.is_regular_file())
            {
                continue;
            }
            if (lowercase(entry.path().extension().string()) == ".pslproj")
            {
                projects.push_back(normalized_path(entry.path().string()));
            }
        }
        if (projects.size() == 1)
        {
            manifest_path = projects.front();
            return true;
        }
        return false;
    }
} // namespace psl
