#include "app_internal.h"
#include "data/json.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace psl
{
    using namespace app_detail;

    void App::open_graph_dialog(GraphDialogAction action)
    {
        graph_dialog_action = action;
        graph_dialog_open = true;
        graph_dialog_error.clear();
        std::string name = "graph";
        GraphDocument* document = workflow_kind == GraphKind::Scene ? (scene_graph.loaded ? &scene_graph : nullptr) : active_shader_document();
        if (action == GraphDialogAction::NewScene)
        {
            name = "scene";
        }
        else if (action == GraphDialogAction::NewShader)
        {
            name = "shader";
        }
        else if (action == GraphDialogAction::NewMeshGraph)
        {
            name = "mesh";
        }
        else if (document)
        {
            name = document->graph.name.empty() ? file_stem(document->path) : document->graph.name;
            if (action == GraphDialogAction::Duplicate)
            {
                name += " copy";
            }
        }
        std::snprintf(graph_name_buffer, sizeof(graph_name_buffer), "%s", name.c_str());
    }

    bool App::create_scene_graph(const std::string& name, std::string& error)
    {
        if (name.empty())
        {
            error = "the scene graph needs a name";
            return false;
        }
        std::string previous_scene_path;
        if (scene_graph.loaded)
        {
            previous_scene_path = scene_graph.path;
            if (!save_graph(scene_graph, &error))
            {
                return false;
            }
        }
        const NodeDef* sphere = node_registry.find("scene.sphere");
        const NodeDef* object = node_registry.find("scene.object");
        const NodeDef* output = node_registry.find("scene.output");
        if (!sphere || !object || !output)
        {
            error = "scene graph nodes are unavailable";
            return false;
        }
        std::string directory = path_join(project.root(), "graphs");
        std::error_code code;
        std::filesystem::create_directories(std::filesystem::path(directory), code);
        std::string path = unique_path(directory, slugify(name), ".json");
        Graph graph;
        graph.kind = GraphKind::Scene;
        graph.name = name;
        NodeId sphere_id = graph.add_node(*sphere, Vec2(60.0f, 120.0f));
        NodeId object_id = graph.add_node(*object, Vec2(280.0f, 120.0f));
        NodeId output_id = graph.add_node(*output, Vec2(520.0f, 120.0f));
        graph.find_node(object_id)->params.set("surface", Json("object"));
        if (GraphDocument* active = active_shader_document())
        {
            graph.find_node(object_id)->params.set("material", Json(active->graph.name));
        }
        if (!graph.connect(sphere_id, 0, object_id, 0, node_registry, error) || !graph.connect(object_id, 0, output_id, 0, node_registry, error))
        {
            return false;
        }
        if (!graph.save(path, error))
        {
            return false;
        }
        project.set_scene_graph(manifest_relative_path(project.root(), path));
        if (!project.save_manifest(error))
        {
            return false;
        }
        scene_graph = GraphDocument{};
        scene_graph.path = path;
        scene_graph.graph = std::move(graph);
        scene_graph.loaded = true;
        workflow_kind = GraphKind::Scene;
        selected_node = 0;
        workflow_scene_dirty = true;
        workflow_error.clear();
        status = "created scene graph " + name;
        if (!previous_scene_path.empty())
        {
            status += ", previous kept at " + file_name(previous_scene_path);
        }
        return true;
    }

    std::vector<std::string> App::scene_graph_paths() const
    {
        std::vector<std::string> paths;
        std::string directory = path_join(project.root(), "graphs");
        if (directory_exists(directory))
        {
            std::error_code code;
            for (const std::filesystem::directory_entry& entry :
                 std::filesystem::directory_iterator(directory, std::filesystem::directory_options::skip_permission_denied, code))
            {
                if (code)
                {
                    break;
                }
                if (!entry.is_regular_file(code) || lowercase(entry.path().extension().string()) != ".json")
                {
                    continue;
                }
                Json document;
                std::string load_error;
                if (!Json::load_file(entry.path().string(), document, load_error))
                {
                    continue;
                }
                if (document.get_string("kind") == "scene")
                {
                    paths.push_back(normalized_path(entry.path().string()));
                }
            }
        }
        if (scene_graph.loaded && !scene_graph.path.empty())
        {
            std::string current = normalized_path(scene_graph.path);
            if (std::find(paths.begin(), paths.end(), current) == paths.end())
            {
                paths.push_back(current);
            }
        }
        std::sort(paths.begin(), paths.end(), [](const std::string& a, const std::string& b) { return file_name(a) < file_name(b); });
        return paths;
    }

    bool App::open_scene_graph(const std::string& path, std::string& error)
    {
        if (!project_loaded || project.is_scratch())
        {
            error = "scene graph switching requires a manifest-based project";
            return false;
        }
        if (scene_graph.loaded && normalized_path(scene_graph.path) == normalized_path(path))
        {
            graph_frame_requested = true;
            return true;
        }
        if (scene_graph.loaded && scene_graph.dirty && !save_graph(scene_graph, &error))
        {
            return false;
        }
        Graph graph;
        if (!graph.load(path, node_registry, error))
        {
            return false;
        }
        if (graph.kind != GraphKind::Scene)
        {
            error = file_name(path) + " is not a scene graph";
            return false;
        }
        scene_graph = GraphDocument{};
        scene_graph.path = normalized_path(path);
        scene_graph.graph = std::move(graph);
        scene_graph.loaded = true;
        workflow_kind = GraphKind::Scene;
        selected_node = 0;
        workflow_scene_dirty = true;
        workflow_error.clear();
        graph_frame_requested = true;
        project.set_scene_graph(manifest_relative_path(project.root(), scene_graph.path));
        if (!project.save_manifest(error))
        {
            return false;
        }
        status = "opened scene graph " + scene_graph.graph.name;
        return true;
    }

    bool App::create_shader_graph(const std::string& name, std::string& error, bool mesh_program)
    {
        if (name.empty())
        {
            error = "the shader graph needs a name";
            return false;
        }
        for (const GraphDocument& document : shader_graphs)
        {
            if (document.graph.name == name)
            {
                error = "a shader graph named \"" + name + "\" already exists";
                return false;
            }
        }
        const NodeDef* program = node_registry.find(mesh_program ? "shader.mesh_program" : "shader.program");
        const NodeDef* output = node_registry.find("shader.material_output");
        if (!program || !output)
        {
            error = "shader graph nodes are unavailable";
            return false;
        }
        std::string directory = path_join(project.root(), "graphs");
        std::error_code code;
        std::filesystem::create_directories(std::filesystem::path(directory), code);
        std::string path = unique_path(directory, slugify(name), ".json");
        Graph graph;
        graph.kind = GraphKind::Shader;
        graph.name = name;
        NodeId program_id = graph.add_node(*program, Vec2(60.0f, 120.0f));
        NodeId output_id = graph.add_node(*output, Vec2(420.0f, 120.0f));
        if (!mesh_program)
        {
            std::string pixel = ps_name;
            if (pixel.empty())
            {
                std::vector<std::string> pixels = library.pixel_shaders();
                if (!pixels.empty())
                {
                    pixel = pixels.front();
                }
            }
            graph.find_node(program_id)->params.set("name", Json("Main"));
            graph.find_node(program_id)->params.set("pixel", Json(pixel));
            graph.find_node(program_id)->params.set("vertex", Json(vs_name));
        }
        if (!graph.connect(program_id, 0, output_id, 0, node_registry, error))
        {
            return false;
        }
        if (!graph.save(path, error))
        {
            return false;
        }
        std::vector<std::string> paths;
        for (const GraphDocument& document : shader_graphs)
        {
            paths.push_back(manifest_relative_path(project.root(), document.path));
        }
        paths.push_back(manifest_relative_path(project.root(), path));
        project.set_shader_graphs(paths);
        if (!project.save_manifest(error))
        {
            return false;
        }
        GraphDocument document;
        document.path = path;
        document.graph = std::move(graph);
        document.loaded = true;
        shader_graphs.push_back(std::move(document));
        active_shader_graph = static_cast<int>(shader_graphs.size()) - 1;
        workflow_kind = GraphKind::Shader;
        selected_node = 0;
        workflow_error.clear();
        status = "created shader graph " + name;
        return true;
    }

    bool App::duplicate_current_graph(const std::string& name, std::string& error)
    {
        GraphDocument* source = workflow_kind == GraphKind::Scene ? (scene_graph.loaded ? &scene_graph : nullptr) : active_shader_document();
        if (!source)
        {
            error = "no graph is selected to duplicate";
            return false;
        }
        if (name.empty())
        {
            error = "the graph needs a name";
            return false;
        }
        for (const GraphDocument& document : shader_graphs)
        {
            if (document.graph.name == name)
            {
                error = "a shader graph named \"" + name + "\" already exists";
                return false;
            }
        }
        GraphDocument copy = *source;
        copy.graph.name = name;
        copy.path = unique_path(path_join(project.root(), "graphs"), slugify(name), ".json");
        copy.dirty = true;
        if (!copy.graph.save(copy.path, error))
        {
            return false;
        }
        if (copy.graph.kind == GraphKind::Scene)
        {
            project.set_scene_graph(manifest_relative_path(project.root(), copy.path));
            if (!project.save_manifest(error))
            {
                return false;
            }
            copy.dirty = false;
            scene_graph = std::move(copy);
            workflow_kind = GraphKind::Scene;
            selected_node = 0;
            workflow_scene_dirty = true;
            status = "duplicated graph as " + name;
            return true;
        }
        std::vector<std::string> paths;
        for (const GraphDocument& document : shader_graphs)
        {
            paths.push_back(manifest_relative_path(project.root(), document.path));
        }
        paths.push_back(manifest_relative_path(project.root(), copy.path));
        project.set_shader_graphs(paths);
        if (!project.save_manifest(error))
        {
            return false;
        }
        copy.dirty = false;
        shader_graphs.push_back(std::move(copy));
        active_shader_graph = static_cast<int>(shader_graphs.size()) - 1;
        selected_node = 0;
        status = "duplicated graph as " + name;
        return true;
    }

    bool App::rename_current_graph(const std::string& name, std::string& error)
    {
        GraphDocument* document = workflow_kind == GraphKind::Scene ? (scene_graph.loaded ? &scene_graph : nullptr) : active_shader_document();
        if (!document)
        {
            error = "no graph is selected to rename";
            return false;
        }
        if (name.empty())
        {
            error = "the graph needs a name";
            return false;
        }
        for (const GraphDocument& candidate : shader_graphs)
        {
            if (&candidate != document && candidate.graph.name == name)
            {
                error = "a shader graph named \"" + name + "\" already exists";
                return false;
            }
        }
        std::string old_name = document->graph.name;
        document->graph.name = name;
        document->dirty = true;
        if (!save_graph(*document, &error))
        {
            document->graph.name = old_name;
            return false;
        }
        bool scene_changed = false;
        if (document->graph.kind == GraphKind::Shader && scene_graph.loaded)
        {
            for (Node& node : scene_graph.graph.nodes)
            {
                if (node.type == "scene.object" && node.params.get_string("material") == old_name)
                {
                    node.params.set("material", Json(name));
                    scene_graph.dirty = true;
                    workflow_scene_dirty = true;
                    scene_changed = true;
                }
            }
        }
        if (workflow_preview_material == old_name)
        {
            workflow_preview_material = name;
        }
        if (scene_changed && !save_graph(scene_graph, &error))
        {
            return false;
        }
        if (!project.save_manifest(error))
        {
            return false;
        }
        status = "renamed graph to " + name;
        return true;
    }

    bool App::delete_current_graph(std::string& error)
    {
        GraphDocument* document = workflow_kind == GraphKind::Scene ? (scene_graph.loaded ? &scene_graph : nullptr) : active_shader_document();
        if (!document)
        {
            error = "no graph is selected to delete";
            return false;
        }
        std::string path = document->path;
        std::string name = document->graph.name;
        if (!project.is_inside_root(path))
        {
            error = "graph path is outside the project: " + path;
            return false;
        }
        std::error_code code;
        if (document->graph.kind == GraphKind::Scene)
        {
            project.set_scene_graph("");
            scene_graph = GraphDocument{};
            workflow_scene_dirty = true;
            workflow_enabled = false;
        }
        else
        {
            bool scene_changed = false;
            if (scene_graph.loaded)
            {
                for (Node& node : scene_graph.graph.nodes)
                {
                    if (node.type == "scene.object"
                        && (node.params.get_string("material") == name || node.params.get_string("material") == file_stem(path)))
                    {
                        node.params.set("material", Json(""));
                        scene_graph.dirty = true;
                        workflow_scene_dirty = true;
                        scene_changed = true;
                    }
                }
            }
            if (scene_changed && !save_graph(scene_graph, &error))
            {
                return false;
            }
            if (workflow_preview_material == name || workflow_preview_material == file_stem(path))
            {
                workflow_enabled = false;
                workflow_preview_material.clear();
            }
            shader_graphs.erase(shader_graphs.begin() + active_shader_graph);
            active_shader_graph = std::min(active_shader_graph, std::max(0, static_cast<int>(shader_graphs.size()) - 1));
            std::vector<std::string> paths;
            for (const GraphDocument& item : shader_graphs)
            {
                paths.push_back(manifest_relative_path(project.root(), item.path));
            }
            project.set_shader_graphs(paths);
            selected_node = 0;
        }
        std::filesystem::remove(std::filesystem::path(path), code);
        if (!project.save_manifest(error))
        {
            return false;
        }
        status = "deleted graph " + name;
        return true;
    }

    bool App::load_graphs(std::string& error)
    {
        node_registry = NodeRegistry{};
        register_builtin_nodes(node_registry);
        scene_graph = GraphDocument{};
        shader_graphs.clear();
        workflow_error.clear();
        scene_result = SceneResult{};
        scene_is_map = false;
        material_result = MaterialResult{};
        material_results.clear();
        post_results.clear();
        workflow_scene_dirty = true;
        workflow_mesh_revision = 0;
        active_shader_graph = 0;

        scripts.shutdown();
        std::string script_error;
        if (!scripts.initialize(project.root(), script_error))
        {
            workflow_error = script_error;
        }

        const ProjectManifest& manifest = project.manifest();
        if (!manifest.scene_graph.empty())
        {
            scene_graph.path = project.resolve(manifest.scene_graph);
            if (!file_exists(scene_graph.path))
            {
                workflow_error = "scene graph file not found: " + scene_graph.path;
            }
            else
            {
                std::string graph_error;
                if (!scene_graph.graph.load(scene_graph.path, node_registry, graph_error))
                {
                    workflow_error = "scene graph: " + graph_error;
                }
                else if (scene_graph.graph.kind != GraphKind::Scene)
                {
                    workflow_error = "not a scene graph: " + scene_graph.path;
                }
                else
                {
                    scene_graph.loaded = true;
                }
            }
        }

        for (const std::string& path : manifest.shader_graphs)
        {
            GraphDocument document;
            document.path = project.resolve(path);
            if (!file_exists(document.path))
            {
                workflow_error = "shader graph file not found: " + document.path;
                continue;
            }
            std::string graph_error;
            if (!document.graph.load(document.path, node_registry, graph_error))
            {
                workflow_error = "shader graph: " + graph_error;
                continue;
            }
            if (document.graph.kind != GraphKind::Shader)
            {
                workflow_error = "not a shader graph: " + document.path;
                continue;
            }
            document.loaded = true;
            shader_graphs.push_back(std::move(document));
        }

        if (!scene_graph.loaded && manifest.scene_graph.empty())
        {
            workflow_error = "the project has no scene graph";
        }
        if (shader_graphs.empty() && !manifest.shader_graphs.empty())
        {
            workflow_error = "the project has no usable shader graphs";
        }
        error = workflow_error;
        return true;
    }

    void App::clear_graph_history()
    {
        graph_undo_stack.clear();
        graph_redo_stack.clear();
        graph_undo_path.clear();
        graph_edit_snapshot = Json();
        graph_edit_path.clear();
        graph_edit_snapshot_valid = false;
        graph_undo_requested = false;
        graph_redo_requested = false;
    }

    void App::push_graph_undo(GraphDocument& document)
    {
        if (!graph_edit_snapshot_valid || graph_edit_path != document.path)
        {
            return;
        }
        if (graph_undo_path != document.path)
        {
            graph_undo_stack.clear();
            graph_redo_stack.clear();
            graph_undo_path = document.path;
        }
        graph_undo_stack.push_back(std::move(graph_edit_snapshot));
        graph_edit_snapshot = Json();
        graph_edit_path.clear();
        graph_edit_snapshot_valid = false;
        if (graph_undo_stack.size() > 64)
        {
            graph_undo_stack.erase(graph_undo_stack.begin());
        }
        graph_redo_stack.clear();
    }

    bool App::restore_graph_snapshot(GraphDocument& document, const Json& snapshot)
    {
        std::string error;
        if (!document.graph.from_json(snapshot, node_registry, error))
        {
            workflow_error = error;
            status = error;
            return false;
        }
        document.dirty = true;
        document.last_values.clear();
        workflow_scene_dirty = true;
        workflow_error.clear();
        reset_graph_ui();
        graph_frame_requested = true;
        return true;
    }

    void App::undo_graph(GraphDocument& document)
    {
        if (graph_undo_stack.empty() || graph_undo_path != document.path)
        {
            return;
        }
        graph_redo_stack.push_back(document.graph.to_json());
        Json snapshot = std::move(graph_undo_stack.back());
        graph_undo_stack.pop_back();
        restore_graph_snapshot(document, snapshot);
        graph_edit_snapshot_valid = false;
    }

    void App::redo_graph(GraphDocument& document)
    {
        if (graph_redo_stack.empty() || graph_undo_path != document.path)
        {
            return;
        }
        graph_undo_stack.push_back(document.graph.to_json());
        Json snapshot = std::move(graph_redo_stack.back());
        graph_redo_stack.pop_back();
        restore_graph_snapshot(document, snapshot);
        graph_edit_snapshot_valid = false;
    }

    bool App::save_graph(GraphDocument& document, std::string* error)
    {
        if (!document.loaded || document.path.empty())
        {
            return true;
        }
        if (!project.is_inside_root(document.path))
        {
            const std::string outside_error = "graph path is outside the project: " + document.path;
            workflow_error = outside_error;
            status = outside_error;
            if (error)
            {
                *error = outside_error;
            }
            return false;
        }
        std::string save_error;
        if (!document.graph.save(document.path, save_error))
        {
            workflow_error = save_error;
            status = save_error;
            if (error)
            {
                *error = save_error;
            }
            return false;
        }
        document.dirty = false;
        status = "saved " + file_name(document.path);
        return true;
    }

    bool App::save_graphs(std::string* error)
    {
        if (scene_graph.dirty && !save_graph(scene_graph, error))
        {
            return false;
        }
        for (GraphDocument& document : shader_graphs)
        {
            if (document.dirty && !save_graph(document, error))
            {
                return false;
            }
        }
        return true;
    }

    GraphDocument* App::active_shader_document()
    {
        if (active_shader_graph < 0 || active_shader_graph >= static_cast<int>(shader_graphs.size()))
        {
            return nullptr;
        }
        return &shader_graphs[active_shader_graph];
    }

    Graph* App::active_workflow_graph()
    {
        if (workflow_kind == GraphKind::Scene)
        {
            return scene_graph.loaded ? &scene_graph.graph : nullptr;
        }
        GraphDocument* document = active_shader_document();
        return document && document->loaded ? &document->graph : nullptr;
    }

    void App::mark_graph_dirty()
    {
        workflow_scene_dirty = true;
        workflow_error.clear();
    }

    void App::sync_material_graph()
    {
        if (!scene_graph.loaded)
        {
            return;
        }
        std::string material;
        for (const Node& node : scene_graph.graph.nodes)
        {
            if (node.type == "scene.object")
            {
                material = node.params.get_string("material");
                break;
            }
        }
        for (int index = 0; index < static_cast<int>(shader_graphs.size()); ++index)
        {
            if (shader_graphs[index].graph.name == material || file_stem(shader_graphs[index].path) == material)
            {
                active_shader_graph = index;
                return;
            }
        }
    }

    bool App::assign_material_graph_for_pixel(const std::string& pixel)
    {
        if (pixel.empty() || !scene_graph.loaded)
        {
            return false;
        }
        int match = -1;
        for (int index = 0; index < static_cast<int>(shader_graphs.size()); ++index)
        {
            for (const Node& node : shader_graphs[index].graph.nodes)
            {
                if (node.type == "shader.program" && node.params.get_string("pixel") == pixel)
                {
                    if (match < 0 || index == active_shader_graph)
                    {
                        match = index;
                    }
                    break;
                }
            }
        }
        if (match < 0)
        {
            return false;
        }
        const std::string material = shader_graphs[match].graph.name;
        bool assigned = false;
        for (Node& node : scene_graph.graph.nodes)
        {
            if (node.type == "scene.object")
            {
                node.params.set("material", Json(material));
                assigned = true;
                break;
            }
        }
        if (!assigned)
        {
            return false;
        }
        active_shader_graph = match;
        scene_graph.dirty = true;
        workflow_scene_dirty = true;
        return true;
    }

} // namespace psl