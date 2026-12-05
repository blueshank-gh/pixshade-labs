#include "data/util.h"
#include "graph_nodes_internal.h"
#include "script/script_engine.h"

#include <string>
#include <utility>

namespace psl
{
    namespace graph_detail
    {
        void register_shader_lua(NodeRegistry& registry)
        {
            {
                NodeDef def;
                def.type = "shader.lua";
                def.label = "Lua Script";
                def.category = "Script";
                def.kind = GraphKind::Shader;
                def.params = {
                    script_param("script", "Script", ""),
                };
                def.inputs = {
                    { "A", PortType::Float },
                    { "B", PortType::Float },
                    { "C", PortType::Float },
                    { "D", PortType::Float },
                };
                def.outputs = {
                    { "Value", PortType::Vec4 }, { "X", PortType::Float }, { "Y", PortType::Float },
                    { "Z", PortType::Float },    { "W", PortType::Float },
                };
                def.evaluate = [](const Node& node, const std::vector<Value>& inputs, EvalContext& context, std::vector<Value>& outputs,
                                  std::string& error) {
                    if (!require_inputs(node, inputs, 4, error) || !require_outputs(node, outputs, 5, error))
                    {
                        return false;
                    }
                    if (!context.scripts)
                    {
                        error = "Lua node requires a script engine";
                        return false;
                    }
                    if (!context.host)
                    {
                        error = "Lua node requires a host frame";
                        return false;
                    }
                    std::string path = param_string(node.params, "script");
                    if (path.empty())
                    {
                        error = "Lua node has no script";
                        return false;
                    }
                    if (!path.empty() && path[0] != '/' && path[0] != '\\' && (path.size() < 2 || path[1] != ':'))
                    {
                        path = path_join(context.project_root, path);
                    }
                    ScriptContext script_context;
                    script_context.time = context.host->time;
                    script_context.delta = context.host->delta;
                    script_context.frame = context.host->frame;
                    script_context.eye = context.host->camera.eye;
                    for (int index = 0; index < 4; ++index)
                    {
                        script_context.inputs[index] = float_value(inputs[index]);
                    }
                    Vec4 value;
                    if (!context.scripts->evaluate_file(path, script_context, value, error))
                    {
                        return false;
                    }
                    outputs[0] = Value::make_vec4(value);
                    outputs[1] = Value::make_float(value.x);
                    outputs[2] = Value::make_float(value.y);
                    outputs[3] = Value::make_float(value.z);
                    outputs[4] = Value::make_float(value.w);
                    return true;
                };
                registry.add(std::move(def));
            }
        }
    } // namespace graph_detail
} // namespace psl
