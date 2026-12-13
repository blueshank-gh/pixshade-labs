#include "graph_nodes_internal.h"

#include <utility>

namespace psl
{
    namespace graph_detail
    {
        void register_shader_matrix(NodeRegistry& registry)
        {
            {
                NodeDef def;
                def.type = "shader.matrix_multiply";
                def.label = "Matrix Multiply";
                def.category = "Matrix";
                def.kind = GraphKind::Shader;
                def.inputs = { { "A", PortType::Matrix }, { "B", PortType::Matrix } };
                def.outputs = { { "Matrix", PortType::Matrix } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 2, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    outputs[0] = Value::make_matrix(inputs[0].matrix * inputs[1].matrix);
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.matrix_transform_point";
                def.label = "Transform Point";
                def.category = "Matrix";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Matrix", PortType::Matrix }, { "Point", PortType::Vec4 } };
                def.outputs = { { "Point", PortType::Vec4 } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 2, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    Vec4 point = vec4_value(inputs[1]);
                    point.w = 1.0f;
                    outputs[0] = Value::make_vec4(point * inputs[0].matrix);
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.matrix_transform_direction";
                def.label = "Transform Direction";
                def.category = "Matrix";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Matrix", PortType::Matrix }, { "Direction", PortType::Vec4 } };
                def.outputs = { { "Direction", PortType::Vec4 } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 2, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    Vec4 direction = vec4_value(inputs[1]);
                    direction.w = 0.0f;
                    outputs[0] = Value::make_vec4(direction * inputs[0].matrix);
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.matrix_transpose";
                def.label = "Matrix Transpose";
                def.category = "Matrix";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Matrix", PortType::Matrix } };
                def.outputs = { { "Matrix", PortType::Matrix } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 1, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    Mat4 result;
                    for (int row = 0; row < 4; ++row)
                    {
                        for (int column = 0; column < 4; ++column)
                        {
                            result.m[row][column] = inputs[0].matrix.m[column][row];
                        }
                    }
                    outputs[0] = Value::make_matrix(result);
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.matrix_inverse";
                def.label = "Matrix Inverse";
                def.category = "Matrix";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Matrix", PortType::Matrix } };
                def.outputs = { { "Matrix", PortType::Matrix } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 1, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    outputs[0] = Value::make_matrix(inverse(inputs[0].matrix));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.matrix_compose";
                def.label = "Compose TRS";
                def.category = "Matrix";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Translation", PortType::Vec4 }, { "Rotation", PortType::Vec4 }, { "Scale", PortType::Vec4 } };
                def.outputs = { { "Matrix", PortType::Matrix } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 3, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    const Vec3 translation_value = vec3_value(inputs[0]);
                    const Vec3 rotation_value = vec3_value(inputs[1]);
                    const Vec3 scale_value = vec3_value(inputs[2]);
                    outputs[0] = Value::make_matrix(scaling(scale_value) * rotation_euler(rotation_value) * translation(translation_value));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.matrix_rows";
                def.label = "Matrix Rows";
                def.category = "Matrix";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Matrix", PortType::Matrix } };
                def.outputs = {
                    { "Row 0", PortType::Vec4 },
                    { "Row 1", PortType::Vec4 },
                    { "Row 2", PortType::Vec4 },
                    { "Row 3", PortType::Vec4 },
                };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 1, error) || !require_outputs(node, outputs, 4, error))
                    {
                        return false;
                    }
                    for (int row = 0; row < 4; ++row)
                    {
                        outputs[row] = Value::make_vec4(inputs[0].matrix.row(row));
                    }
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.matrix_from_rows";
                def.label = "Matrix From Rows";
                def.category = "Matrix";
                def.kind = GraphKind::Shader;
                def.inputs = {
                    { "Row 0", PortType::Vec4 },
                    { "Row 1", PortType::Vec4 },
                    { "Row 2", PortType::Vec4 },
                    { "Row 3", PortType::Vec4 },
                };
                def.outputs = { { "Matrix", PortType::Matrix } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_inputs(node, inputs, 4, error) || !require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    Mat4 result;
                    for (int row = 0; row < 4; ++row)
                    {
                        const Vec4 value = vec4_value(inputs[row]);
                        result.m[row][0] = value.x;
                        result.m[row][1] = value.y;
                        result.m[row][2] = value.z;
                        result.m[row][3] = value.w;
                    }
                    outputs[0] = Value::make_matrix(result);
                    return true;
                };
                registry.add(std::move(def));
            }
        }
    } // namespace graph_detail
} // namespace psl
