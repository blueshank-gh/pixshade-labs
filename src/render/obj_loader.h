#pragma once

#include "surfaces.h"

#include <string>

namespace psl
{
    bool load_obj_mesh(const std::string& path, Mesh& mesh, std::string& error);
    bool parse_obj_mesh(const std::string& text, Mesh& mesh, std::string& error);
} // namespace psl
