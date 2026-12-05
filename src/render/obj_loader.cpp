#include "obj_loader.h"

#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

namespace psl
{
    namespace
    {
        struct ObjIndex
        {
            int position = -1;
            int uv = -1;
            int normal = -1;
            bool has_uv = false;
            bool has_normal = false;
        };

        bool parse_float_token(const std::string& token, float& value)
        {
            if (token.empty())
            {
                return false;
            }
            errno = 0;
            char* end = nullptr;
            const float parsed = std::strtof(token.c_str(), &end);
            if (end == token.c_str() || *end != '\0' || errno == ERANGE || !std::isfinite(parsed))
            {
                return false;
            }
            value = parsed;
            return true;
        }

        bool parse_int_token(const std::string& token, int& value)
        {
            if (token.empty())
            {
                return false;
            }
            errno = 0;
            char* end = nullptr;
            const long parsed = std::strtol(token.c_str(), &end, 10);
            if (end == token.c_str() || *end != '\0' || errno == ERANGE || parsed < INT_MIN || parsed > INT_MAX)
            {
                return false;
            }
            value = static_cast<int>(parsed);
            return true;
        }

        bool resolve_index(int index, std::size_t count, int& resolved)
        {
            if (index == 0)
            {
                return false;
            }
            if (index > 0)
            {
                if (static_cast<std::size_t>(index) > count)
                {
                    return false;
                }
                resolved = index - 1;
                return true;
            }
            const long long target = static_cast<long long>(count) + static_cast<long long>(index);
            if (target < 0 || target >= static_cast<long long>(count))
            {
                return false;
            }
            resolved = static_cast<int>(target);
            return true;
        }

        bool parse_face_vertex(const std::string& token, ObjIndex& out)
        {
            std::vector<std::string> parts;
            std::size_t start = 0;
            while (true)
            {
                const std::size_t slash = token.find('/', start);
                if (slash == std::string::npos)
                {
                    parts.push_back(token.substr(start));
                    break;
                }
                parts.push_back(token.substr(start, slash - start));
                start = slash + 1;
            }

            if (parts.empty() || parts.size() > 3 || parts[0].empty())
            {
                return false;
            }
            if (!parse_int_token(parts[0], out.position))
            {
                return false;
            }
            if (parts.size() >= 2 && !parts[1].empty())
            {
                if (!parse_int_token(parts[1], out.uv))
                {
                    return false;
                }
                out.has_uv = true;
            }
            if (parts.size() == 3 && !parts[2].empty())
            {
                if (!parse_int_token(parts[2], out.normal))
                {
                    return false;
                }
                out.has_normal = true;
            }
            return true;
        }

        std::string line_error(int line_number, const std::string& message)
        {
            return "OBJ line " + std::to_string(line_number) + ": " + message;
        }

        bool parse_obj_text(const std::string& text, Mesh& mesh, std::string& error)
        {
            mesh.clear();

            std::vector<Vec3> positions;
            std::vector<Vec2> uvs;
            std::vector<Vec3> normals;
            std::map<std::tuple<int, int, int>, uint32_t> vertex_map;
            std::vector<Vec3> accumulated_normals;
            std::vector<uint8_t> missing_normals;

            std::istringstream input(text);
            std::string line;
            int line_number = 0;
            bool saw_face = false;
            bool saw_triangle = false;

            while (std::getline(input, line))
            {
                ++line_number;
                if (!line.empty() && line.back() == '\r')
                {
                    line.pop_back();
                }
                if (line_number == 1 && line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF && static_cast<unsigned char>(line[1]) == 0xBB
                    && static_cast<unsigned char>(line[2]) == 0xBF)
                {
                    line.erase(0, 3);
                }

                const std::size_t comment = line.find('#');
                if (comment != std::string::npos)
                {
                    line.erase(comment);
                }

                std::istringstream line_stream(line);
                std::string keyword;
                if (!(line_stream >> keyword))
                {
                    continue;
                }

                std::vector<std::string> args;
                std::string token;
                while (line_stream >> token)
                {
                    args.push_back(token);
                }

                if (keyword == "v")
                {
                    if (args.size() < 3)
                    {
                        error = line_error(line_number, "vertex requires 3 coordinates");
                        return false;
                    }
                    Vec3 position;
                    if (!parse_float_token(args[0], position.x) || !parse_float_token(args[1], position.y) || !parse_float_token(args[2], position.z))
                    {
                        error = line_error(line_number, "vertex has an invalid coordinate");
                        return false;
                    }
                    positions.push_back(position);
                }
                else if (keyword == "vt")
                {
                    if (args.empty())
                    {
                        error = line_error(line_number, "texture coordinate requires at least 1 value");
                        return false;
                    }
                    Vec2 uv;
                    if (!parse_float_token(args[0], uv.x))
                    {
                        error = line_error(line_number, "texture coordinate has an invalid u value");
                        return false;
                    }
                    if (args.size() >= 2 && !parse_float_token(args[1], uv.y))
                    {
                        error = line_error(line_number, "texture coordinate has an invalid v value");
                        return false;
                    }
                    uvs.push_back(uv);
                }
                else if (keyword == "vn")
                {
                    if (args.size() < 3)
                    {
                        error = line_error(line_number, "normal requires 3 coordinates");
                        return false;
                    }
                    Vec3 normal;
                    if (!parse_float_token(args[0], normal.x) || !parse_float_token(args[1], normal.y) || !parse_float_token(args[2], normal.z))
                    {
                        error = line_error(line_number, "normal has an invalid coordinate");
                        return false;
                    }
                    normals.push_back(normal);
                }
                else if (keyword == "f")
                {
                    if (args.size() < 3)
                    {
                        error = line_error(line_number, "face requires at least 3 vertices");
                        return false;
                    }

                    std::vector<uint32_t> face_indices;
                    face_indices.reserve(args.size());
                    for (const std::string& argument : args)
                    {
                        ObjIndex reference;
                        if (!parse_face_vertex(argument, reference))
                        {
                            error = line_error(line_number, "invalid face vertex '" + argument + "'");
                            return false;
                        }

                        int position_index = 0;
                        if (!resolve_index(reference.position, positions.size(), position_index))
                        {
                            error = line_error(line_number, "face position index is out of range");
                            return false;
                        }

                        int uv_index = -1;
                        if (reference.has_uv && !resolve_index(reference.uv, uvs.size(), uv_index))
                        {
                            error = line_error(line_number, "face texture index is out of range");
                            return false;
                        }

                        int normal_index = -1;
                        if (reference.has_normal && !resolve_index(reference.normal, normals.size(), normal_index))
                        {
                            error = line_error(line_number, "face normal index is out of range");
                            return false;
                        }

                        const std::tuple<int, int, int> key(position_index, uv_index, normal_index);
                        auto found = vertex_map.find(key);
                        if (found == vertex_map.end())
                        {
                            MeshVertex vertex;
                            vertex.position = positions[position_index];
                            vertex.uv = uv_index >= 0 ? uvs[static_cast<std::size_t>(uv_index)] : Vec2(0.0f, 0.0f);
                            vertex.color = 0xFFFFFFFFu;
                            if (normal_index >= 0)
                            {
                                vertex.normal = normalize(normals[static_cast<std::size_t>(normal_index)]);
                            }
                            else
                            {
                                vertex.normal = Vec3(0.0f, 0.0f, 0.0f);
                            }
                            const uint32_t index = static_cast<uint32_t>(mesh.vertices.size());
                            mesh.vertices.push_back(vertex);
                            accumulated_normals.push_back(Vec3(0.0f, 0.0f, 0.0f));
                            missing_normals.push_back(static_cast<uint8_t>(normal_index < 0 ? 1 : 0));
                            vertex_map.emplace(key, index);
                            face_indices.push_back(index);
                        }
                        else
                        {
                            face_indices.push_back(found->second);
                        }
                    }

                    for (std::size_t corner = 1; corner + 1 < face_indices.size(); ++corner)
                    {
                        const uint32_t i0 = face_indices[0];
                        const uint32_t i1 = face_indices[corner];
                        const uint32_t i2 = face_indices[corner + 1];
                        const Vec3& p0 = mesh.vertices[i0].position;
                        const Vec3& p1 = mesh.vertices[i1].position;
                        const Vec3& p2 = mesh.vertices[i2].position;
                        const Vec3 face_normal = cross(p1 - p0, p2 - p0);
                        if (length(face_normal) < 1.0e-12f)
                        {
                            continue;
                        }
                        mesh.indices.push_back(i0);
                        mesh.indices.push_back(i1);
                        mesh.indices.push_back(i2);
                        saw_triangle = true;
                        if (missing_normals[i0] != 0)
                        {
                            accumulated_normals[i0] += face_normal;
                        }
                        if (missing_normals[i1] != 0)
                        {
                            accumulated_normals[i1] += face_normal;
                        }
                        if (missing_normals[i2] != 0)
                        {
                            accumulated_normals[i2] += face_normal;
                        }
                    }
                    saw_face = true;
                }
            }

            if (positions.empty())
            {
                error = "OBJ file contains no vertices";
                return false;
            }
            if (!saw_face)
            {
                error = "OBJ file contains no faces";
                return false;
            }
            if (!saw_triangle)
            {
                error = "OBJ file contains no non-degenerate triangles";
                return false;
            }

            for (std::size_t index = 0; index < mesh.vertices.size(); ++index)
            {
                if (missing_normals[index] != 0)
                {
                    mesh.vertices[index].normal = normalize(accumulated_normals[index]);
                }
            }

            return true;
        }
    } // namespace

    bool load_obj_mesh(const std::string& path, Mesh& mesh, std::string& error)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            error = "could not open OBJ file " + path;
            return false;
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        if (!file.good() && !file.eof())
        {
            error = "could not read OBJ file " + path;
            return false;
        }
        return parse_obj_mesh(buffer.str(), mesh, error);
    }

    bool parse_obj_mesh(const std::string& text, Mesh& mesh, std::string& error)
    {
        return parse_obj_text(text, mesh, error);
    }
} // namespace psl
