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
            if (node.type == "scene.output")
            {
                return node.params.get_string("material");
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
            error = "scene output has no shader graph";
            return false;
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
            if (!scene.valid || !scene.mesh)
            {
                error = "the scene graph produced no mesh";
                return false;
            }
            if (scene.map_scene != scene_is_map)
            {
                scene_is_map = scene.map_scene;
                if (scene_is_map)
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
            workflow_scene_dirty = false;
            ++workflow_mesh_revision;
        }

        GraphDocument* document = nullptr;
        for (GraphDocument& candidate : shader_graphs)
        {
            if (candidate.graph.name == workflow_preview_material || file_stem(candidate.path) == workflow_preview_material)
            {
                document = &candidate;
                break;
            }
        }
        if (!document)
        {
            error = "shader graph not found: " + workflow_preview_material;
            return false;
        }

        SourceState state;
        Vec3 model_translation = surface_params.model_translation;
        bool auto_model = surface_params.auto_model_translation;
        if (auto_model)
        {
            if (scene_result.surface == SurfaceType::Terrain)
            {
                model_translation = { surface_params.cover, 0.0f, surface_params.depth };
            }
            else if (scene_result.surface == SurfaceType::Sky || scene_result.surface == SurfaceType::SkyDome)
            {
                model_translation = camera.eye;
            }
            else
            {
                model_translation = {};
            }
        }
        state.world = translation(model_translation);
        state.view = camera.view();
        state.eye = camera.eye;
        float aspect = static_cast<float>(scene_width) / static_cast<float>(std::max(scene_height, 1));
        state.projection = camera.projection(aspect);
        state.view_projection = state.view * state.projection;
        state.model_view_projection = state.world * state.view_projection;
        state.view_model = state.world * state.view;
        Vec3 sun_direction = surface_params.sun_direction;
        Vec3 sun_color = surface_params.sun_color;
        float sun_intensity = surface_params.sun_intensity;
        Vec3 ambient = surface_params.ambient_color;
        if (scene_result.lighting)
        {
            if (scene_result.lighting->has_sun)
            {
                sun_direction = scene_result.lighting->sun_direction;
                sun_color = scene_result.lighting->sun_color;
                sun_intensity = scene_result.lighting->sun_intensity;
            }
            if (scene_result.lighting->has_ambient)
            {
                ambient = scene_result.lighting->ambient_color;
            }
        }
        state.sun_direction = normalize(sun_direction);
        state.sun_color = sun_color;
        state.sun_intensity = sun_intensity;
        state.ambient = ambient;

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
            error = "material: " + evaluate_error;
            if (capture_mode)
            {
                std::printf("workflow error: %s\n", error.c_str());
            }
            return false;
        }
        if (!material.valid)
        {
            error = "the material graph has no material output";
            return false;
        }
        if (material.passes.empty())
        {
            error = "the material graph has no passes";
            return false;
        }

        auto copy_unwritten = [](auto& target, const auto& defaults, const auto& written) {
            for (std::size_t index = 0; index < target.size(); ++index)
            {
                const std::uint8_t mask = written[index];
                if ((mask & 1u) == 0)
                {
                    target[index].x = defaults[index].x;
                }
                if ((mask & 2u) == 0)
                {
                    target[index].y = defaults[index].y;
                }
                if ((mask & 4u) == 0)
                {
                    target[index].z = defaults[index].z;
                }
                if ((mask & 8u) == 0)
                {
                    target[index].w = defaults[index].w;
                }
            }
        };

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

        for (MaterialPass& pass : material.passes)
        {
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

            auto vertex_defaults = vs_edits[pass.vertex].base;
            fill_vertex_constants(vertex_defaults, state);
            apply_overrides(vertex_defaults, vs_edits[pass.vertex].overrides);
            copy_unwritten(pass.vertex_registers, vertex_defaults, pass.vertex_written);
        }

        for (MaterialPass& pass : material.passes)
        {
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

        material_result = std::move(material);
        workflow_error.clear();
        if (capture_mode)
        {
            std::printf("workflow material: %zu passes\n", material_result.passes.size());
        }
        return true;
    }
} // namespace psl