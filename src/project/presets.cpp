#include "presets.h"

namespace psl
{
    Preset make_default_preset(const std::string& pixel, const std::string& vertex)
    {
        Preset preset;
        preset.id = "default";
        preset.label = "Default";
        preset.pixel = pixel;
        preset.vertex = vertex;
        preset.surface = SurfaceType::Object;
        preset.render_state.cull = CullMode::None;
        preset.surface_params.auto_model_translation = false;
        return preset;
    }
} // namespace psl
