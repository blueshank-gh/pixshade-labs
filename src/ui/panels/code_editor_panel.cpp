#include "panels.h"

namespace psl
{
    void draw_code_editor_panel(PanelContext& context)
    {
        context.app.draw_lua_editor();
    }
} // namespace psl