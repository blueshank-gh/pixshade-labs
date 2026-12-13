#include "graph_nodes_internal.h"

#include <utility>

namespace psl
{
    namespace graph_detail
    {
        void register_shader_inputs(NodeRegistry& registry)
        {
            {
                NodeDef def;
                def.type = "shader.time";
                def.label = "Time";
                def.category = "Inputs";
                def.kind = GraphKind::Shader;
                def.outputs = { { "Time", PortType::Float }, { "Delta", PortType::Float }, { "Frame", PortType::Int } };
                def.evaluate = [](const Node& node, const std::vector<Value>&, EvalContext& context, std::vector<Value>& outputs,
                                  std::string& error) {
                    if (!require_outputs(node, outputs, 3, error))
                    {
                        return false;
                    }
                    if (!context.host)
                    {
                        error = "time node requires a host frame";
                        return false;
                    }
                    outputs[0] = Value::make_float(static_cast<float>(context.host->time));
                    outputs[1] = Value::make_float(static_cast<float>(context.host->delta));
                    outputs[2] = Value::make_int(static_cast<int>(context.host->frame));
                    return true;
                };
                registry.add(std::move(def));
            }
        }
    } // namespace graph_detail
} // namespace psl
