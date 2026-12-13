#pragma once

#include "backends/d3d9/backend.h"
#include "core/math_types.h"
#include "data/json.h"
#include "render/surfaces.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace psl
{
    class ShaderLibrary;
    class TextureLibrary;
    class ScriptEngine;

    using NodeId = uint64_t;
    using PinId = uint64_t;
    using LinkId = uint64_t;

    enum class GraphKind
    {
        Scene,
        Shader,
    };

    const char* graph_kind_name(GraphKind kind);
    GraphKind graph_kind_from_name(const std::string& name);

    enum class PortType
    {
        Float,
        Int,
        Bool,
        Vec2,
        Vec3,
        Vec4,
        Color,
        Matrix,
        Texture,
        Mesh,
        String,
        Pass,
        Lighting,
        Object,
        Scene,
        Post,
    };

    const char* port_type_name(PortType type);
    bool port_types_compatible(PortType from, PortType to);

    enum class MeshProgramMode
    {
        Lit,
        Unlit,
        Normal,
        Uv,
    };

    struct MeshProgramSettings
    {
        MeshProgramMode mode = MeshProgramMode::Unlit;
        bool vertex_color = true;
        Vec3 base_color{ 1.0f, 1.0f, 1.0f };
        float sun_strength = 1.0f;
        float ambient_strength = 1.0f;
        bool two_sided = true;
    };

    inline constexpr const char* kDefaultMeshMaterial = "@mesh";

    struct MaterialPass
    {
        std::string name;
        std::string pixel;
        std::string vertex;
        std::array<Vec4, 224> pixel_registers{};
        std::array<Vec4, 256> vertex_registers{};
        std::array<std::uint8_t, 224> pixel_written{};
        std::array<std::uint8_t, 256> vertex_written{};
        std::map<int, std::string> samplers;
        std::map<int, std::string> vertex_samplers;
        RenderState state;
        bool builtin_mesh = false;
        bool source_vertex_block = false;
        MeshProgramSettings mesh_program;
        bool valid = false;
    };

    struct MaterialPassList
    {
        std::vector<MaterialPass> passes;
    };

    struct SceneDrawItem
    {
        std::shared_ptr<Mesh> mesh;
        std::string material;
        SurfaceType surface = SurfaceType::Object;
        SurfaceParams params;
        Mat4 world = Mat4::identity();
        std::uint64_t revision = 0;
    };

    using SceneDrawList = std::vector<SceneDrawItem>;

    struct SceneLighting
    {
        bool has_sun = false;
        Vec3 sun_direction{ 0.38f, 0.42f, 0.82f };
        Vec3 sun_color{ 1.0f, 0.94f, 0.84f };
        float sun_intensity = 1.0f;
        bool has_ambient = false;
        Vec3 ambient_color{ 0.30f, 0.38f, 0.52f };
    };

    struct Value
    {
        PortType type = PortType::Float;
        float number = 0.0f;
        int integer = 0;
        bool boolean = false;
        Vec2 vec2;
        Vec3 vec3;
        Vec4 vec4;
        Mat4 matrix;
        std::string text;
        std::shared_ptr<Mesh> mesh;
        std::shared_ptr<MaterialPassList> pass;
        std::shared_ptr<SceneLighting> lighting;
        std::shared_ptr<SceneDrawItem> object;
        std::shared_ptr<SceneDrawList> scene;
        std::shared_ptr<std::vector<std::string>> post;

        static Value make_float(float value);
        static Value make_int(int value);
        static Value make_bool(bool value);
        static Value make_vec2(const Vec2& value);
        static Value make_vec3(const Vec3& value);
        static Value make_vec4(const Vec4& value);
        static Value make_matrix(const Mat4& value);
        static Value make_texture(const std::string& id);
        static Value make_string(const std::string& value);
        static Value make_mesh(std::shared_ptr<Mesh> value);
        static Value make_pass(std::shared_ptr<MaterialPassList> value);
        static Value make_lighting(std::shared_ptr<SceneLighting> value);
        static Value make_object(std::shared_ptr<SceneDrawItem> value);
        static Value make_scene(std::shared_ptr<SceneDrawList> value);
        static Value make_post(std::shared_ptr<std::vector<std::string>> value);
        static Value default_for(PortType type);
    };

    struct PortDef
    {
        std::string name;
        PortType type = PortType::Float;
    };

    struct Node
    {
        NodeId id = 0;
        std::string type;
        Vec2 position;
        Json params;
    };

    struct Link
    {
        LinkId id = 0;
        NodeId from_node = 0;
        int from_port = 0;
        NodeId to_node = 0;
        int to_port = 0;
    };

    enum class AnnotationKind
    {
        Comment,
        Group,
    };

    struct Annotation
    {
        NodeId id = 0;
        AnnotationKind kind = AnnotationKind::Comment;
        Vec2 position;
        Vec2 size{ 360.0f, 160.0f };
        Vec4 color{ 0.95f, 0.72f, 0.30f, 1.0f };
        std::string text;
        int z = 0;
    };

    enum class ParamKind
    {
        Float,
        Int,
        Bool,
        String,
        Enum,
        Vec3,
        Vec4,
        Color,
        Path,
        Script,
    };

    struct ParamDef
    {
        std::string name;
        std::string label;
        ParamKind kind = ParamKind::Float;
        Json default_value;
        double minimum = 0.0;
        double maximum = 1.0;
        double step = 0.0;
        std::vector<std::string> options;
        std::string hint;
    };

    struct EvalContext;

    using EvalFn = std::function<bool(const Node&, const std::vector<Value>&, EvalContext&, std::vector<Value>&, std::string&)>;

    struct NodeDef
    {
        std::string type;
        std::string label;
        std::string category;
        GraphKind kind = GraphKind::Shader;
        std::vector<PortDef> inputs;
        std::vector<PortDef> outputs;
        std::vector<ParamDef> params;
        EvalFn evaluate;
        bool dynamic = true;
    };

    class NodeRegistry
    {
    public:
        void add(NodeDef def);
        const NodeDef* find(const std::string& type) const;
        std::vector<const NodeDef*> for_kind(GraphKind kind) const;

    private:
        std::map<std::string, NodeDef> definitions_;
    };

    class Graph
    {
    public:
        GraphKind kind = GraphKind::Shader;
        std::string name;
        int schema = 3;
        std::vector<Node> nodes;
        std::vector<Link> links;
        std::vector<Annotation> annotations;

        Node* find_node(NodeId id);
        const Node* find_node(NodeId id) const;
        Annotation* find_annotation(NodeId id);
        const Annotation* find_annotation(NodeId id) const;
        NodeId add_node(const NodeDef& definition, const Vec2& position);
        NodeId add_annotation(Annotation annotation);
        bool remove_node(NodeId id);
        bool connect(NodeId from_node, int from_port, NodeId to_node, int to_port, const NodeRegistry& registry, std::string& error);
        bool disconnect_input(NodeId to_node, int to_port);
        const Link* link_into(NodeId to_node, int to_port) const;
        bool validate(const NodeRegistry& registry, std::string& error) const;

        Json to_json() const;
        bool from_json(const Json& document, const NodeRegistry& registry, std::string& error);
        bool save(const std::string& path, std::string& error) const;
        bool load(const std::string& path, const NodeRegistry& registry, std::string& error);

        NodeId next_node_id() const;
        LinkId next_link_id() const;
    };

    struct NodeEvaluation
    {
        std::vector<Value> inputs;
        std::vector<Value> outputs;
    };

    using NodeEvaluationMap = std::map<NodeId, NodeEvaluation>;

    struct GraphDocument
    {
        Graph graph;
        std::string path;
        bool dirty = false;
        bool loaded = false;
        NodeEvaluationMap last_values;
    };

    struct SceneResult
    {
        std::vector<SceneDrawItem> items;
        std::vector<std::string> post_stages;
        std::optional<SceneLighting> lighting;
        Vec3 map_center;
        float map_radius = 0.0f;
        bool map_scene = false;
        bool valid = false;
    };

    struct MaterialResult
    {
        std::vector<MaterialPass> passes;
        bool valid = false;
    };

    struct HostFrame
    {
        double time = 0.0;
        double delta = 0.0;
        std::uint64_t frame = 0;
        Camera camera;
        float aspect = 1.0f;
        int screen_width = 1280;
        int screen_height = 720;
        SurfaceType scenario_surface = SurfaceType::Terrain;
        const SurfaceParams* scenario_params = nullptr;
        const ShaderLibrary* shaders = nullptr;
        const TextureLibrary* textures = nullptr;
        RenderState render_state;
    };

    struct EvalContext
    {
        const HostFrame* host = nullptr;
        SceneResult* scene = nullptr;
        MaterialResult* material = nullptr;
        ScriptEngine* scripts = nullptr;
        std::string project_root;
        std::vector<std::string> asset_roots;
        std::vector<std::string> log;
    };

    bool evaluate_graph(
        const Graph& graph, const NodeRegistry& registry, EvalContext& context, std::string& error, NodeEvaluationMap* evaluations = nullptr);
    void register_builtin_nodes(NodeRegistry& registry);
    void shutdown_workflow_ui();
} // namespace psl
