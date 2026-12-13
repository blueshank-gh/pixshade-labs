#include "graph_nodes_internal.h"

#include <cmath>
#include <string>
#include <utility>

namespace psl
{
    namespace graph_detail
    {
        namespace
        {
            Vec4 vec4_from_vec3(const Vec3& value, float w)
            {
                return { value.x, value.y, value.z, w };
            }

            bool require_host(const Node& node, EvalContext& context, std::string& error)
            {
                if (!context.host)
                {
                    error = node.type + " requires a host frame";
                    return false;
                }
                return true;
            }
        } // namespace

        void register_shader_camera(NodeRegistry& registry)
        {
            {
                NodeDef def;
                def.type = "shader.camera_eye";
                def.label = "Eye Position";
                def.category = "Camera";
                def.kind = GraphKind::Shader;
                def.outputs = { { "Eye", PortType::Vec4 } };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext& context, std::vector<Value>& outputs,
                                  std::string& error) {
                    if (!require_outputs(node, outputs, 1, error) || !require_host(node, context, error))
                    {
                        return false;
                    }
                    outputs[0] = Value::make_vec4(vec4_from_vec3(context.host->camera.eye, 0.0f));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.camera_basis";
                def.label = "Eye Basis";
                def.category = "Camera";
                def.kind = GraphKind::Shader;
                def.outputs = {
                    { "Forward", PortType::Vec4 },
                    { "Right", PortType::Vec4 },
                    { "Up", PortType::Vec4 },
                    { "Angles", PortType::Vec4 },
                };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext& context, std::vector<Value>& outputs,
                                  std::string& error) {
                    if (!require_outputs(node, outputs, 4, error) || !require_host(node, context, error))
                    {
                        return false;
                    }
                    const Camera& camera = context.host->camera;
                    const Vec3 forward = normalize(camera.forward);
                    const Vec3 right = normalize(cross(camera.up, forward));
                    const Vec3 up = cross(forward, right);
                    outputs[0] = Value::make_vec4(vec4_from_vec3(forward, 0.0f));
                    outputs[1] = Value::make_vec4(vec4_from_vec3(right, 0.0f));
                    outputs[2] = Value::make_vec4(vec4_from_vec3(up, 0.0f));
                    outputs[3] = Value::make_vec4(Vec4(camera.yaw_degrees, camera.pitch_degrees, 0.0f, 0.0f));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.camera_matrices";
                def.label = "Camera Matrices";
                def.category = "Camera";
                def.kind = GraphKind::Shader;
                def.outputs = {
                    { "View", PortType::Matrix },
                    { "Projection", PortType::Matrix },
                    { "View Projection", PortType::Matrix },
                    { "Inverse View Projection", PortType::Matrix },
                };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext& context, std::vector<Value>& outputs,
                                  std::string& error) {
                    if (!require_outputs(node, outputs, 4, error) || !require_host(node, context, error))
                    {
                        return false;
                    }
                    const float aspect = std::max(context.host->aspect, 0.0001f);
                    const Mat4 view = context.host->camera.view();
                    const Mat4 projection = context.host->camera.projection(aspect);
                    const Mat4 view_projection = view * projection;
                    outputs[0] = Value::make_matrix(view);
                    outputs[1] = Value::make_matrix(projection);
                    outputs[2] = Value::make_matrix(view_projection);
                    outputs[3] = Value::make_matrix(inverse(view_projection));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.camera_params";
                def.label = "Camera Params";
                def.category = "Camera";
                def.kind = GraphKind::Shader;
                def.outputs = {
                    { "Camera", PortType::Vec4 },
                    { "Screen", PortType::Vec4 },
                    { "Texel", PortType::Vec4 },
                };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext& context, std::vector<Value>& outputs,
                                  std::string& error) {
                    if (!require_outputs(node, outputs, 3, error) || !require_host(node, context, error))
                    {
                        return false;
                    }
                    const Camera& camera = context.host->camera;
                    const float width = static_cast<float>(std::max(context.host->screen_width, 1));
                    const float height = static_cast<float>(std::max(context.host->screen_height, 1));
                    const float aspect = std::max(context.host->aspect, 0.0001f);
                    outputs[0] = Value::make_vec4(Vec4(camera.near_plane, camera.far_plane, camera.fov_degrees, aspect));
                    outputs[1] = Value::make_vec4(Vec4(width, height, 1.0f / width, 1.0f / height));
                    outputs[2] = Value::make_vec4(Vec4(1.0f / width, 1.0f / height, 0.0f, 0.0f));
                    return true;
                };
                registry.add(std::move(def));
            }
        }
    } // namespace graph_detail
} // namespace psl
