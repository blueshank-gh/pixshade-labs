#include "graph_nodes_internal.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

namespace psl
{
    namespace graph_detail
    {
        void register_shader_vector(NodeRegistry& registry)
        {
            {
                NodeDef def;
                def.type = "shader.compose";
                def.label = "Compose";
                def.category = "Vector";
                def.kind = GraphKind::Shader;
                def.inputs = { { "X", PortType::Float }, { "Y", PortType::Float }, { "Z", PortType::Float }, { "W", PortType::Float } };
                def.outputs = { { "Value", PortType::Vec4 } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 4, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    outputs[0] = Value::make_vec4(
                        { scalar_value(inputs[0]), scalar_value(inputs[1]), scalar_value(inputs[2]), scalar_value(inputs[3]) });
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.split";
                def.label = "Split";
                def.category = "Vector";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Value", PortType::Vec4 } };
                def.outputs = { { "X", PortType::Float }, { "Y", PortType::Float }, { "Z", PortType::Float }, { "W", PortType::Float } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 1, error) || !require_outputs(node, outputs, 4, error))
                    {
                        return false;
                    }
                    Vec4 value = vec4_value(inputs[0]);
                    outputs[0] = Value::make_float(value.x);
                    outputs[1] = Value::make_float(value.y);
                    outputs[2] = Value::make_float(value.z);
                    outputs[3] = Value::make_float(value.w);
                    return true;
                };
                registry.add(std::move(def));
            }

            auto add_vector_binary = [&](const char* type, const char* label, std::function<Vec4(Vec4, Vec4)> operation) {
                NodeDef def;
                def.type = type;
                def.label = label;
                def.category = "Vector";
                def.kind = GraphKind::Shader;
                def.inputs = { { "A", PortType::Vec4 }, { "B", PortType::Vec4 } };
                def.outputs = { { "Value", PortType::Vec4 } };
                def.evaluate =
                    [operation](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                        if (!require_inputs(node, inputs, 2, error) || !require_outputs(node, outputs, 1, error))
                        {
                            return false;
                        }
                        outputs[0] = Value::make_vec4(operation(vec4_value(inputs[0]), vec4_value(inputs[1])));
                        return true;
                    };
                registry.add(std::move(def));
            };

            add_vector_binary("shader.vector_add", "Vector Add", [](Vec4 a, Vec4 b) { return Vec4(a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w); });
            add_vector_binary(
                "shader.vector_subtract", "Vector Subtract", [](Vec4 a, Vec4 b) { return Vec4(a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w); });
            add_vector_binary(
                "shader.vector_multiply", "Vector Multiply", [](Vec4 a, Vec4 b) { return Vec4(a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w); });
            {
                NodeDef def;
                def.type = "shader.vector_scale";
                def.label = "Vector Scale";
                def.category = "Vector";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Value", PortType::Vec4 }, { "Factor", PortType::Float } };
                def.outputs = { { "Value", PortType::Vec4 } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 2, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    Vec4 value = vec4_value(inputs[0]);
                    float factor = scalar_value(inputs[1]);
                    outputs[0] = Value::make_vec4(Vec4(value.x * factor, value.y * factor, value.z * factor, value.w * factor));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.vector_lerp";
                def.label = "Vector Lerp";
                def.category = "Vector";
                def.kind = GraphKind::Shader;
                def.inputs = { { "A", PortType::Vec4 }, { "B", PortType::Vec4 }, { "T", PortType::Float } };
                def.outputs = { { "Value", PortType::Vec4 } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 3, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    Vec4 a = vec4_value(inputs[0]);
                    Vec4 b = vec4_value(inputs[1]);
                    float t = std::clamp(scalar_value(inputs[2]), 0.0f, 1.0f);
                    outputs[0] = Value::make_vec4(Vec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.dot3";
                def.label = "Dot";
                def.category = "Vector";
                def.kind = GraphKind::Shader;
                def.inputs = { { "A", PortType::Vec3 }, { "B", PortType::Vec3 } };
                def.outputs = { { "Value", PortType::Float } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 2, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    Vec3 a = vec3_value(inputs[0]);
                    Vec3 b = vec3_value(inputs[1]);
                    outputs[0] = Value::make_float(a.x * b.x + a.y * b.y + a.z * b.z);
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.length3";
                def.label = "Length";
                def.category = "Vector";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Value", PortType::Vec3 } };
                def.outputs = { { "Value", PortType::Float } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 1, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    Vec3 value = vec3_value(inputs[0]);
                    outputs[0] = Value::make_float(std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.normalize3";
                def.label = "Normalize";
                def.category = "Vector";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Value", PortType::Vec3 } };
                def.outputs = { { "Value", PortType::Vec3 } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 1, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    Vec3 value = vec3_value(inputs[0]);
                    float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
                    outputs[0] = Value::make_vec3(length > 1.0e-8f ? Vec3(value.x / length, value.y / length, value.z / length) : Vec3());
                    return true;
                };
                registry.add(std::move(def));
            }
        }
    } // namespace graph_detail
} // namespace psl
