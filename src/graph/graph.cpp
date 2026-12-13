#include "graph.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace psl
{
    namespace
    {
        bool read_node_id(const Json& value, NodeId& result)
        {
            if (!value.is_number())
            {
                return false;
            }
            double number = value.as_number();
            if (!std::isfinite(number) || number < 1.0 || number > 9007199254740992.0 || number != std::floor(number))
            {
                return false;
            }
            result = static_cast<NodeId>(number);
            return true;
        }

        bool read_finite_float(const Json& value, float& result)
        {
            if (!value.is_number())
            {
                return false;
            }
            double number = value.as_number();
            if (!std::isfinite(number))
            {
                return false;
            }
            float converted = static_cast<float>(number);
            if (!std::isfinite(converted))
            {
                return false;
            }
            result = converted;
            return true;
        }

        bool read_vec2_pair(const Json& value, Vec2& result)
        {
            if (!value.is_array() || value.as_array().size() != 2)
            {
                return false;
            }
            float x = 0.0f;
            float y = 0.0f;
            if (!read_finite_float(value.at(0), x) || !read_finite_float(value.at(1), y))
            {
                return false;
            }
            result = Vec2(x, y);
            return true;
        }

        bool read_color_value(const Json& value, Vec4& result)
        {
            if (!value.is_array() || value.as_array().size() != 4)
            {
                return false;
            }
            float components[4]{};
            for (int index = 0; index < 4; ++index)
            {
                if (!read_finite_float(value.at(static_cast<std::size_t>(index)), components[index]))
                {
                    return false;
                }
                components[index] = std::clamp(components[index], 0.0f, 1.0f);
            }
            result = Vec4(components[0], components[1], components[2], components[3]);
            return true;
        }

        bool read_int_value(const Json& value, int& result)
        {
            if (!value.is_number())
            {
                return false;
            }
            double number = value.as_number();
            if (!std::isfinite(number) || number != std::floor(number) || number < -2147483648.0 || number > 2147483647.0)
            {
                return false;
            }
            result = static_cast<int>(number);
            return true;
        }

        bool read_port_index(const Json& value, int& result)
        {
            if (!value.is_number())
            {
                return false;
            }
            double number = value.as_number();
            if (!std::isfinite(number) || number < 0.0 || number > 2147483647.0 || number != std::floor(number))
            {
                return false;
            }
            result = static_cast<int>(number);
            return true;
        }

        std::string join_strings(const std::vector<std::string>& values, const std::string& separator)
        {
            std::string result;
            for (std::size_t i = 0; i < values.size(); ++i)
            {
                if (i > 0)
                {
                    result += separator;
                }
                result += values[i];
            }
            return result;
        }

        std::vector<std::string> describe_nodes(const std::vector<Node>& nodes, const std::vector<int>& indegree)
        {
            std::vector<std::string> parts;
            for (std::size_t i = 0; i < nodes.size(); ++i)
            {
                if (indegree[i] > 0)
                {
                    parts.push_back(std::to_string(nodes[i].id) + " (" + nodes[i].type + ")");
                }
            }
            return parts;
        }

        bool topological_order(
            const std::vector<Node>& nodes, const std::vector<std::vector<std::size_t>>& dependents, std::vector<int> indegree,
            std::vector<std::size_t>& order, std::string& error)
        {
            order.clear();
            order.reserve(nodes.size());
            for (std::size_t i = 0; i < nodes.size(); ++i)
            {
                if (indegree[i] == 0)
                {
                    order.push_back(i);
                }
            }
            std::size_t head = 0;
            while (head < order.size())
            {
                std::size_t current = order[head];
                ++head;
                for (std::size_t next : dependents[current])
                {
                    if (indegree[next] > 0)
                    {
                        --indegree[next];
                        if (indegree[next] == 0)
                        {
                            order.push_back(next);
                        }
                    }
                }
            }
            if (order.size() != nodes.size())
            {
                error = "graph contains a cycle involving nodes " + join_strings(describe_nodes(nodes, indegree), ", ");
                return false;
            }
            return true;
        }

        Json default_params(const NodeDef& definition)
        {
            Json params = Json::Object{};
            for (const ParamDef& param : definition.params)
            {
                params.set(param.name, param.default_value);
            }
            return params;
        }
    } // namespace

    const char* graph_kind_name(GraphKind kind)
    {
        switch (kind)
        {
            case GraphKind::Scene:
                return "scene";
            case GraphKind::Shader:
                return "shader";
        }
        return "shader";
    }

    GraphKind graph_kind_from_name(const std::string& name)
    {
        if (name == "scene")
        {
            return GraphKind::Scene;
        }
        return GraphKind::Shader;
    }

    const char* port_type_name(PortType type)
    {
        switch (type)
        {
            case PortType::Float:
                return "float";
            case PortType::Int:
                return "int";
            case PortType::Bool:
                return "bool";
            case PortType::Vec2:
                return "vec2";
            case PortType::Vec3:
                return "vec3";
            case PortType::Vec4:
                return "vec4";
            case PortType::Color:
                return "color";
            case PortType::Matrix:
                return "matrix";
            case PortType::Texture:
                return "texture";
            case PortType::Mesh:
                return "mesh";
            case PortType::String:
                return "string";
            case PortType::Pass:
                return "pass";
            case PortType::Lighting:
                return "lighting";
            case PortType::Object:
                return "object";
            case PortType::Scene:
                return "scene";
            case PortType::Post:
                return "post";
        }
        return "float";
    }

    bool port_types_compatible(PortType from, PortType to)
    {
        if (from == to)
        {
            return true;
        }
        bool from_color = from == PortType::Vec4 || from == PortType::Color;
        bool to_color = to == PortType::Vec4 || to == PortType::Color;
        if (from_color && to_color)
        {
            return true;
        }
        bool from_numeric = from == PortType::Float || from == PortType::Int;
        bool to_numeric = to == PortType::Float || to == PortType::Int;
        if (from_numeric && to_numeric)
        {
            return true;
        }
        if (from == PortType::Float)
        {
            return to == PortType::Vec2 || to == PortType::Vec3 || to == PortType::Vec4 || to == PortType::Color;
        }
        if (from == PortType::Object && to == PortType::Scene)
        {
            return true;
        }
        return false;
    }

    Value Value::make_float(float value)
    {
        Value result;
        result.type = PortType::Float;
        result.number = value;
        return result;
    }

    Value Value::make_int(int value)
    {
        Value result;
        result.type = PortType::Int;
        result.integer = value;
        return result;
    }

    Value Value::make_bool(bool value)
    {
        Value result;
        result.type = PortType::Bool;
        result.boolean = value;
        return result;
    }

    Value Value::make_vec2(const Vec2& value)
    {
        Value result;
        result.type = PortType::Vec2;
        result.vec2 = value;
        return result;
    }

    Value Value::make_vec3(const Vec3& value)
    {
        Value result;
        result.type = PortType::Vec3;
        result.vec3 = value;
        return result;
    }

    Value Value::make_vec4(const Vec4& value)
    {
        Value result;
        result.type = PortType::Vec4;
        result.vec4 = value;
        return result;
    }

    Value Value::make_matrix(const Mat4& value)
    {
        Value result;
        result.type = PortType::Matrix;
        result.matrix = value;
        return result;
    }

    Value Value::make_texture(const std::string& id)
    {
        Value result;
        result.type = PortType::Texture;
        result.text = id;
        return result;
    }

    Value Value::make_string(const std::string& value)
    {
        Value result;
        result.type = PortType::String;
        result.text = value;
        return result;
    }

    Value Value::make_mesh(std::shared_ptr<Mesh> value)
    {
        Value result;
        result.type = PortType::Mesh;
        result.mesh = std::move(value);
        return result;
    }

    Value Value::make_pass(std::shared_ptr<MaterialPassList> value)
    {
        Value result;
        result.type = PortType::Pass;
        result.pass = std::move(value);
        return result;
    }

    Value Value::make_lighting(std::shared_ptr<SceneLighting> value)
    {
        Value result;
        result.type = PortType::Lighting;
        result.lighting = std::move(value);
        return result;
    }

    Value Value::make_object(std::shared_ptr<SceneDrawItem> value)
    {
        Value result;
        result.type = PortType::Object;
        result.object = std::move(value);
        return result;
    }

    Value Value::make_scene(std::shared_ptr<SceneDrawList> value)
    {
        Value result;
        result.type = PortType::Scene;
        result.scene = std::move(value);
        return result;
    }

    Value Value::make_post(std::shared_ptr<std::vector<std::string>> value)
    {
        Value result;
        result.type = PortType::Post;
        result.post = std::move(value);
        return result;
    }

    Value Value::default_for(PortType type)
    {
        Value result;
        result.type = type;
        if (type == PortType::Mesh)
        {
            result.mesh = std::make_shared<Mesh>();
        }
        else if (type == PortType::Object)
        {
            result.object = std::make_shared<SceneDrawItem>();
        }
        else if (type == PortType::Scene)
        {
            result.scene = std::make_shared<SceneDrawList>();
        }
        else if (type == PortType::Post)
        {
            result.post = std::make_shared<std::vector<std::string>>();
        }
        return result;
    }

    void NodeRegistry::add(NodeDef def)
    {
        std::string type = def.type;
        definitions_[type] = std::move(def);
    }

    const NodeDef* NodeRegistry::find(const std::string& type) const
    {
        auto it = definitions_.find(type);
        if (it == definitions_.end())
        {
            return nullptr;
        }
        return &it->second;
    }

    std::vector<const NodeDef*> NodeRegistry::for_kind(GraphKind kind) const
    {
        std::vector<const NodeDef*> result;
        for (const auto& entry : definitions_)
        {
            if (entry.second.kind == kind)
            {
                result.push_back(&entry.second);
            }
        }
        return result;
    }

    Node* Graph::find_node(NodeId id)
    {
        for (Node& node : nodes)
        {
            if (node.id == id)
            {
                return &node;
            }
        }
        return nullptr;
    }

    const Node* Graph::find_node(NodeId id) const
    {
        for (const Node& node : nodes)
        {
            if (node.id == id)
            {
                return &node;
            }
        }
        return nullptr;
    }

    Annotation* Graph::find_annotation(NodeId id)
    {
        for (Annotation& annotation : annotations)
        {
            if (annotation.id == id)
            {
                return &annotation;
            }
        }
        return nullptr;
    }

    const Annotation* Graph::find_annotation(NodeId id) const
    {
        for (const Annotation& annotation : annotations)
        {
            if (annotation.id == id)
            {
                return &annotation;
            }
        }
        return nullptr;
    }

    NodeId Graph::add_annotation(Annotation annotation)
    {
        std::set<NodeId> used;
        for (const Node& node : nodes)
        {
            used.insert(node.id);
        }
        for (const Annotation& existing : annotations)
        {
            used.insert(existing.id);
        }
        for (const Link& link : links)
        {
            used.insert(static_cast<NodeId>(link.id));
        }
        NodeId id = 1;
        while (used.find(id) != used.end())
        {
            ++id;
        }
        annotation.id = id;
        annotations.push_back(std::move(annotation));
        return annotations.back().id;
    }

    NodeId Graph::add_node(const NodeDef& definition, const Vec2& position)
    {
        Node node;
        node.id = next_node_id();
        node.type = definition.type;
        node.position = position;
        node.params = default_params(definition);
        nodes.push_back(std::move(node));
        return nodes.back().id;
    }

    bool Graph::remove_node(NodeId id)
    {
        auto node_it = std::find_if(nodes.begin(), nodes.end(), [id](const Node& node) { return node.id == id; });
        if (node_it == nodes.end())
        {
            return false;
        }
        nodes.erase(node_it);
        links.erase(
            std::remove_if(links.begin(), links.end(), [id](const Link& link) { return link.from_node == id || link.to_node == id; }), links.end());
        return true;
    }

    bool Graph::connect(NodeId from_node, int from_port, NodeId to_node, int to_port, const NodeRegistry& registry, std::string& error)
    {
        const Node* source = find_node(from_node);
        if (source == nullptr)
        {
            error = "source node " + std::to_string(from_node) + " does not exist";
            return false;
        }
        const Node* target = find_node(to_node);
        if (target == nullptr)
        {
            error = "target node " + std::to_string(to_node) + " does not exist";
            return false;
        }

        const NodeDef* source_definition = registry.find(source->type);
        if (source_definition == nullptr)
        {
            error = "source node " + std::to_string(from_node) + " has unknown type \"" + source->type + "\"";
            return false;
        }
        const NodeDef* target_definition = registry.find(target->type);
        if (target_definition == nullptr)
        {
            error = "target node " + std::to_string(to_node) + " has unknown type \"" + target->type + "\"";
            return false;
        }

        if (from_port < 0 || static_cast<std::size_t>(from_port) >= source_definition->outputs.size())
        {
            error = "output port " + std::to_string(from_port) + " is out of range on node " + std::to_string(from_node);
            return false;
        }
        if (to_port < 0 || static_cast<std::size_t>(to_port) >= target_definition->inputs.size())
        {
            error = "input port " + std::to_string(to_port) + " is out of range on node " + std::to_string(to_node);
            return false;
        }

        PortType from_type = source_definition->outputs[from_port].type;
        PortType to_type = target_definition->inputs[to_port].type;
        if (!port_types_compatible(from_type, to_type))
        {
            error = "cannot connect " + std::string(port_type_name(from_type)) + " output to " + port_type_name(to_type) + " input";
            return false;
        }

        std::set<NodeId> visited;
        std::vector<NodeId> pending;
        pending.push_back(to_node);
        while (!pending.empty())
        {
            NodeId current = pending.back();
            pending.pop_back();
            if (current == from_node)
            {
                error = "linking node " + std::to_string(from_node) + " to node " + std::to_string(to_node) + " would create a cycle";
                return false;
            }
            if (!visited.insert(current).second)
            {
                continue;
            }
            for (const Link& link : links)
            {
                if (link.from_node == current)
                {
                    pending.push_back(link.to_node);
                }
            }
        }

        links.erase(
            std::remove_if(
                links.begin(), links.end(), [to_node, to_port](const Link& link) { return link.to_node == to_node && link.to_port == to_port; }),
            links.end());

        Link link;
        link.id = next_link_id();
        link.from_node = from_node;
        link.from_port = from_port;
        link.to_node = to_node;
        link.to_port = to_port;
        links.push_back(link);
        return true;
    }

    bool Graph::disconnect_input(NodeId to_node, int to_port)
    {
        std::size_t before = links.size();
        links.erase(
            std::remove_if(
                links.begin(), links.end(), [to_node, to_port](const Link& link) { return link.to_node == to_node && link.to_port == to_port; }),
            links.end());
        return links.size() != before;
    }

    const Link* Graph::link_into(NodeId to_node, int to_port) const
    {
        for (const Link& link : links)
        {
            if (link.to_node == to_node && link.to_port == to_port)
            {
                return &link;
            }
        }
        return nullptr;
    }

    bool Graph::validate(const NodeRegistry& registry, std::string& error) const
    {
        std::map<NodeId, std::size_t> index_by_id;
        std::vector<const NodeDef*> definitions(nodes.size(), nullptr);
        for (std::size_t i = 0; i < nodes.size(); ++i)
        {
            const Node& node = nodes[i];
            if (node.id == 0)
            {
                error = "node " + std::to_string(i) + " has an invalid id of 0";
                return false;
            }
            if (!index_by_id.emplace(node.id, i).second)
            {
                error = "duplicate node id " + std::to_string(node.id);
                return false;
            }
            const NodeDef* definition = registry.find(node.type);
            if (definition == nullptr)
            {
                error = "node " + std::to_string(node.id) + " has unknown type \"" + node.type + "\"";
                return false;
            }
            if (definition->kind != kind)
            {
                error = "node " + std::to_string(node.id) + " type \"" + node.type + "\" belongs to a " + graph_kind_name(definition->kind)
                    + " graph but this graph is a " + graph_kind_name(kind) + " graph";
                return false;
            }
            definitions[i] = definition;
        }

        if (kind == GraphKind::Shader)
        {
            int material_outputs = 0;
            for (const Node& node : nodes)
            {
                if (node.type == "shader.material_output")
                {
                    ++material_outputs;
                }
            }
            if (material_outputs > 1)
            {
                error = "a shader graph may contain only one Material Output node";
                return false;
            }
        }

        std::set<std::pair<NodeId, int>> inputs;
        std::map<std::pair<NodeId, int>, int> pass_output_uses;
        std::vector<std::vector<std::size_t>> dependents(nodes.size());
        std::vector<int> indegree(nodes.size(), 0);

        for (const Link& link : links)
        {
            auto from_it = index_by_id.find(link.from_node);
            if (from_it == index_by_id.end())
            {
                error = "link " + std::to_string(link.id) + " references missing source node " + std::to_string(link.from_node);
                return false;
            }
            auto to_it = index_by_id.find(link.to_node);
            if (to_it == index_by_id.end())
            {
                error = "link " + std::to_string(link.id) + " references missing target node " + std::to_string(link.to_node);
                return false;
            }

            const NodeDef* source_definition = definitions[from_it->second];
            const NodeDef* target_definition = definitions[to_it->second];
            if (link.from_port < 0 || static_cast<std::size_t>(link.from_port) >= source_definition->outputs.size())
            {
                error = "link " + std::to_string(link.id) + " output port " + std::to_string(link.from_port) + " is out of range on node "
                    + std::to_string(link.from_node);
                return false;
            }
            if (link.to_port < 0 || static_cast<std::size_t>(link.to_port) >= target_definition->inputs.size())
            {
                error = "link " + std::to_string(link.id) + " input port " + std::to_string(link.to_port) + " is out of range on node "
                    + std::to_string(link.to_node);
                return false;
            }

            PortType from_type = source_definition->outputs[link.from_port].type;
            PortType to_type = target_definition->inputs[link.to_port].type;
            if (!port_types_compatible(from_type, to_type))
            {
                error = "link " + std::to_string(link.id) + " connects " + port_type_name(from_type) + " to " + port_type_name(to_type);
                return false;
            }
            if (from_type == PortType::Pass)
            {
                if (++pass_output_uses[std::make_pair(link.from_node, link.from_port)] > 1)
                {
                    error = "node " + std::to_string(link.from_node) + " Pass output can connect to only one input";
                    return false;
                }
            }
            if (!inputs.emplace(link.to_node, link.to_port).second)
            {
                error = "node " + std::to_string(link.to_node) + " input port " + std::to_string(link.to_port) + " has multiple links";
                return false;
            }

            dependents[from_it->second].push_back(to_it->second);
            ++indegree[to_it->second];
        }

        for (const Node& node : nodes)
        {
            int required_input = -1;
            std::string required_name;
            if (node.type == "shader.pass")
            {
                required_input = 0;
                required_name = "Pass";
            }
            else if (node.type == "shader.material_output")
            {
                required_input = 0;
                required_name = "Pass";
            }
            if (required_input >= 0 && inputs.find(std::make_pair(node.id, required_input)) == inputs.end())
            {
                error = "node " + std::to_string(node.id) + " (" + node.type + ") needs a " + required_name + " input";
                return false;
            }
        }

        std::vector<std::size_t> order;
        return topological_order(nodes, dependents, indegree, order, error);
    }

    Json Graph::to_json() const
    {
        Json document = Json::Object{};
        document.set("schema", schema);
        document.set("kind", graph_kind_name(kind));
        document.set("name", name);

        Json node_array = Json::Array{};
        for (const Node& node : nodes)
        {
            Json item = Json::Object{};
            item.set("id", static_cast<double>(node.id));
            item.set("type", node.type);

            Json position = Json::Array{};
            position.push(static_cast<double>(node.position.x));
            position.push(static_cast<double>(node.position.y));
            item.set("pos", position);

            item.set("params", node.params.is_object() ? node.params : Json(Json::Object{}));
            node_array.push(item);
        }
        document.set("nodes", node_array);

        Json link_array = Json::Array{};
        for (const Link& link : links)
        {
            Json item = Json::Object{};
            Json from = Json::Object{};
            from.set("node", static_cast<double>(link.from_node));
            from.set("port", link.from_port);
            item.set("from", from);
            Json to = Json::Object{};
            to.set("node", static_cast<double>(link.to_node));
            to.set("port", link.to_port);
            item.set("to", to);
            link_array.push(item);
        }
        document.set("links", link_array);

        Json annotation_array = Json::Array{};
        for (const Annotation& annotation : annotations)
        {
            Json item = Json::Object{};
            item.set("id", static_cast<double>(annotation.id));
            item.set("kind", annotation.kind == AnnotationKind::Group ? "group" : "comment");

            Json position = Json::Array{};
            position.push(static_cast<double>(annotation.position.x));
            position.push(static_cast<double>(annotation.position.y));
            item.set("pos", position);

            Json size = Json::Array{};
            size.push(static_cast<double>(annotation.size.x));
            size.push(static_cast<double>(annotation.size.y));
            item.set("size", size);

            Json color = Json::Array{};
            color.push(static_cast<double>(annotation.color.x));
            color.push(static_cast<double>(annotation.color.y));
            color.push(static_cast<double>(annotation.color.z));
            color.push(static_cast<double>(annotation.color.w));
            item.set("color", color);

            item.set("text", annotation.text);
            item.set("z", annotation.z);
            annotation_array.push(item);
        }
        if (!annotation_array.empty())
        {
            document.set("annotations", annotation_array);
        }

        return document;
    }

    bool Graph::from_json(const Json& document, const NodeRegistry& registry, std::string& error)
    {
        if (!document.is_object())
        {
            error = "the graph document must be a JSON object";
            return false;
        }

        int schema_value = document.get_int("schema", 3);
        if (schema_value != 3)
        {
            error = "unsupported graph schema " + std::to_string(schema_value);
            return false;
        }

        std::string kind_name = document.get_string("kind", "shader");
        Graph candidate;
        if (kind_name == "scene")
        {
            candidate.kind = GraphKind::Scene;
        }
        else if (kind_name == "shader")
        {
            candidate.kind = GraphKind::Shader;
        }
        else
        {
            error = "unsupported graph kind \"" + kind_name + "\"";
            return false;
        }
        candidate.schema = schema_value;
        candidate.name = document.get_string("name");

        std::map<NodeId, const NodeDef*> definitions;
        std::set<NodeId> removed_nodes;

        const Json* node_list = document.find("nodes");
        if (node_list != nullptr && !node_list->is_null())
        {
            if (!node_list->is_array())
            {
                error = "nodes must be an array";
                return false;
            }
            const Json::Array& items = node_list->as_array();
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                const Json& item = items[i];
                std::string context = "node " + std::to_string(i);
                if (!item.is_object())
                {
                    error = context + " must be an object";
                    return false;
                }

                const Json* id_value = item.find("id");
                NodeId id = 0;
                if (id_value == nullptr || !read_node_id(*id_value, id))
                {
                    error = context + " has a missing or invalid id";
                    return false;
                }

                context = "node " + std::to_string(id);
                if (definitions.find(id) != definitions.end())
                {
                    error = context + " has a duplicate id";
                    return false;
                }

                std::string type = item.get_string("type");
                if (type.empty())
                {
                    error = context + " is missing its type";
                    return false;
                }
                if (candidate.kind == GraphKind::Scene && (type == "scene.model" || type == "scene.camera" || type == "scene.scenario"))
                {
                    removed_nodes.insert(id);
                    continue;
                }
                const NodeDef* definition = registry.find(type);
                if (definition == nullptr)
                {
                    error = context + " has unknown type \"" + type + "\"";
                    return false;
                }
                if (definition->kind != candidate.kind)
                {
                    error = context + " type \"" + type + "\" belongs to a " + graph_kind_name(definition->kind) + " graph, not a "
                        + graph_kind_name(candidate.kind) + " graph";
                    return false;
                }

                Node node;
                node.id = id;
                node.type = type;

                const Json* position = item.find("pos");
                if (position != nullptr && !position->is_null())
                {
                    if (!position->is_array() || position->as_array().size() < 2)
                    {
                        error = context + " position must be an array of two numbers";
                        return false;
                    }
                    const Json::Array& coordinates = position->as_array();
                    if (!coordinates[0].is_number() || !coordinates[1].is_number())
                    {
                        error = context + " position must be an array of two numbers";
                        return false;
                    }
                    node.position = Vec2(static_cast<float>(coordinates[0].as_number()), static_cast<float>(coordinates[1].as_number()));
                }

                Json params = default_params(*definition);
                const Json* params_value = item.find("params");
                if (params_value != nullptr && !params_value->is_null())
                {
                    if (!params_value->is_object())
                    {
                        error = context + " params must be an object";
                        return false;
                    }
                    for (const Json::Member& member : params_value->as_object())
                    {
                        params.set(member.first, member.second);
                    }
                }
                node.params = std::move(params);

                definitions[id] = definition;
                candidate.nodes.push_back(std::move(node));
            }
        }

        const Json* annotation_list = document.find("annotations");
        if (annotation_list != nullptr && !annotation_list->is_null())
        {
            if (!annotation_list->is_array())
            {
                error = "annotations must be an array";
                return false;
            }
            const Json::Array& items = annotation_list->as_array();
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                const Json& item = items[i];
                std::string context = "annotation " + std::to_string(i);
                if (!item.is_object())
                {
                    error = context + " must be an object";
                    return false;
                }

                const Json* id_value = item.find("id");
                NodeId id = 0;
                if (id_value == nullptr || !read_node_id(*id_value, id))
                {
                    error = context + " has a missing or invalid id";
                    return false;
                }
                context = "annotation " + std::to_string(id);
                if (definitions.find(id) != definitions.end())
                {
                    error = context + " collides with a node id";
                    return false;
                }
                for (const Annotation& existing : candidate.annotations)
                {
                    if (existing.id == id)
                    {
                        error = context + " has a duplicate id";
                        return false;
                    }
                }

                std::string annotation_kind = item.get_string("kind");
                Annotation annotation;
                annotation.id = id;
                if (annotation_kind == "comment")
                {
                    annotation.kind = AnnotationKind::Comment;
                }
                else if (annotation_kind == "group")
                {
                    annotation.kind = AnnotationKind::Group;
                }
                else
                {
                    error = context + " has an unsupported kind \"" + annotation_kind + "\"";
                    return false;
                }

                const Json* position_value = item.find("pos");
                if (position_value != nullptr && !position_value->is_null())
                {
                    if (!read_vec2_pair(*position_value, annotation.position))
                    {
                        error = context + " position must be an array of two finite numbers";
                        return false;
                    }
                }

                const Json* size_value = item.find("size");
                if (size_value != nullptr && !size_value->is_null())
                {
                    if (!read_vec2_pair(*size_value, annotation.size))
                    {
                        error = context + " size must be an array of two finite numbers";
                        return false;
                    }
                }

                if (annotation.kind == AnnotationKind::Group)
                {
                    if (!(annotation.size.x > 0.0f) || !(annotation.size.y > 0.0f))
                    {
                        error = context + " size must be positive";
                        return false;
                    }
                    annotation.size.x = std::clamp(annotation.size.x, 64.0f, 20000.0f);
                    annotation.size.y = std::clamp(annotation.size.y, 64.0f, 20000.0f);
                }
                else
                {
                    annotation.size.x = std::clamp(annotation.size.x, 60.0f, 20000.0f);
                    annotation.size.y = std::clamp(annotation.size.y, 16.0f, 20000.0f);
                }

                const Json* text_value = item.find("text");
                if (text_value != nullptr && !text_value->is_null())
                {
                    if (!text_value->is_string())
                    {
                        error = context + " text must be a string";
                        return false;
                    }
                    annotation.text = text_value->as_string();
                    if (annotation.text.size() > 16384)
                    {
                        annotation.text.resize(16384);
                    }
                }

                const Json* color_value = item.find("color");
                if (color_value != nullptr && !color_value->is_null())
                {
                    if (!read_color_value(*color_value, annotation.color))
                    {
                        error = context + " color must be an array of four numbers";
                        return false;
                    }
                }

                const Json* z_value = item.find("z");
                if (z_value != nullptr && !z_value->is_null())
                {
                    if (!read_int_value(*z_value, annotation.z))
                    {
                        error = context + " z must be an integer";
                        return false;
                    }
                }

                candidate.annotations.push_back(std::move(annotation));
            }
        }

        const Json* link_list = document.find("links");
        if (link_list != nullptr && !link_list->is_null())
        {
            if (!link_list->is_array())
            {
                error = "links must be an array";
                return false;
            }
            const Json::Array& items = link_list->as_array();
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                const Json& item = items[i];
                std::string context = "link " + std::to_string(i);
                if (!item.is_object())
                {
                    error = context + " must be an object";
                    return false;
                }

                const Json* from = item.find("from");
                const Json* to = item.find("to");
                if (from == nullptr || !from->is_object() || to == nullptr || !to->is_object())
                {
                    error = context + " must have from and to objects";
                    return false;
                }

                NodeId from_node = 0;
                NodeId to_node = 0;
                int from_port = 0;
                int to_port = 0;
                const Json* from_node_value = from->find("node");
                const Json* from_port_value = from->find("port");
                const Json* to_node_value = to->find("node");
                const Json* to_port_value = to->find("port");
                if (from_node_value == nullptr || !read_node_id(*from_node_value, from_node) || from_port_value == nullptr
                    || !read_port_index(*from_port_value, from_port))
                {
                    error = context + " has an invalid from endpoint";
                    return false;
                }
                if (to_node_value == nullptr || !read_node_id(*to_node_value, to_node) || to_port_value == nullptr
                    || !read_port_index(*to_port_value, to_port))
                {
                    error = context + " has an invalid to endpoint";
                    return false;
                }
                if (removed_nodes.find(from_node) != removed_nodes.end() || removed_nodes.find(to_node) != removed_nodes.end())
                {
                    continue;
                }

                auto from_it = definitions.find(from_node);
                if (from_it == definitions.end())
                {
                    error = context + " references missing source node " + std::to_string(from_node);
                    return false;
                }
                auto to_it = definitions.find(to_node);
                if (to_it == definitions.end())
                {
                    error = context + " references missing target node " + std::to_string(to_node);
                    return false;
                }

                const NodeDef* source_definition = from_it->second;
                const NodeDef* target_definition = to_it->second;
                if (candidate.kind == GraphKind::Scene && target_definition->type == "scene.output")
                {
                    if (source_definition->type == "scene.sun")
                    {
                        to_port = 1;
                    }
                    else if (source_definition->type == "scene.ambient")
                    {
                        to_port = 2;
                    }
                }
                if (static_cast<std::size_t>(from_port) >= source_definition->outputs.size())
                {
                    error = context + " has out of range output port " + std::to_string(from_port) + " on node " + std::to_string(from_node);
                    return false;
                }
                if (static_cast<std::size_t>(to_port) >= target_definition->inputs.size())
                {
                    error = context + " has out of range input port " + std::to_string(to_port) + " on node " + std::to_string(to_node);
                    return false;
                }
                PortType from_type = source_definition->outputs[from_port].type;
                PortType to_type = target_definition->inputs[to_port].type;
                if (!port_types_compatible(from_type, to_type))
                {
                    error = context + " connects " + port_type_name(from_type) + " to " + port_type_name(to_type);
                    return false;
                }

                Link link;
                link.id = candidate.next_link_id();
                link.from_node = from_node;
                link.from_port = from_port;
                link.to_node = to_node;
                link.to_port = to_port;
                candidate.links.push_back(link);
            }
        }

        std::string validation_error;
        if (!candidate.validate(registry, validation_error))
        {
            error = validation_error;
            return false;
        }

        *this = std::move(candidate);
        return true;
    }

    bool Graph::save(const std::string& path, std::string& error) const
    {
        return Json::save_file(path, to_json(), error, 2);
    }

    bool Graph::load(const std::string& path, const NodeRegistry& registry, std::string& error)
    {
        Json document;
        if (!Json::load_file(path, document, error))
        {
            return false;
        }
        std::string parse_error;
        if (!from_json(document, registry, parse_error))
        {
            error = path + ": " + parse_error;
            return false;
        }
        return true;
    }

    NodeId Graph::next_node_id() const
    {
        std::set<NodeId> used;
        for (const Node& node : nodes)
        {
            used.insert(node.id);
        }
        for (const Annotation& annotation : annotations)
        {
            used.insert(annotation.id);
        }
        NodeId id = 1;
        while (used.find(id) != used.end())
        {
            ++id;
        }
        return id;
    }

    LinkId Graph::next_link_id() const
    {
        std::set<LinkId> used;
        for (const Link& link : links)
        {
            used.insert(link.id);
        }
        for (const Annotation& annotation : annotations)
        {
            used.insert(static_cast<LinkId>(annotation.id));
        }
        LinkId id = 1;
        while (used.find(id) != used.end())
        {
            ++id;
        }
        return id;
    }

    bool evaluate_graph(const Graph& graph, const NodeRegistry& registry, EvalContext& context, std::string& error, NodeEvaluationMap* evaluations)
    {
        if (evaluations)
        {
            evaluations->clear();
        }
        const std::size_t count = graph.nodes.size();
        std::vector<const NodeDef*> definitions(count, nullptr);
        std::map<NodeId, std::size_t> index_by_id;
        for (std::size_t i = 0; i < count; ++i)
        {
            const Node& node = graph.nodes[i];
            if (node.id == 0)
            {
                error = "node " + std::to_string(i) + " has an invalid id of 0";
                return false;
            }
            if (!index_by_id.emplace(node.id, i).second)
            {
                error = "duplicate node id " + std::to_string(node.id);
                return false;
            }
            const NodeDef* definition = registry.find(node.type);
            if (definition == nullptr)
            {
                error = "node " + std::to_string(node.id) + " has unknown type \"" + node.type + "\"";
                return false;
            }
            if (definition->kind != graph.kind)
            {
                error = "node " + std::to_string(node.id) + " type \"" + node.type + "\" belongs to a " + graph_kind_name(definition->kind)
                    + " graph but this graph is a " + graph_kind_name(graph.kind) + " graph";
                return false;
            }
            definitions[i] = definition;
        }

        std::vector<std::vector<std::size_t>> dependents(count);
        std::vector<int> indegree(count, 0);
        std::map<std::pair<NodeId, int>, const Link*> input_links;
        for (const Link& link : graph.links)
        {
            auto to_it = index_by_id.find(link.to_node);
            if (to_it == index_by_id.end())
            {
                continue;
            }
            const NodeDef* target_definition = definitions[to_it->second];
            if (link.to_port < 0 || static_cast<std::size_t>(link.to_port) >= target_definition->inputs.size())
            {
                continue;
            }
            input_links.emplace(std::make_pair(link.to_node, link.to_port), &link);

            auto from_it = index_by_id.find(link.from_node);
            if (from_it == index_by_id.end())
            {
                continue;
            }
            dependents[from_it->second].push_back(to_it->second);
            ++indegree[to_it->second];
        }

        std::vector<std::size_t> order;
        if (!topological_order(graph.nodes, dependents, indegree, order, error))
        {
            return false;
        }

        std::vector<std::vector<Value>> cached(count);
        for (std::size_t order_index = 0; order_index < order.size(); ++order_index)
        {
            std::size_t index = order[order_index];
            const Node& node = graph.nodes[index];
            const NodeDef* definition = definitions[index];

            std::vector<Value> inputs;
            inputs.reserve(definition->inputs.size());
            for (std::size_t port = 0; port < definition->inputs.size(); ++port)
            {
                const PortDef& input_port = definition->inputs[port];
                Value value = Value::default_for(input_port.type);
                auto link_it = input_links.find(std::make_pair(node.id, static_cast<int>(port)));
                if (link_it != input_links.end())
                {
                    const Link& link = *link_it->second;
                    auto source_it = index_by_id.find(link.from_node);
                    if (source_it != index_by_id.end())
                    {
                        std::size_t source_index = source_it->second;
                        const NodeDef* source_definition = definitions[source_index];
                        if (link.from_port >= 0 && static_cast<std::size_t>(link.from_port) < source_definition->outputs.size()
                            && static_cast<std::size_t>(link.from_port) < cached[source_index].size()
                            && port_types_compatible(source_definition->outputs[link.from_port].type, input_port.type))
                        {
                            value = cached[source_index][static_cast<std::size_t>(link.from_port)];
                        }
                    }
                }
                inputs.push_back(std::move(value));
            }

            std::vector<Value> outputs(definition->outputs.size());
            for (std::size_t output_index = 0; output_index < outputs.size(); ++output_index)
            {
                outputs[output_index] = Value::default_for(definition->outputs[output_index].type);
            }

            if (definition->evaluate)
            {
                std::string node_error;
                if (!definition->evaluate(node, inputs, context, outputs, node_error))
                {
                    if (node_error.empty())
                    {
                        node_error = "evaluation failed";
                    }
                    std::string label = node.type;
                    if (!definition->label.empty() && definition->label != node.type)
                    {
                        label += ", " + definition->label;
                    }
                    error = "node " + std::to_string(node.id) + " (" + label + "): " + node_error;
                    return false;
                }
            }

            if (evaluations)
            {
                (*evaluations)[node.id] = NodeEvaluation{ inputs, outputs };
            }
            cached[index] = std::move(outputs);
        }

        return true;
    }
} // namespace psl
