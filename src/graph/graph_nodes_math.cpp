#include "graph_nodes_internal.h"

#include <cmath>
#include <functional>
#include <utility>

namespace psl
{
    namespace graph_detail
    {
        void register_shader_math(NodeRegistry& registry)
        {
            {
                NodeDef def;
                def.type = "shader.add";
                def.label = "Add";
                def.category = "Math";
                def.kind = GraphKind::Shader;
                def.inputs = { { "A", PortType::Float }, { "B", PortType::Float } };
                def.outputs = { { "Value", PortType::Float } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 2, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    outputs[0] = Value::make_float(scalar_value(inputs[0]) + scalar_value(inputs[1]));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.multiply";
                def.label = "Multiply";
                def.category = "Math";
                def.kind = GraphKind::Shader;
                def.inputs = { { "A", PortType::Float }, { "B", PortType::Float } };
                def.outputs = { { "Value", PortType::Float } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 2, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    outputs[0] = Value::make_float(scalar_value(inputs[0]) * scalar_value(inputs[1]));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.wrap";
                def.label = "Wrap";
                def.category = "Math";
                def.kind = GraphKind::Shader;
                def.params = { float_param("period", "Period", 8.0, 0.0001, 100000.0, 0.1) };
                def.inputs = { { "Value", PortType::Float } };
                def.outputs = { { "Value", PortType::Float } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 1, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    float period = param_float(node.params, "period", 8.0f);
                    if (period <= 0.0f)
                    {
                        period = 1.0f;
                    }
                    outputs[0] = Value::make_float(std::fmod(scalar_value(inputs[0]), period));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.sine";
                def.label = "Sine";
                def.category = "Math";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Value", PortType::Float } };
                def.outputs = { { "Value", PortType::Float } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 1, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    outputs[0] = Value::make_float(std::sin(scalar_value(inputs[0])));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.lerp";
                def.label = "Lerp";
                def.category = "Math";
                def.kind = GraphKind::Shader;
                def.inputs = { { "A", PortType::Float }, { "B", PortType::Float }, { "T", PortType::Float } };
                def.outputs = { { "Value", PortType::Float } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 3, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    float t = std::clamp(scalar_value(inputs[2]), 0.0f, 1.0f);
                    outputs[0] = Value::make_float(scalar_value(inputs[0]) * (1.0f - t) + scalar_value(inputs[1]) * t);
                    return true;
                };
                registry.add(std::move(def));
            }
        }

        void register_shader_math_extended(NodeRegistry& registry)
        {
            auto add_unary = [&](const char* type, const char* label, std::function<float(float)> operation) {
                NodeDef def;
                def.type = type;
                def.label = label;
                def.category = "Math";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Value", PortType::Float } };
                def.outputs = { { "Value", PortType::Float } };
                def.evaluate =
                    [operation](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                        if (!require_inputs(node, inputs, 1, error) || !require_outputs(node, outputs, 1, error))
                        {
                            return false;
                        }
                        outputs[0] = Value::make_float(operation(scalar_value(inputs[0])));
                        return true;
                    };
                registry.add(std::move(def));
            };

            auto add_binary = [&](const char* type, const char* label, std::function<float(float, float)> operation) {
                NodeDef def;
                def.type = type;
                def.label = label;
                def.category = "Math";
                def.kind = GraphKind::Shader;
                def.inputs = { { "A", PortType::Float }, { "B", PortType::Float } };
                def.outputs = { { "Value", PortType::Float } };
                def.evaluate =
                    [operation](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                        if (!require_inputs(node, inputs, 2, error) || !require_outputs(node, outputs, 1, error))
                        {
                            return false;
                        }
                        outputs[0] = Value::make_float(operation(scalar_value(inputs[0]), scalar_value(inputs[1])));
                        return true;
                    };
                registry.add(std::move(def));
            };

            add_unary("shader.abs", "Abs", [](float value) { return std::abs(value); });
            add_unary("shader.fract", "Fract", [](float value) { return value - std::floor(value); });
            add_unary("shader.floor", "Floor", [](float value) { return std::floor(value); });
            add_unary("shader.ceil", "Ceil", [](float value) { return std::ceil(value); });
            add_unary("shader.round", "Round", [](float value) { return std::round(value); });
            add_unary("shader.saturate", "Saturate", [](float value) { return std::clamp(value, 0.0f, 1.0f); });
            add_unary("shader.one_minus", "One Minus", [](float value) { return 1.0f - value; });
            add_unary("shader.cosine", "Cosine", [](float value) { return std::cos(value); });

            add_binary("shader.subtract", "Subtract", [](float a, float b) { return a - b; });
            add_binary("shader.divide", "Divide", [](float a, float b) { return std::abs(b) > 1.0e-8f ? a / b : 0.0f; });
            add_binary("shader.power", "Power", [](float a, float b) { return std::pow(a, b); });
            add_binary("shader.minimum", "Minimum", [](float a, float b) { return std::min(a, b); });
            add_binary("shader.maximum", "Maximum", [](float a, float b) { return std::max(a, b); });
            add_binary("shader.step", "Step", [](float edge, float value) { return value >= edge ? 1.0f : 0.0f; });

            {
                NodeDef def;
                def.type = "shader.clamp";
                def.label = "Clamp";
                def.category = "Math";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Value", PortType::Float } };
                def.outputs = { { "Value", PortType::Float } };
                def.params = {
                    float_param("min", "Min", 0.0, -100000.0, 100000.0, 0.01),
                    float_param("max", "Max", 1.0, -100000.0, 100000.0, 0.01),
                };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 1, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    float minimum = param_float(node.params, "min", 0.0f);
                    float maximum = param_float(node.params, "max", 1.0f);
                    if (minimum > maximum)
                    {
                        std::swap(minimum, maximum);
                    }
                    outputs[0] = Value::make_float(std::clamp(scalar_value(inputs[0]), minimum, maximum));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.remap";
                def.label = "Remap";
                def.category = "Math";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Value", PortType::Float } };
                def.outputs = { { "Value", PortType::Float } };
                def.params = {
                    float_param("in_min", "In Min", 0.0, -100000.0, 100000.0, 0.01),
                    float_param("in_max", "In Max", 1.0, -100000.0, 100000.0, 0.01),
                    float_param("out_min", "Out Min", 0.0, -100000.0, 100000.0, 0.01),
                    float_param("out_max", "Out Max", 1.0, -100000.0, 100000.0, 0.01),
                    bool_param("clamp", "Clamp result", true),
                };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 1, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    float in_min = param_float(node.params, "in_min", 0.0f);
                    float in_max = param_float(node.params, "in_max", 1.0f);
                    float out_min = param_float(node.params, "out_min", 0.0f);
                    float out_max = param_float(node.params, "out_max", 1.0f);
                    float value = scalar_value(inputs[0]);
                    float t = std::abs(in_max - in_min) > 1.0e-8f ? (value - in_min) / (in_max - in_min) : 0.0f;
                    if (param_bool(node.params, "clamp", true))
                    {
                        t = std::clamp(t, 0.0f, 1.0f);
                    }
                    outputs[0] = Value::make_float(out_min + t * (out_max - out_min));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.smoothstep";
                def.label = "Smoothstep";
                def.category = "Math";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Edge 0", PortType::Float }, { "Edge 1", PortType::Float }, { "Value", PortType::Float } };
                def.outputs = { { "Value", PortType::Float } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 3, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    float edge0 = scalar_value(inputs[0]);
                    float edge1 = scalar_value(inputs[1]);
                    float value = scalar_value(inputs[2]);
                    if (std::abs(edge1 - edge0) < 1.0e-8f)
                    {
                        outputs[0] = Value::make_float(value >= edge1 ? 1.0f : 0.0f);
                        return true;
                    }
                    float t = std::clamp((value - edge0) / (edge1 - edge0), 0.0f, 1.0f);
                    outputs[0] = Value::make_float(t * t * (3.0f - 2.0f * t));
                    return true;
                };
                registry.add(std::move(def));
            }
        }
    } // namespace graph_detail
} // namespace psl
