#include "verify.h"

#include "app.h"
#include "data/util.h"
#include "graph/graph.h"
#include "project/scenario.h"
#include "render/textures.h"
#include "script/script_engine.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace psl
{
    namespace
    {
        namespace fs = std::filesystem;

        struct VerifyState
        {
            std::vector<std::string> failures;

            void fail(const std::string& text)
            {
                failures.push_back(text);
            }
        };

        std::string one_line(std::string text)
        {
            text = trim_string(text);
            for (char& character : text)
            {
                if (character == '\r' || character == '\n' || character == '\t')
                {
                    character = ' ';
                }
            }
            return trim_string(text);
        }

        void print_failures(const std::vector<std::string>& failures, size_t begin)
        {
            for (size_t index = begin; index < failures.size(); ++index)
            {
                std::printf("        %s\n", failures[index].c_str());
            }
        }

        bool is_builtin_texture(const std::string& id)
        {
            static const char* builtins[] = { "white",  "black",   "grey", "cloud_noise", "detail", "snow",  "sand",     "trail",
                                              "cookie", "checker", "uv",   "normal",      "scene",  "depth", "previous", "input" };
            for (const char* builtin : builtins)
            {
                if (id == builtin)
                {
                    return true;
                }
            }
            return false;
        }

        void validate_texture_id(const Project& project, const std::string& id, const std::string& label, VerifyState& state)
        {
            if (id.empty())
            {
                return;
            }
            if (id.rfind("file:", 0) == 0)
            {
                std::string raw = id.substr(5);
                if (raw.empty())
                {
                    state.fail(label + ": empty texture file path");
                    return;
                }
                std::string path = fs::path(raw).is_absolute() ? raw : project.resolve(raw);
                if (!file_exists(path))
                {
                    state.fail(label + ": texture file not found: " + path);
                }
                return;
            }
            if (!is_builtin_texture(id))
            {
                state.fail(label + ": unknown texture id: " + id);
            }
        }

        const char* stage_name(ShaderStage stage)
        {
            return stage == ShaderStage::Pixel ? "pixel" : "vertex";
        }

        void validate_stage_reference(
            const ShaderLibrary& library, const std::string& name, ShaderStage stage, const std::string& label, VerifyState& state)
        {
            const ShaderEntry* entry = library.find(name);
            if (!entry)
            {
                state.fail(label + ": " + stage_name(stage) + " shader not found: " + name);
                return;
            }
            if (entry->stage != stage)
            {
                state.fail(label + ": " + name + " is a " + stage_name(entry->stage) + " shader, expected " + stage_name(stage));
            }
        }

        bool known_blend(const std::string& name)
        {
            return name == "opaque" || name == "alpha" || name == "additive" || name == "premultiplied";
        }

        bool known_cull(const std::string& name)
        {
            return name == "none" || name == "back" || name == "front";
        }

        void validate_scenario(const Preset& preset, const ShaderLibrary& library, VerifyState& state)
        {
            std::string label = "scenario \"" + preset.id + "\"";
            if (preset.pixel.empty())
            {
                state.fail(label + ": no pixel shader");
            }
            else
            {
                validate_stage_reference(library, preset.pixel, ShaderStage::Pixel, label, state);
            }
            if (!preset.vertex.empty())
            {
                validate_stage_reference(library, preset.vertex, ShaderStage::Vertex, label, state);
            }
            for (const auto& entry : preset.samplers)
            {
                int index = entry.first;
                if (index < 0 || index >= 16)
                {
                    state.fail(label + ": sampler index out of range: " + std::to_string(index));
                }
            }
            for (const auto& entry : preset.pixel_registers)
            {
                int index = entry.first;
                if (index < 0 || index >= 224)
                {
                    state.fail(label + ": pixel register out of range: " + std::to_string(index));
                }
            }
            for (const auto& entry : preset.vertex_registers)
            {
                int index = entry.first;
                if (index < 0 || index >= 256)
                {
                    state.fail(label + ": vertex register out of range: " + std::to_string(index));
                }
            }
            for (const RegisterAnimation& animation : preset.animations)
            {
                int limit = animation.stage == "vs" ? 256 : 224;
                if (animation.index < 0 || animation.index >= limit)
                {
                    state.fail(label + ": animation register out of range for " + animation.stage + ": " + std::to_string(animation.index));
                }
            }
        }

        bool load_graph_document(
            const std::string& path, GraphKind expected, const NodeRegistry& registry, GraphDocument& document, const std::string& label,
            VerifyState& state)
        {
            if (!file_exists(path))
            {
                state.fail(label + " file not found: " + path);
                return false;
            }
            std::string error;
            if (!document.graph.load(path, registry, error))
            {
                state.fail(label + ": " + error);
                return false;
            }
            if (document.graph.kind != expected)
            {
                state.fail(label + ": expected a " + std::string(graph_kind_name(expected)) + " graph: " + path);
                return false;
            }
            if (!document.graph.validate(registry, error))
            {
                state.fail(label + ": " + error);
                return false;
            }
            document.path = path;
            document.loaded = true;
            return true;
        }

        void validate_shader_nodes(const Graph& graph, const Project& project, const std::string& label, VerifyState& state)
        {
            for (const Node& node : graph.nodes)
            {
                if (node.type == "shader.sampler")
                {
                    int index = node.params.get_int("index", 0);
                    if (index < 0 || index >= 16)
                    {
                        state.fail(label + ": sampler node index out of range: " + std::to_string(index));
                    }
                    validate_texture_id(project, node.params.get_string("texture", "white"), label + ": sampler " + std::to_string(index), state);
                }
                else if (node.type == "shader.register")
                {
                    std::string stage = lowercase(node.params.get_string("stage", "ps"));
                    if (stage != "ps" && stage != "vs")
                    {
                        state.fail(label + ": register node has unknown stage: " + stage);
                    }
                    int limit = stage == "vs" ? 256 : 224;
                    int index = node.params.get_int("index", 0);
                    if (index < 0 || index >= limit)
                    {
                        state.fail(label + ": register node index out of range: " + std::to_string(index));
                    }
                }
                else if (node.type == "shader.render_state")
                {
                    std::string blend = lowercase(node.params.get_string("blend", "opaque"));
                    if (!known_blend(blend))
                    {
                        state.fail(label + ": unknown blend mode: " + blend);
                    }
                    std::string cull = lowercase(node.params.get_string("cull", "none"));
                    if (!known_cull(cull))
                    {
                        state.fail(label + ": unknown cull mode: " + cull);
                    }
                }
            }
        }

        void validate_material_bindings(const MaterialResult& material, const Project& project, const std::string& label, VerifyState& state)
        {
            auto validate_samplers = [&](const std::map<int, std::string>& samplers, const std::string& sampler_label) {
                for (const auto& entry : samplers)
                {
                    int index = entry.first;
                    if (index < 0 || index >= 16)
                    {
                        state.fail(sampler_label + ": sampler index out of range: " + std::to_string(index));
                        continue;
                    }
                    validate_texture_id(project, entry.second, sampler_label + ": sampler " + std::to_string(index), state);
                }
            };

            for (const MaterialPass& pass : material.passes)
            {
                validate_samplers(pass.samplers, label + " pass \"" + pass.name + "\"");
            }
        }

        const Preset* select_scenario(const Project& project, const ScenarioLibrary& scenarios)
        {
            const ProjectManifest& manifest = project.manifest();
            if (!manifest.default_scenario.empty())
            {
                const Preset* preset = scenarios.find(manifest.default_scenario);
                if (preset)
                {
                    return preset;
                }
            }
            if (!scenarios.all().empty())
            {
                return &scenarios.all().front();
            }
            return nullptr;
        }
    } // namespace

    int run_verification(const AppOptions& options, Project& project, ShaderLibrary& library, const std::string& label, bool list_only)
    {
        std::printf("%s\n", label.c_str());

        std::vector<std::string> compile_failures;
        library.compile_all(nullptr, compile_failures);

        if (list_only)
        {
            for (const std::string& name : library.all_shaders())
            {
                const ShaderEntry* entry = library.find(name);
                if (!entry)
                {
                    continue;
                }
                std::printf("  %-32s %-6s %s", entry->logical.c_str(), entry->profile.c_str(), entry->compiled ? "ok  " : "FAIL");
                if (entry->entry_point != "main")
                {
                    std::printf(" entry:%s", entry->entry_point.c_str());
                }
                for (const SamplerInfo& sampler : entry->samplers)
                {
                    std::printf(" s%d:%s", sampler.index, sampler.name.c_str());
                }
                for (const ConstantInfo& constant : entry->constants)
                {
                    if (constant.is_float4)
                    {
                        std::printf(" c%d:%s", constant.register_index, constant.name.c_str());
                    }
                }
                for (const ConstantBufferInfo& buffer : entry->constant_buffers)
                {
                    std::printf(" b%d:%s", buffer.bind_point, buffer.name.c_str());
                }
                for (const ResourceBindingInfo& resource : entry->resource_bindings)
                {
                    if (resource.type == "b" || resource.type == "s")
                    {
                        continue;
                    }
                    std::printf(" %s%d:%s", resource.type.c_str(), resource.bind_point, resource.name.c_str());
                }
                if (!entry->compiled)
                {
                    std::printf("  %s", one_line(entry->error).c_str());
                }
                std::printf("\n");
            }
            return compile_failures.empty() ? 0 : 1;
        }

        VerifyState state;
        for (const std::string& name : compile_failures)
        {
            const ShaderEntry* entry = library.find(name);
            std::string detail = entry ? one_line(entry->error) : std::string();
            state.fail("shader " + name + " failed to compile" + (detail.empty() ? std::string() : ": " + detail));
        }

        int compiled = 0;
        for (const std::string& name : library.all_shaders())
        {
            const ShaderEntry* entry = library.find(name);
            if (!entry)
            {
                continue;
            }
            if (entry->compiled)
            {
                ++compiled;
                std::printf(
                    "  ok    %-32s %-6s %6zu bytes  %6.1f ms", entry->logical.c_str(), entry->profile.c_str(), entry->byte_count, entry->compile_ms);
                if (entry->entry_point != "main")
                {
                    std::printf(" entry:%s", entry->entry_point.c_str());
                }
                for (const SamplerInfo& sampler : entry->samplers)
                {
                    std::printf(" s%d:%s", sampler.index, sampler.name.c_str());
                }
                std::printf("\n");
            }
            else
            {
                std::printf("  FAIL  %-32s %-6s\n", entry->logical.c_str(), entry->profile.c_str());
                std::printf("%s\n", entry->error.c_str());
            }
        }

        std::printf("\n%d/%zu shader stages compiled\n", compiled, library.all_shaders().size());

        if (options.project_path.empty())
        {
            return compile_failures.empty() ? 0 : 1;
        }

        const ProjectManifest& manifest = project.manifest();

        size_t scenario_begin = state.failures.size();
        ScenarioLibrary scenarios;
        std::vector<std::string> scenario_paths = project.scenario_paths();
        if (!scenario_paths.empty())
        {
            std::string load_error;
            if (!scenarios.load(scenario_paths, load_error))
            {
                state.fail("scenarios: " + load_error);
            }
        }
        for (const std::string& item : manifest.scenarios)
        {
            std::string resolved = project.resolve(item);
            if (!directory_exists(resolved) && !file_exists(resolved))
            {
                state.fail("scenario path not found: " + resolved);
            }
        }
        if (!manifest.default_scenario.empty() && !scenarios.find(manifest.default_scenario))
        {
            state.fail("default scenario not found: " + manifest.default_scenario);
        }

        std::printf("\nScenarios:\n");
        print_failures(state.failures, scenario_begin);
        if (scenarios.all().empty())
        {
            std::printf("  none\n");
        }
        for (const Preset& preset : scenarios.all())
        {
            size_t before = state.failures.size();
            validate_scenario(preset, library, state);
            bool ok = state.failures.size() == before;
            std::printf("  %-4s %-24s %s / %s\n", ok ? "ok" : "FAIL", preset.id.c_str(), preset.pixel.c_str(), preset.vertex.c_str());
            print_failures(state.failures, before);
        }

        NodeRegistry registry;
        register_builtin_nodes(registry);

        GraphDocument scene_graph;
        bool scene_loaded = false;
        std::printf("\nGraphs:\n");
        if (manifest.scene_graph.empty())
        {
            std::printf("  scene  none\n");
        }
        else
        {
            std::string path = project.resolve(manifest.scene_graph);
            size_t before = state.failures.size();
            scene_loaded = load_graph_document(path, GraphKind::Scene, registry, scene_graph, "scene graph", state);
            bool ok = state.failures.size() == before;
            std::printf("  %-4s scene  %s\n", ok ? "ok" : "FAIL", path.c_str());
            print_failures(state.failures, before);
        }

        std::vector<GraphDocument> shader_graphs;
        if (manifest.shader_graphs.empty())
        {
            std::printf("  shader none\n");
        }
        for (const std::string& item : manifest.shader_graphs)
        {
            std::string path = project.resolve(item);
            GraphDocument document;
            size_t before = state.failures.size();
            bool loaded = load_graph_document(path, GraphKind::Shader, registry, document, "shader graph", state);
            bool ok = state.failures.size() == before;
            std::printf("  %-4s shader %s\n", ok ? "ok" : "FAIL", path.c_str());
            print_failures(state.failures, before);
            if (loaded)
            {
                shader_graphs.push_back(std::move(document));
            }
        }

        const Preset* scenario = select_scenario(project, scenarios);
        Preset fallback = make_default_preset("", "");
        Camera camera;
        SurfaceType scenario_surface = SurfaceType::Terrain;
        const SurfaceParams* scenario_params = nullptr;
        if (scenario)
        {
            camera = scenario->camera;
            scenario_surface = scenario->surface;
            scenario_params = &scenario->surface_params;
        }
        else
        {
            camera = fallback.camera;
            scenario_surface = fallback.surface;
            scenario_params = &fallback.surface_params;
        }
        camera.update();
        RenderState scenario_render_state;
        if (scenario)
        {
            scenario_render_state = scenario->render_state;
        }

        TextureLibrary textures;
        ScriptEngine scripts;
        std::string host_error;
        bool scripts_ready = scripts.initialize(project.root(), host_error);
        if (!scripts_ready)
        {
            state.fail("script engine: " + host_error);
        }

        HostFrame host;
        host.time = options.capture_time;
        host.delta = 1.0 / 60.0;
        host.frame = 0;
        host.camera = camera;
        const int verify_width = std::max(options.width, 16);
        const int verify_height = std::max(options.height, 16);
        host.aspect = static_cast<float>(verify_width) / static_cast<float>(verify_height);
        host.screen_width = verify_width;
        host.screen_height = verify_height;
        host.scenario_surface = scenario_surface;
        host.scenario_params = scenario_params;
        host.shaders = &library;
        host.textures = &textures;
        host.render_state = scenario_render_state;

        SceneResult scene_result;
        bool scene_evaluated = false;
        if (scene_loaded)
        {
            EvalContext context;
            context.host = &host;
            context.scene = &scene_result;
            context.scripts = scripts_ready ? &scripts : nullptr;
            context.project_root = project.root();
            std::string evaluate_error;
            size_t before = state.failures.size();
            if (!evaluate_graph(scene_graph.graph, registry, context, evaluate_error))
            {
                state.fail("scene: " + evaluate_error);
            }
            else
            {
                scene_evaluated = true;
                if (!scene_result.valid)
                {
                    state.fail("scene graph produced an invalid scene");
                }
                if (scene_result.items.empty())
                {
                    state.fail("scene graph produced no objects");
                }
                for (const SceneDrawItem& item : scene_result.items)
                {
                    if (!item.mesh)
                    {
                        state.fail("scene item has no mesh");
                    }
                    else if (item.mesh->vertices.empty())
                    {
                        state.fail("scene item has an empty mesh");
                    }
                }
            }
            bool ok = state.failures.size() == before;
            std::printf("\nScene:\n  %-4s %s", ok ? "ok" : "FAIL", scene_graph.path.c_str());
            if (scene_evaluated)
            {
                std::printf(" items:%zu", scene_result.items.size());
            }
            std::printf("\n");
            print_failures(state.failures, before);
        }
        else
        {
            std::printf("\nScene:\n  none\n");
        }

        size_t materials_begin = state.failures.size();
        if (scene_evaluated)
        {
            std::vector<std::string> required_materials;
            for (const SceneDrawItem& item : scene_result.items)
            {
                if (!item.material.empty()
                    && std::find(required_materials.begin(), required_materials.end(), item.material) == required_materials.end())
                {
                    required_materials.push_back(item.material);
                }
            }

            for (const std::string& material : required_materials)
            {
                bool found = false;
                for (const GraphDocument& document : shader_graphs)
                {
                    if (document.graph.name == material || file_stem(document.path) == material)
                    {
                        found = true;
                        break;
                    }
                }
                if (!found)
                {
                    state.fail("scene shader graph not found: " + material);
                }
            }
        }
        if (scene_evaluated)
        {
            const std::vector<std::string>& post_names = scene_result.post_stages;

            for (const std::string& post_name : post_names)
            {
                bool found = false;
                bool compatible = false;
                for (const GraphDocument& document : shader_graphs)
                {
                    if (document.graph.name == post_name || file_stem(document.path) == post_name)
                    {
                        found = true;
                        for (const Node& node : document.graph.nodes)
                        {
                            if (node.type == "shader.program")
                            {
                                compatible = node.params.get_string("vertex").empty() && !node.params.get_string("pixel").empty();
                                break;
                            }
                        }
                        break;
                    }
                }
                if (!found)
                {
                    state.fail("scene post shader graph not found: " + post_name);
                }
                else if (!compatible)
                {
                    state.fail("post shader graph " + post_name + " must use the built-in screen vertex shader");
                }
            }
        }

        std::printf("\nMaterials:\n");
        print_failures(state.failures, materials_begin);
        if (shader_graphs.empty())
        {
            std::printf("  none\n");
        }
        for (size_t index = 0; index < shader_graphs.size(); ++index)
        {
            const Graph& graph = shader_graphs[index].graph;
            std::string material_label = "material \"" + graph.name + "\"";
            size_t before = state.failures.size();

            validate_shader_nodes(graph, project, material_label, state);

            MaterialResult material;
            EvalContext context;
            context.host = &host;
            context.material = &material;
            context.scripts = scripts_ready ? &scripts : nullptr;
            context.project_root = project.root();
            std::string evaluate_error;
            if (!evaluate_graph(graph, registry, context, evaluate_error))
            {
                state.fail("material: " + evaluate_error);
            }
            else
            {
                if (!material.valid)
                {
                    state.fail(material_label + ": no material output");
                }
                if (material.passes.empty())
                {
                    state.fail(material_label + ": no passes");
                }
                for (const MaterialPass& pass : material.passes)
                {
                    if (pass.builtin_mesh)
                    {
                        continue;
                    }
                    const std::string pass_label = material_label + " pass \"" + pass.name + "\"";
                    if (pass.pixel.empty())
                    {
                        state.fail(pass_label + ": no pixel shader");
                    }
                    else
                    {
                        validate_stage_reference(library, pass.pixel, ShaderStage::Pixel, pass_label, state);
                        const ShaderEntry* entry = library.find(pass.pixel);
                        if (entry && !entry->compiled)
                        {
                            state.fail(pass_label + ": pixel shader did not compile: " + pass.pixel);
                        }
                    }
                    if (!pass.vertex.empty())
                    {
                        validate_stage_reference(library, pass.vertex, ShaderStage::Vertex, pass_label, state);
                        const ShaderEntry* entry = library.find(pass.vertex);
                        if (entry && !entry->compiled)
                        {
                            state.fail(pass_label + ": vertex shader did not compile: " + pass.vertex);
                        }
                    }
                }
                validate_material_bindings(material, project, material_label, state);
            }

            const std::string pixel = material.passes.empty() ? std::string() : material.passes.front().pixel;
            const std::string vertex = material.passes.empty() ? std::string() : material.passes.front().vertex;
            bool ok = state.failures.size() == before;
            std::printf("  %-4s %-24s %s / %s\n", ok ? "ok" : "FAIL", graph.name.c_str(), pixel.c_str(), vertex.c_str());
            print_failures(state.failures, before);
        }

        std::printf("\nVerification: %s (%zu failures)\n", state.failures.empty() ? "PASS" : "FAIL", state.failures.size());
        return state.failures.empty() ? 0 : 1;
    }
} // namespace psl
