#include "app_internal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace psl
{
    using namespace app_detail;

    std::string App::workflow_material_name()
    {
        if (workflow_kind == GraphKind::Shader)
        {
            if (GraphDocument* document = active_shader_document())
            {
                return document->graph.name;
            }
        }
        for (const Node& node : scene_graph.graph.nodes)
        {
            if (node.type == "scene.object")
            {
                const std::string material = node.params.get_string("material");
                if (!material.empty())
                {
                    return material;
                }
            }
        }
        return {};
    }

    bool App::enable_workflow(std::string& error)
    {
        if (!project_loaded)
        {
            error = "no project is open";
            return false;
        }
        if (!scene_graph.loaded)
        {
            error = "the project has no scene graph";
            return false;
        }

        const std::string material = workflow_material_name();
        if (material.empty())
        {
            workflow_preview_material.clear();
            workflow_enabled = true;
            workflow_scene_dirty = true;
            workflow_error.clear();
            status = "previewing scene";
            return true;
        }

        GraphDocument* document = nullptr;
        for (GraphDocument& candidate : shader_graphs)
        {
            if (candidate.graph.name == material || file_stem(candidate.path) == material)
            {
                document = &candidate;
                break;
            }
        }
        if (!document)
        {
            error = "shader graph not found: " + material;
            return false;
        }
        bool has_program = false;
        for (const Node& node : document->graph.nodes)
        {
            if (node.type == "shader.mesh_program")
            {
                has_program = true;
                break;
            }
            if (node.type == "shader.program" && !node.params.get_string("pixel").empty())
            {
                has_program = true;
                break;
            }
        }
        if (!has_program)
        {
            error = "shader graph has no shader program node";
            return false;
        }

        workflow_preview_material = material;
        workflow_enabled = true;
        workflow_scene_dirty = true;
        workflow_error.clear();
        status = "previewing graph " + material;
        return true;
    }

    bool App::evaluate_workflow(std::string& error)
    {
        if (!workflow_enabled)
        {
            return true;
        }
        if (!scene_graph.loaded)
        {
            error = "the project has no scene graph";
            return false;
        }

        HostFrame host;
        host.time = play_time;
        host.delta = 1.0 / 60.0;
        host.frame = frame_index;
        host.camera = camera;
        host.aspect = static_cast<float>(scene_width) / static_cast<float>(std::max(scene_height, 1));
        host.screen_width = scene_width;
        host.screen_height = scene_height;
        host.scenario_surface = surface;
        host.scenario_params = &surface_params;
        host.shaders = &library;
        host.textures = &textures;
        host.render_state = render_state;

        if (workflow_scene_dirty || !scene_result.valid)
        {
            SceneResult scene;
            EvalContext context;
            context.host = &host;
            context.scene = &scene;
            context.scripts = &scripts;
            context.project_root = project.root();
            for (const std::string& root : project.manifest().asset_roots)
            {
                context.asset_roots.push_back(project.resolve(root));
            }
            std::string evaluate_error;
            if (!evaluate_graph(scene_graph.graph, node_registry, context, evaluate_error, &scene_graph.last_values))
            {
                error = "scene: " + evaluate_error;
                if (capture_mode)
                {
                    std::printf("workflow error: %s\n", error.c_str());
                }
                return false;
            }
            if (!scene.valid || scene.items.empty())
            {
                error = "the scene graph produced no objects";
                return false;
            }
            if (scene.map_scene != scene_is_map)
            {
                scene_is_map = scene.map_scene;
                if (scene_is_map && !camera_override)
                {
                    const float lift = std::max(scene.map_radius * 0.75f, 128.0f);
                    camera.target = Vec3(scene.map_center.x, scene.map_center.y, scene.map_center.z + lift);
                    camera.yaw_degrees = -90.0f;
                    camera.pitch_degrees = -40.0f;
                    camera.distance = 0.001f;
                    camera.far_plane = std::max(camera.far_plane, std::max(scene.map_radius * 3.0f, 5000.0f));
                    camera.update();
                }
            }
            scene_result = std::move(scene);
            const float depth_near = std::clamp(scene_result.map_radius * 0.001f, 1.0f, 64.0f);
            const float depth_far = std::max(camera.far_plane, std::max(scene_result.map_radius * 3.0f, 5000.0f));
            bool depth_changed = false;
            if (scene_result.map_scene && !options.camera_near_set && camera.near_plane < depth_near)
            {
                camera.near_plane = depth_near;
                depth_changed = true;
            }
            if (scene_result.map_scene && !options.camera_far_set && camera.far_plane < depth_far)
            {
                camera.far_plane = depth_far;
                depth_changed = true;
            }
            if (depth_changed)
            {
                camera.update();
            }
            workflow_scene_dirty = false;
            ++workflow_mesh_revision;
        }

        auto ensure_file_texture = [&](const std::string& id) {
            if (id.rfind("file:", 0) != 0 || textures.get(id) != nullptr)
            {
                return true;
            }
            std::string load_error;
            if (!textures.load_image(renderer.device(), id.substr(5), load_error))
            {
                error = "could not load texture " + id + ": " + load_error;
                return false;
            }
            return true;
        };

        auto finalize_material = [&](MaterialResult& target) -> bool {
            for (MaterialPass& pass : target.passes)
            {
                if (pass.builtin_mesh)
                {
                    continue;
                }
                if (pass.pixel.empty())
                {
                    error = "pass \"" + pass.name + "\" selected no pixel shader";
                    return false;
                }
                ensure_edits(pass.pixel);
                ensure_edits(pass.vertex);
                ensure_sampler_defaults(pass.pixel);
                for (const auto& [index, id] : sampler_choices[pass.pixel])
                {
                    if (pass.samplers.find(index) == pass.samplers.end())
                    {
                        pass.samplers[index] = id;
                    }
                }
                for (const auto& entry : pass.samplers)
                {
                    if (!ensure_file_texture(entry.second))
                    {
                        return false;
                    }
                }
                for (const auto& entry : pass.vertex_samplers)
                {
                    if (!ensure_file_texture(entry.second))
                    {
                        return false;
                    }
                }

                auto pixel_defaults = ps_edits[pass.pixel].base;
                apply_overrides(pixel_defaults, ps_edits[pass.pixel].overrides);
                copy_unwritten(pass.pixel_registers, pixel_defaults, pass.pixel_written);
                apply_overrides(pass.pixel_registers, ps_edits[pass.pixel].overrides);

                auto vertex_defaults = vs_edits[pass.vertex].base;
                apply_overrides(vertex_defaults, vs_edits[pass.vertex].overrides);
                copy_unwritten(pass.vertex_registers, vertex_defaults, pass.vertex_written);
                apply_overrides(pass.vertex_registers, vs_edits[pass.vertex].overrides);
            }

            for (MaterialPass& pass : target.passes)
            {
                if (pass.builtin_mesh)
                {
                    continue;
                }
                ShaderEntry* pixel = library.find(pass.pixel);
                if (!pixel)
                {
                    error = "pass \"" + pass.name + "\": pixel shader is not in the project: " + pass.pixel;
                    return false;
                }
                if (pixel->stale || (!pixel->compiled && pixel->error.empty()))
                {
                    compile_shader(pass.pixel);
                    pixel = library.find(pass.pixel);
                }
                if (!pixel || !pixel->compiled)
                {
                    error = "pass \"" + pass.name + "\": pixel shader did not compile: " + pass.pixel;
                    return false;
                }
                if (!pass.vertex.empty())
                {
                    ShaderEntry* vertex = library.find(pass.vertex);
                    if (!vertex)
                    {
                        error = "pass \"" + pass.name + "\": vertex shader is not in the project: " + pass.vertex;
                        return false;
                    }
                    if (vertex->stale || (!vertex->compiled && vertex->error.empty()))
                    {
                        compile_shader(pass.vertex);
                        vertex = library.find(pass.vertex);
                    }
                    if (!vertex || !vertex->compiled)
                    {
                        error = "pass \"" + pass.name + "\": vertex shader did not compile: " + pass.vertex;
                        return false;
                    }
                }
            }
            return true;
        };

        std::vector<std::string> material_names;
        auto add_material = [&](const std::string& name) {
            if (name.empty())
            {
                return;
            }
            if (std::find(material_names.begin(), material_names.end(), name) == material_names.end())
            {
                material_names.push_back(name);
            }
        };

        auto make_default_mesh_material = [&]() {
            MaterialResult material;
            MaterialPass pass;
            pass.name = "Mesh";
            pass.builtin_mesh = true;
            pass.mesh_program = MeshProgramSettings{};
            pass.state = render_state;
            pass.valid = true;
            material.valid = true;
            material.passes.push_back(std::move(pass));
            return material;
        };

        for (std::size_t item_index = 0; item_index < scene_result.items.size(); ++item_index)
        {
            SceneDrawItem& item = scene_result.items[item_index];
            if (item.material.empty())
            {
                item.material = kDefaultMeshMaterial;
            }
            add_material(item.material);
            item.revision = workflow_mesh_revision * 0x1000ull + static_cast<std::uint64_t>(item_index) + 1ull;
        }

        if (material_names.empty())
        {
            error = "no shader graph is selected";
            return false;
        }

        std::map<std::string, MaterialResult> evaluated;
        for (const std::string& material_name : material_names)
        {
            if (material_name == kDefaultMeshMaterial)
            {
                evaluated.emplace(material_name, make_default_mesh_material());
                continue;
            }
            GraphDocument* document = nullptr;
            for (GraphDocument& candidate : shader_graphs)
            {
                if (candidate.graph.name == material_name || file_stem(candidate.path) == material_name)
                {
                    document = &candidate;
                    break;
                }
            }
            if (!document)
            {
                error = "shader graph not found: " + material_name;
                return false;
            }

            MaterialResult material;
            EvalContext context;
            context.host = &host;
            context.material = &material;
            context.scripts = &scripts;
            context.project_root = project.root();
            for (const std::string& root : project.manifest().asset_roots)
            {
                context.asset_roots.push_back(project.resolve(root));
            }
            std::string evaluate_error;
            if (!evaluate_graph(document->graph, node_registry, context, evaluate_error, &document->last_values))
            {
                error = "material " + material_name + ": " + evaluate_error;
                if (capture_mode)
                {
                    std::printf("workflow error: %s\n", error.c_str());
                }
                return false;
            }
            if (!material.valid)
            {
                error = "material " + material_name + " has no material output";
                return false;
            }
            if (material.passes.empty())
            {
                error = "material " + material_name + " has no passes";
                return false;
            }
            if (!finalize_material(material))
            {
                return false;
            }
            evaluated.emplace(material_name, std::move(material));
        }

        material_results = std::move(evaluated);
        auto primary = material_results.find(material_names.front());
        if (primary == material_results.end())
        {
            error = "primary material evaluation failed";
            return false;
        }
        material_result = primary->second;

        post_results.clear();

        std::vector<std::string> post_names = scene_result.post_stages;

        for (const std::string& post_name : post_names)
        {
            GraphDocument* post_document = nullptr;
            for (GraphDocument& candidate : shader_graphs)
            {
                if (candidate.graph.name == post_name || file_stem(candidate.path) == post_name)
                {
                    post_document = &candidate;
                    break;
                }
            }
            if (!post_document)
            {
                error = "post shader graph not found: " + post_name;
                return false;
            }

            MaterialResult post;
            EvalContext post_context;
            post_context.host = &host;
            post_context.material = &post;
            post_context.scripts = &scripts;
            post_context.project_root = project.root();
            for (const std::string& root : project.manifest().asset_roots)
            {
                post_context.asset_roots.push_back(project.resolve(root));
            }
            std::string post_evaluate_error;
            if (!evaluate_graph(post_document->graph, node_registry, post_context, post_evaluate_error, &post_document->last_values))
            {
                error = "post shader " + post_name + ": " + post_evaluate_error;
                if (capture_mode)
                {
                    std::printf("workflow error: %s\n", error.c_str());
                }
                return false;
            }
            if (!post.valid)
            {
                error = "the post shader graph " + post_name + " has no material output";
                return false;
            }
            if (post.passes.empty())
            {
                error = "the post shader graph " + post_name + " has no passes";
                return false;
            }

            bool post_compatible = true;
            for (const MaterialPass& pass : post.passes)
            {
                if (pass.builtin_mesh || !pass.vertex.empty())
                {
                    post_compatible = false;
                    break;
                }
            }
            if (!post_compatible)
            {
                status = "post shader " + post_name + " must use the built-in screen vertex shader";
                if (capture_mode)
                {
                    std::printf("workflow warning: %s\n", status.c_str());
                }
                continue;
            }
            if (!finalize_material(post))
            {
                return false;
            }
            post_results.push_back(std::move(post));
        }

        workflow_error.clear();
        if (capture_mode)
        {
            std::printf("workflow material: %zu passes\n", material_result.passes.size());
            if (!post_results.empty())
            {
                std::printf("workflow post stages: %zu\n", post_results.size());
            }
        }
        return true;
    }
} // namespace psl
