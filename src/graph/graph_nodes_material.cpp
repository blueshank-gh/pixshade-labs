#include "graph_nodes_internal.h"
#include "render/shader.h"

#include <string>
#include <utility>

namespace psl
{
    namespace graph_detail
    {
        void register_shader_material(NodeRegistry& registry)
        {
            {
                NodeDef def;
                def.type = "shader.sampler";
                def.label = "Sampler";
                def.category = "Bindings";
                def.kind = GraphKind::Shader;
                def.params = {
                    int_param("index", "Index", 0, 0, 15),
                    enum_param("stage", "Stage", "ps", { "ps", "vs" }),
                    string_param("texture", "Texture", "white"),
                };
                def.inputs = { { "Pass", PortType::Pass } };
                def.outputs = { { "Pass", PortType::Pass } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    int index = param_int(node.params, "index", 0);
                    bool vertex = param_string(node.params, "stage", "ps") == "vs";
                    int limit = vertex ? 4 : 16;
                    if (index < 0 || index >= limit)
                    {
                        error = vertex ? "vertex sampler index is out of range" : "sampler index is out of range";
                        return false;
                    }
                    const std::string texture = param_string(node.params, "texture", "white");
                    if (inputs.empty() || !inputs[0].pass)
                    {
                        outputs[0] = Value::make_pass(nullptr);
                        return true;
                    }
                    if (inputs[0].pass->passes.empty())
                    {
                        error = "sampler node has an empty pass";
                        return false;
                    }
                    if (vertex)
                    {
                        inputs[0].pass->passes.back().vertex_samplers[index] = texture;
                    }
                    else
                    {
                        inputs[0].pass->passes.back().samplers[index] = texture;
                    }
                    outputs[0] = Value::make_pass(inputs[0].pass);
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.render_state";
                def.label = "Render State";
                def.category = "Bindings";
                def.kind = GraphKind::Shader;
                def.params = {
                    enum_param("blend", "Blend", "opaque", { "opaque", "alpha", "additive", "premultiplied" }),
                    enum_param("cull", "Cull", "none", { "none", "back", "front" }),
                    bool_param("depth_test", "Depth test", true),
                    bool_param("depth_write", "Depth write", true),
                    bool_param("wireframe", "Wireframe", false),
                };
                def.inputs = { { "Pass", PortType::Pass } };
                def.outputs = { { "Pass", PortType::Pass } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    auto apply = [&](RenderState& state) {
                        state.blend = blend_from_name(lowercase(param_string(node.params, "blend", "opaque")));
                        state.cull = cull_from_name(lowercase(param_string(node.params, "cull", "none")));
                        state.depth_test = param_bool(node.params, "depth_test", true);
                        state.depth_write = param_bool(node.params, "depth_write", true);
                        state.wireframe = param_bool(node.params, "wireframe", false);
                    };
                    if (inputs.empty() || !inputs[0].pass)
                    {
                        outputs[0] = Value::make_pass(nullptr);
                        return true;
                    }
                    if (inputs[0].pass->passes.empty())
                    {
                        error = "render state node has an empty pass";
                        return false;
                    }
                    apply(inputs[0].pass->passes.back().state);
                    outputs[0] = Value::make_pass(inputs[0].pass);
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.pass";
                def.label = "Pass Chain";
                def.category = "Output";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Pass", PortType::Pass }, { "Previous", PortType::Pass } };
                def.outputs = { { "Pass", PortType::Pass } };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext&, std::vector<Value>& outputs, std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    if (inputs.empty() || !inputs[0].pass)
                    {
                        error = "pass chain needs a Pass input";
                        return false;
                    }
                    if (inputs[0].pass->passes.empty())
                    {
                        error = "pass chain has an empty pass";
                        return false;
                    }

                    std::shared_ptr<MaterialPassList> list;
                    if (inputs.size() > 1 && inputs[1].pass)
                    {
                        list = std::make_shared<MaterialPassList>(*inputs[1].pass);
                    }
                    else
                    {
                        list = std::make_shared<MaterialPassList>();
                    }
                    for (const MaterialPass& pass : inputs[0].pass->passes)
                    {
                        list->passes.push_back(pass);
                    }
                    outputs[0] = Value::make_pass(std::move(list));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.program";
                def.label = "Shader Program";
                def.category = "Output";
                def.kind = GraphKind::Shader;
                def.params = {
                    string_param("name", "Name", "Main"),
                    string_param("pixel", "Pixel shader", ""),
                    string_param("vertex", "Vertex shader", ""),
                };
                def.outputs = { { "Pass", PortType::Pass } };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext& context, std::vector<Value>& outputs,
                                  std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    std::string pixel = param_string(node.params, "pixel");
                    std::string vertex = param_string(node.params, "vertex");
                    if (pixel.empty())
                    {
                        error = "program node has no pixel shader";
                        return false;
                    }
                    if (context.host && context.host->shaders)
                    {
                        if (!context.host->shaders->find(pixel))
                        {
                            error = "pixel shader is not in the project: " + pixel;
                            return false;
                        }
                        if (!vertex.empty() && !context.host->shaders->find(vertex))
                        {
                            error = "vertex shader is not in the project: " + vertex;
                            return false;
                        }
                    }

                    auto list = std::make_shared<MaterialPassList>();
                    MaterialPass pass;
                    pass.name = param_string(node.params, "name", "Main");
                    pass.pixel = pixel;
                    pass.vertex = vertex;
                    pass.state = context.host ? context.host->render_state : RenderState{};
                    pass.valid = true;
                    list->passes.push_back(std::move(pass));
                    outputs[0] = Value::make_pass(std::move(list));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.mesh_program";
                def.label = "Mesh Program";
                def.category = "Output";
                def.kind = GraphKind::Shader;
                def.params = {
                    enum_param("mode", "Mode", "unlit", { "lit", "unlit", "normal", "uv" }),
                    bool_param("vertex_color", "Vertex color", true),
                    color_param("base_color", "Base color", Vec3(1.0f, 1.0f, 1.0f)),
                    float_param("sun_strength", "Sun strength", 1.0, 0.0, 4.0, 0.01),
                    float_param("ambient_strength", "Ambient strength", 1.0, 0.0, 4.0, 0.01),
                    bool_param("two_sided", "Two sided", true),
                };
                def.outputs = { { "Pass", PortType::Pass } };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext& context, std::vector<Value>& outputs,
                                  std::string& error) {
                    if (!require_outputs(node, outputs, 1, error))
                    {
                        return false;
                    }
                    auto list = std::make_shared<MaterialPassList>();
                    MaterialPass pass;
                    pass.name = "Mesh";
                    pass.builtin_mesh = true;
                    const std::string mode = lowercase(param_string(node.params, "mode", "unlit"));
                    if (mode == "unlit")
                    {
                        pass.mesh_program.mode = MeshProgramMode::Unlit;
                    }
                    else if (mode == "normal")
                    {
                        pass.mesh_program.mode = MeshProgramMode::Normal;
                    }
                    else if (mode == "uv")
                    {
                        pass.mesh_program.mode = MeshProgramMode::Uv;
                    }
                    else
                    {
                        pass.mesh_program.mode = MeshProgramMode::Lit;
                    }
                    pass.mesh_program.vertex_color = param_bool(node.params, "vertex_color", true);
                    const Vec4 base = param_vec4(node.params, "base_color", Vec4(1.0f, 1.0f, 1.0f, 1.0f));
                    pass.mesh_program.base_color = { base.x, base.y, base.z };
                    pass.mesh_program.sun_strength = param_float(node.params, "sun_strength", 1.0f);
                    pass.mesh_program.ambient_strength = param_float(node.params, "ambient_strength", 1.0f);
                    pass.mesh_program.two_sided = param_bool(node.params, "two_sided", true);
                    pass.state = context.host ? context.host->render_state : RenderState{};
                    pass.valid = true;
                    list->passes.push_back(std::move(pass));
                    outputs[0] = Value::make_pass(std::move(list));
                    return true;
                };
                registry.add(std::move(def));
            }
            {
                NodeDef def;
                def.type = "shader.material_output";
                def.label = "Material Output";
                def.category = "Output";
                def.kind = GraphKind::Shader;
                def.inputs = { { "Pass", PortType::Pass } };
                def.evaluate = [](const Node&, const std::vector<Value>& inputs, EvalContext& context, std::vector<Value>&, std::string& error) {
                    if (!context.material)
                    {
                        error = "material output requires a material context";
                        return false;
                    }
                    if (inputs.empty() || !inputs[0].pass)
                    {
                        error = "material output needs a Pass input";
                        return false;
                    }
                    if (inputs[0].pass->passes.empty())
                    {
                        error = "material output has an empty pass list";
                        return false;
                    }
                    context.material->passes = inputs[0].pass->passes;
                    context.material->valid = true;
                    return true;
                };
                registry.add(std::move(def));
            }
        }
    } // namespace graph_detail
} // namespace psl
