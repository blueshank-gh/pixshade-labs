#include "graph_nodes_internal.h"

namespace psl
{
    void register_builtin_nodes(NodeRegistry& registry)
    {
        graph_detail::register_shader_math(registry);
        graph_detail::register_shader_math_extended(registry);
        graph_detail::register_shader_material(registry);
        graph_detail::register_shader_lua(registry);
        graph_detail::register_scene_nodes(registry);
    }
} // namespace psl
