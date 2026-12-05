#pragma once

#include "project/project.h"
#include "render/shader.h"

#include <string>

namespace psl
{
    struct AppOptions;

    int run_verification(const AppOptions& options, Project& project, ShaderLibrary& library, const std::string& label, bool list_only);
} // namespace psl
