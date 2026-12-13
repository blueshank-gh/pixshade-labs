#include "graph_nodes_internal.h"

#include <utility>

namespace psl
{
    namespace graph_detail
    {
        void register_shader_bindings(NodeRegistry& registry)
        {
            {
                NodeDef def;
                def.type = "shader.register";
                def.label = "Register";
                def.category = "Bindings";
                def.kind = GraphKind::Shader;
                def.params = {
                    int_param("index", "Index", 0, 0, 255),
                    enum_param("stage", "Stage", "ps", { "ps", "vs" }),
                    enum_param("component", "Component", "all", { "all", "x", "y", "z", "w" }),
                };
                def.inputs = { { "Value", PortType::Vec4 }, { "Pass", PortType::Pass } };
                def.outputs = { { "Pass", PortType::Pass } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    int index = param_int(node.params, "index", 0);
                    bool vertex = param_string(node.params, "stage", "ps") == "vs";
                    int limit = vertex ? 256 : 224;
                    if (index < 0 || index >= limit)
                    {
                        error = "register index is out of range";
                        return false;
                    }
                    Value value_source = inputs.empty() ? Value() : inputs[0];
                    std::string component = param_string(node.params, "component", "all");
                    auto write = [&](Vec4& target, std::uint8_t& written) {
                        if (component == "x")
                        {
                            target.x = scalar_value(value_source);
                            written = static_cast<std::uint8_t>(written | 1u);
                        }
                        else if (component == "y")
                        {
                            target.y = scalar_value(value_source);
                            written = static_cast<std::uint8_t>(written | 2u);
                        }
                        else if (component == "z")
                        {
                            target.z = scalar_value(value_source);
                            written = static_cast<std::uint8_t>(written | 4u);
                        }
                        else if (component == "w")
                        {
                            target.w = scalar_value(value_source);
                            written = static_cast<std::uint8_t>(written | 8u);
                        }
                        else
                        {
                            target = vec4_value(value_source);
                            written = 0xFu;
                        }
                    };

                    if (inputs.size() < 2 || !inputs[1].pass)
                    {
                        outputs[0] = Value::make_pass(nullptr);
                        return true;
                    }
                    if (inputs[1].pass->passes.empty())
                    {
                        error = "register node has an empty pass";
                        return false;
                    }
                    MaterialPass& pass = inputs[1].pass->passes.back();
                    Vec4& target = vertex ? pass.vertex_registers[index] : pass.pixel_registers[index];
                    std::uint8_t& written = vertex ? pass.vertex_written[index] : pass.pixel_written[index];
                    write(target, written);
                    outputs[0] = Value::make_pass(inputs[1].pass);
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.source_vertex_block";
                def.label = "Source Vertex Block";
                def.category = "Bindings";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Pass", PortType::Pass } };
                def.outputs = { { "Pass", PortType::Pass } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    if (inputs.empty() || !inputs[0].pass)
                    {
                        outputs[0] = Value::make_pass(nullptr);
                        return true;
                    }
                    if (inputs[0].pass->passes.empty())
                    {
                        error = "source vertex block node has an empty pass";
                        return false;
                    }
                    inputs[0].pass->passes.back().source_vertex_block = true;
                    outputs[0] = Value::make_pass(inputs[0].pass);
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.register_matrix";
                def.label = "Register Matrix";
                def.category = "Bindings";
                def.kind = GraphKind::Shader;
                def.params = {
                    int_param("index", "Index", 0, 0, 252),
                    enum_param("stage", "Stage", "ps", { "ps", "vs" }),
                };
                def.inputs = { { "Value", PortType::Matrix }, { "Pass", PortType::Pass } };
                def.outputs = { { "Pass", PortType::Pass } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    const int index = param_int(node.params, "index", 0);
                    const bool vertex = param_string(node.params, "stage", "ps") == "vs";
                    const int limit = vertex ? 256 : 224;
                    if (index < 0 || index + 3 >= limit)
                    {
                        error = "matrix register index is out of range";
                        return false;
                    }
                    if (inputs.size() < 2 || !inputs[1].pass)
                    {
                        outputs[0] = Value::make_pass(nullptr);
                        return true;
                    }
                    if (inputs[1].pass->passes.empty())
                    {
                        error = "matrix register node has an empty pass";
                        return false;
                    }
                    const Mat4 matrix = inputs[0].type == PortType::Matrix ? inputs[0].matrix : Mat4::identity();
                    MaterialPass& pass = inputs[1].pass->passes.back();
                    for (int row = 0; row < 4; ++row)
                    {
                        if (vertex)
                        {
                            pass.vertex_registers[index + row] = matrix.row(row);
                            pass.vertex_written[index + row] = 0xFu;
                        }
                        else
                        {
                            pass.pixel_registers[index + row] = matrix.row(row);
                            pass.pixel_written[index + row] = 0xFu;
                        }
                    }
                    outputs[0] = Value::make_pass(inputs[1].pass);
                    return true;
                };
                registry.add(std::move(def));
            }
        }
    } // namespace graph_detail
} // namespace psl
