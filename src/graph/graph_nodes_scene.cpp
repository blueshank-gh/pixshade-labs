#include "data/util.h"
#include "graph_nodes_internal.h"
#include "render/obj_loader.h"
#include "render/surfaces.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace psl
{
    namespace graph_detail
    {
        namespace
        {
            Vec3 rotate_euler(const Vec3& value, const Vec3& degrees)
            {
                const float rx = degrees.x * kPi / 180.0f;
                const float ry = degrees.y * kPi / 180.0f;
                const float rz = degrees.z * kPi / 180.0f;
                Vec3 result = value;
                float c = std::cos(rx);
                float s = std::sin(rx);
                result = { result.x, result.y * c - result.z * s, result.y * s + result.z * c };
                c = std::cos(ry);
                s = std::sin(ry);
                result = { result.x * c + result.z * s, result.y, -result.x * s + result.z * c };
                c = std::cos(rz);
                s = std::sin(rz);
                result = { result.x * c - result.y * s, result.x * s + result.y * c, result.z };
                return result;
            }

            Mesh build_plane_mesh(float size, int subdivisions)
            {
                subdivisions = std::clamp(subdivisions, 1, 256);
                Mesh mesh;
                const float half = size * 0.5f;
                const int stride = subdivisions + 1;
                mesh.vertices.reserve(static_cast<std::size_t>(stride * stride));
                for (int z = 0; z <= subdivisions; ++z)
                {
                    for (int x = 0; x <= subdivisions; ++x)
                    {
                        MeshVertex vertex;
                        const float u = static_cast<float>(x) / static_cast<float>(subdivisions);
                        const float v = static_cast<float>(z) / static_cast<float>(subdivisions);
                        vertex.position = { -half + size * u, 0.0f, -half + size * v };
                        vertex.normal = { 0.0f, 1.0f, 0.0f };
                        vertex.uv = { u, v };
                        mesh.vertices.push_back(vertex);
                    }
                }
                mesh.indices.reserve(static_cast<std::size_t>(subdivisions * subdivisions * 6));
                for (int z = 0; z < subdivisions; ++z)
                {
                    for (int x = 0; x < subdivisions; ++x)
                    {
                        const uint32_t a = static_cast<uint32_t>(z * stride + x);
                        const uint32_t b = a + 1;
                        const uint32_t c = a + static_cast<uint32_t>(stride);
                        const uint32_t d = c + 1;
                        mesh.indices.push_back(a);
                        mesh.indices.push_back(c);
                        mesh.indices.push_back(b);
                        mesh.indices.push_back(b);
                        mesh.indices.push_back(c);
                        mesh.indices.push_back(d);
                    }
                }
                return mesh;
            }

            Mesh build_sphere_mesh(float radius, int segments, int rings)
            {
                segments = std::clamp(segments, 4, 256);
                rings = std::clamp(rings, 3, 128);
                const int stride = segments + 1;
                Mesh mesh;
                mesh.vertices.reserve(static_cast<std::size_t>((rings + 1) * stride));
                for (int ring = 0; ring <= rings; ++ring)
                {
                    const float v = static_cast<float>(ring) / static_cast<float>(rings);
                    const float phi = v * kPi;
                    const float y = std::cos(phi);
                    const float r = std::sin(phi);
                    for (int segment = 0; segment <= segments; ++segment)
                    {
                        const float u = static_cast<float>(segment) / static_cast<float>(segments);
                        const float theta = u * kPi * 2.0f;
                        const Vec3 direction = { std::cos(theta) * r, y, std::sin(theta) * r };
                        MeshVertex vertex;
                        vertex.position = direction * radius;
                        vertex.normal = std::abs(r) > 0.0001f ? direction : Vec3(0.0f, y < 0.0f ? -1.0f : 1.0f, 0.0f);
                        vertex.uv = { u, 1.0f - v };
                        mesh.vertices.push_back(vertex);
                    }
                }
                mesh.indices.reserve(static_cast<std::size_t>(rings * segments * 6));
                for (int ring = 0; ring < rings; ++ring)
                {
                    for (int segment = 0; segment < segments; ++segment)
                    {
                        const uint32_t a = static_cast<uint32_t>(ring * stride + segment);
                        const uint32_t b = a + 1;
                        const uint32_t c = a + static_cast<uint32_t>(stride);
                        const uint32_t d = c + 1;
                        mesh.indices.push_back(a);
                        mesh.indices.push_back(b);
                        mesh.indices.push_back(c);
                        mesh.indices.push_back(b);
                        mesh.indices.push_back(d);
                        mesh.indices.push_back(c);
                    }
                }
                return mesh;
            }

            void append_mesh(Mesh& target, const Mesh& source)
            {
                const uint32_t offset = static_cast<uint32_t>(target.vertices.size());
                target.vertices.insert(target.vertices.end(), source.vertices.begin(), source.vertices.end());
                target.indices.reserve(target.indices.size() + source.indices.size());
                for (uint32_t index : source.indices)
                {
                    target.indices.push_back(index + offset);
                }
            }

            struct MeshCacheEntry
            {
                uint64_t stamp = 0;
                std::shared_ptr<Mesh> mesh;
            };

            std::map<std::string, MeshCacheEntry>& mesh_cache()
            {
                static std::map<std::string, MeshCacheEntry> cache;
                return cache;
            }

            bool is_absolute_path(const std::string& path)
            {
                if (path.empty())
                {
                    return false;
                }
                if (path[0] == '/' || path[0] == '\\')
                {
                    return true;
                }
                return path.size() >= 2 && path[1] == ':';
            }

            std::string resolve_scene_path(const EvalContext& context, const std::string& path)
            {
                if (is_absolute_path(path))
                {
                    return normalized_path(path);
                }

                if (!context.project_root.empty())
                {
                    const std::string candidate = normalized_path(path_join(context.project_root, path));
                    if (file_exists(candidate))
                    {
                        return candidate;
                    }
                }

                for (const std::string& root : context.asset_roots)
                {
                    if (root.empty())
                    {
                        continue;
                    }
                    const std::string base = is_absolute_path(root) ? root : path_join(context.project_root, root);
                    const std::string candidate = normalized_path(path_join(base, path));
                    if (file_exists(candidate))
                    {
                        return candidate;
                    }
                }

                const std::string candidate = normalized_path(path);
                if (file_exists(candidate))
                {
                    return candidate;
                }

                if (!context.project_root.empty())
                {
                    return normalized_path(path_join(context.project_root, path));
                }
                return candidate;
            }

            bool load_cached_obj(const std::string& path, std::shared_ptr<Mesh>& mesh, std::string& error)
            {
                const uint64_t stamp = file_stamp(path);
                auto& cache = mesh_cache();
                auto found = cache.find(path);
                if (found != cache.end() && found->second.stamp == stamp)
                {
                    mesh = found->second.mesh;
                    return true;
                }

                Mesh loaded;
                if (!load_obj_mesh(path, loaded, error))
                {
                    if (found != cache.end())
                    {
                        cache.erase(found);
                    }
                    return false;
                }

                auto stored = std::make_shared<Mesh>(std::move(loaded));
                cache[path] = MeshCacheEntry{ stamp, stored };
                mesh = std::move(stored);
                return true;
            }
        } // namespace

        void register_scene_nodes(NodeRegistry& registry)
        {
            {
                NodeDef def;
                def.type = "scene.terrain";
                def.label = "Terrain";
                def.category = "Geometry";
                def.kind = GraphKind::Scene;
                def.params = {
                    float_param("size", "Size", 512.0, 16.0, 8192.0, 1.0),
                    int_param("grid", "Grid", 224, 2, 512),
                    float_param("height", "Height", 36.0, 0.0, 512.0, 0.5),
                    float_param("frequency", "Frequency", 0.008, 0.0001, 1.0, 0.0001),
                    int_param("seed", "Seed", 7, 0, 100000),
                    float_param("amount", "Amount", 0.9, 0.0, 1.0, 0.01),
                    float_param("cover", "Cover", 0.9, 0.0, 1.0, 0.01),
                    float_param("depth", "Depth", 6.0, 0.0, 64.0, 0.1),
                    bool_param("vertex_light", "Vertex light", true),
                };
                def.outputs = { { "Mesh", PortType::Mesh } };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    SurfaceParams params;
                    params.size = param_float(node.params, "size", params.size);
                    params.grid = param_int(node.params, "grid", params.grid);
                    params.height_amplitude = param_float(node.params, "height", params.height_amplitude);
                    params.height_frequency = param_float(node.params, "frequency", params.height_frequency);
                    params.height_seed = param_int(node.params, "seed", params.height_seed);
                    params.amount = param_float(node.params, "amount", params.amount);
                    params.cover = param_float(node.params, "cover", params.cover);
                    params.depth = param_float(node.params, "depth", params.depth);
                    params.vertex_light = param_bool(node.params, "vertex_light", params.vertex_light);
                    outputs[0] = Value::make_mesh(std::make_shared<Mesh>(build_surface(SurfaceType::Terrain, params)));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "scene.scenario";
                def.label = "Scenario Mesh";
                def.category = "Geometry";
                def.kind = GraphKind::Scene;
                def.outputs = { { "Mesh", PortType::Mesh } };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext& context, std::vector<Value>& outputs,
                                  std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    if (!context.host || !context.host->scenario_params)
                    {
                        error = "scenario mesh requires an active scenario";
                        return false;
                    }
                    outputs[0] = Value::make_mesh(
                        std::make_shared<Mesh>(build_surface(context.host->scenario_surface, *context.host->scenario_params)));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "scene.primitive";
                def.label = "Primitive";
                def.category = "Geometry";
                def.kind = GraphKind::Scene;
                def.params = {
                    enum_param("surface", "Surface", "object", { "object", "sky", "skydome", "screen" }),
                    float_param("size", "Size", 140.0, 1.0, 8192.0, 1.0),
                    int_param("grid", "Subdivisions", 1, 1, 64),
                };
                def.outputs = { { "Mesh", PortType::Mesh } };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    std::string surface = lowercase(param_string(node.params, "surface", "object"));
                    SurfaceType type = surface_from_name(surface);
                    SurfaceParams params;
                    float size = param_float(node.params, "size", 140.0f);
                    params.box_size = { size, size, size };
                    params.box_subdivisions = param_int(node.params, "grid", 1);
                    params.sky_radius = size;
                    outputs[0] = Value::make_mesh(std::make_shared<Mesh>(build_surface(type, params)));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "scene.plane";
                def.label = "Plane";
                def.category = "Geometry";
                def.kind = GraphKind::Scene;
                def.params = {
                    float_param("size", "Size", 512.0, 1.0, 16384.0, 1.0),
                    int_param("subdivisions", "Subdivisions", 64, 1, 256),
                };
                def.outputs = { { "Mesh", PortType::Mesh } };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    outputs[0] = Value::make_mesh(
                        std::make_shared<Mesh>(
                            build_plane_mesh(param_float(node.params, "size", 512.0f), param_int(node.params, "subdivisions", 64))));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "scene.sphere";
                def.label = "Sphere";
                def.category = "Geometry";
                def.kind = GraphKind::Scene;
                def.params = {
                    float_param("radius", "Radius", 100.0, 1.0, 8192.0, 1.0),
                    int_param("segments", "Segments", 48, 4, 256),
                    int_param("rings", "Rings", 24, 3, 128),
                };
                def.outputs = { { "Mesh", PortType::Mesh } };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    outputs[0] = Value::make_mesh(
                        std::make_shared<Mesh>(build_sphere_mesh(
                            param_float(node.params, "radius", 100.0f), param_int(node.params, "segments", 48),
                            param_int(node.params, "rings", 24))));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "scene.mesh";
                def.label = "Mesh";
                def.category = "Geometry";
                def.kind = GraphKind::Scene;
                def.params = {
                    path_param("path", "OBJ path", ""),
                    float_param("scale", "Scale", 1.0, 0.0, 1000.0, 0.01),
                };
                def.outputs = { { "Mesh", PortType::Mesh } };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext& context, std::vector<Value>& outputs,
                                  std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    const std::string path = trim_string(param_string(node.params, "path"));
                    if (path.empty())
                    {
                        error = "scene.mesh requires a path";
                        return false;
                    }

                    const std::string resolved = resolve_scene_path(context, path);
                    if (!file_exists(resolved))
                    {
                        error = "scene.mesh could not find " + path + " (resolved to " + resolved + ")";
                        return false;
                    }

                    std::shared_ptr<Mesh> mesh;
                    std::string load_error;
                    if (!load_cached_obj(resolved, mesh, load_error))
                    {
                        error = "scene.mesh " + file_name(resolved) + ": " + load_error;
                        return false;
                    }
                    if (!mesh)
                    {
                        error = "scene.mesh failed to load " + resolved;
                        return false;
                    }

                    const float scale = param_float(node.params, "scale", 1.0f);
                    if (std::abs(scale - 1.0f) > 1.0e-6f)
                    {
                        auto scaled = std::make_shared<Mesh>();
                        scaled->indices = mesh->indices;
                        scaled->vertices.reserve(mesh->vertices.size());
                        for (const MeshVertex& source : mesh->vertices)
                        {
                            MeshVertex vertex = source;
                            vertex.position = source.position * scale;
                            scaled->vertices.push_back(vertex);
                        }
                        mesh = std::move(scaled);
                    }

                    outputs[0] = Value::make_mesh(std::move(mesh));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "scene.transform";
                def.label = "Transform";
                def.category = "Geometry";
                def.kind = GraphKind::Scene;
                def.inputs = { { "Mesh", PortType::Mesh } };
                def.outputs = { { "Mesh", PortType::Mesh } };
                def.params = {
                    vec3_param("translation", "Translation", Vec3(0.0f, 0.0f, 0.0f)),
                    vec3_param("rotation", "Rotation", Vec3(0.0f, 0.0f, 0.0f)),
                    vec3_param("scale", "Scale", Vec3(1.0f, 1.0f, 1.0f)),
                };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 1, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    if (!inputs[0].mesh)
                    {
                        error = "transform has no mesh";
                        return false;
                    }
                    const Vec3 translation = param_vec3(node.params, "translation", Vec3(0.0f, 0.0f, 0.0f));
                    const Vec3 rotation = param_vec3(node.params, "rotation", Vec3(0.0f, 0.0f, 0.0f));
                    const Vec3 scale = param_vec3(node.params, "scale", Vec3(1.0f, 1.0f, 1.0f));
                    auto mesh = std::make_shared<Mesh>();
                    mesh->indices = inputs[0].mesh->indices;
                    mesh->vertices.reserve(inputs[0].mesh->vertices.size());
                    for (const MeshVertex& source : inputs[0].mesh->vertices)
                    {
                        MeshVertex vertex = source;
                        Vec3 position = { source.position.x * scale.x, source.position.y * scale.y, source.position.z * scale.z };
                        vertex.position = rotate_euler(position, rotation) + translation;
                        Vec3 normal = rotate_euler(source.normal, rotation);
                        vertex.normal = length(normal) > 0.0001f ? normalize(normal) : Vec3(0.0f, 0.0f, 1.0f);
                        mesh->vertices.push_back(vertex);
                    }
                    outputs[0] = Value::make_mesh(std::move(mesh));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "scene.merge";
                def.label = "Merge";
                def.category = "Geometry";
                def.kind = GraphKind::Scene;
                def.inputs = { { "A", PortType::Mesh }, { "B", PortType::Mesh } };
                def.outputs = { { "Mesh", PortType::Mesh } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 2, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    if (!inputs[0].mesh || !inputs[1].mesh)
                    {
                        error = "merge requires two meshes";
                        return false;
                    }
                    auto mesh = std::make_shared<Mesh>(*inputs[0].mesh);
                    append_mesh(*mesh, *inputs[1].mesh);
                    outputs[0] = Value::make_mesh(std::move(mesh));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "scene.array";
                def.label = "Array";
                def.category = "Geometry";
                def.kind = GraphKind::Scene;
                def.inputs = { { "Mesh", PortType::Mesh } };
                def.outputs = { { "Mesh", PortType::Mesh } };
                def.params = {
                    int_param("count", "Count", 2, 1, 128),
                    vec3_param("offset", "Offset", Vec3(160.0f, 0.0f, 0.0f)),
                };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 1, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    if (!inputs[0].mesh)
                    {
                        error = "array has no mesh";
                        return false;
                    }
                    const int count = std::clamp(param_int(node.params, "count", 2), 1, 128);
                    const Vec3 offset = param_vec3(node.params, "offset", Vec3(160.0f, 0.0f, 0.0f));
                    auto mesh = std::make_shared<Mesh>();
                    for (int index = 0; index < count; ++index)
                    {
                        const Vec3 shift = offset * static_cast<float>(index);
                        const uint32_t base = static_cast<uint32_t>(mesh->vertices.size());
                        mesh->vertices.reserve(mesh->vertices.size() + inputs[0].mesh->vertices.size());
                        for (const MeshVertex& source : inputs[0].mesh->vertices)
                        {
                            MeshVertex vertex = source;
                            vertex.position = vertex.position + shift;
                            mesh->vertices.push_back(vertex);
                        }
                        mesh->indices.reserve(mesh->indices.size() + inputs[0].mesh->indices.size());
                        for (uint32_t source_index : inputs[0].mesh->indices)
                        {
                            mesh->indices.push_back(source_index + base);
                        }
                    }
                    outputs[0] = Value::make_mesh(std::move(mesh));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "scene.output";
                def.label = "Scene Output";
                def.category = "Output";
                def.kind = GraphKind::Scene;
                def.inputs = { { "Mesh", PortType::Mesh } };
                def.params = {
                    string_param("material", "Material graph", ""),
                    enum_param("surface", "Surface", "scenario", { "scenario", "terrain", "object", "sky", "skydome", "screen" }),
                };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext& context, std::vector<Value>&, std::string& error) {
                    if (!context.scene)
                    {
                        error = "scene output requires a scene context";
                        return false;
                    }
                    if (!require_inputs(node, inputs, 1, error))
                    {
                        return false;
                    }
                    if (!inputs[0].mesh)
                    {
                        error = "scene output has no mesh";
                        return false;
                    }
                    context.scene->mesh = inputs[0].mesh;
                    std::string surface_name = lowercase(param_string(node.params, "surface", "scenario"));
                    if (surface_name == "scenario" && context.host)
                    {
                        context.scene->surface = context.host->scenario_surface;
                    }
                    else
                    {
                        context.scene->surface = surface_from_name(surface_name);
                    }
                    context.scene->material = param_string(node.params, "material");
                    context.scene->params = SurfaceParams{};
                    context.scene->valid = true;
                    return true;
                };
                registry.add(std::move(def));
            }
        }
    } // namespace graph_detail
} // namespace psl
