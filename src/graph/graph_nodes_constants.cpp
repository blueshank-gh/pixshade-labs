#include "graph_nodes_internal.h"

#include <utility>

namespace psl
{
    namespace graph_detail
    {
        void register_shader_constants(NodeRegistry& registry)
        {
            {
                NodeDef def;
                def.type = "shader.float";
                def.label = "Float";
                def.category = "Constants";
                def.kind = GraphKind::Shader;
                def.params = { float_param("value", "Value", 0.0, -100000.0, 100000.0, 0.01) };
                def.outputs = { { "Value", PortType::Float } };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    outputs[0] = Value::make_float(param_float(node.params, "value", 0.0f));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.vector";
                def.label = "Vector";
                def.category = "Constants";
                def.kind = GraphKind::Shader;
                def.params = {
                    float_param("x", "X", 0.0, -100000.0, 100000.0, 0.01),
                    float_param("y", "Y", 0.0, -100000.0, 100000.0, 0.01),
                    float_param("z", "Z", 0.0, -100000.0, 100000.0, 0.01),
                    float_param("w", "W", 1.0, -100000.0, 100000.0, 0.01),
                };
                def.outputs = { { "Value", PortType::Vec4 } };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    outputs[0] = Value::make_vec4(
                        { param_float(node.params, "x", 0.0f), param_float(node.params, "y", 0.0f), param_float(node.params, "z", 0.0f),
                          param_float(node.params, "w", 1.0f) });
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.color";
                def.label = "Color";
                def.category = "Constants";
                def.kind = GraphKind::Shader;
                def.params = { vec4_param("color", "Color", Vec4(1.0f, 1.0f, 1.0f, 1.0f), ParamKind::Color) };
                def.outputs = { { "Color", PortType::Color } };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    outputs[0] = Value::make_vec4(param_vec4(node.params, "color", Vec4(1.0f, 1.0f, 1.0f, 1.0f)));
                    outputs[0].type = PortType::Color;
                    return true;
                };
                registry.add(std::move(def));
            }
        }
    } // namespace graph_detail
} // namespace psl
