#include "render/bsp_map.h"

#include "data/util.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

// BSP loading and mesh construction adapted from NikNaks (https://github.com/Nak2/NikNaks).
namespace psl
{
    namespace
    {
        constexpr int kLumpPlanes = 1;
        constexpr int kLumpTexData = 2;
        constexpr int kLumpVertices = 3;
        constexpr int kLumpTexInfo = 6;
        constexpr int kLumpFaces = 7;
        constexpr int kLumpLighting = 8;
        constexpr int kLumpEdges = 12;
        constexpr int kLumpSurfEdges = 13;
        constexpr int kLumpModels = 14;
        constexpr int kLumpDispInfo = 26;
        constexpr int kLumpDispVerts = 33;
        constexpr int kLumpCount = 64;
        constexpr std::size_t kLumpHeaderSize = 16;
        constexpr std::size_t kHeaderSize = 8 + kLumpCount * kLumpHeaderSize + 4;
        constexpr std::size_t kPlaneSize = 20;
        constexpr std::size_t kTexDataSize = 32;
        constexpr std::size_t kVertexSize = 12;
        constexpr std::size_t kTexInfoSize = 72;
        constexpr std::size_t kFaceSize = 56;
        constexpr std::size_t kEdgeSize = 4;
        constexpr std::size_t kSurfEdgeSize = 4;
        constexpr std::size_t kModelSize = 48;
        constexpr std::size_t kDispInfoSize = 176;
        constexpr std::size_t kDispVertSize = 20;
        constexpr int kSurfSky2D = 0x0002;
        constexpr int kSurfSky = 0x0004;
        constexpr int kSurfWarp = 0x0008;
        constexpr int kSurfNodraw = 0x0080;
        constexpr int kSurfHint = 0x0100;
        constexpr int kSurfSkip = 0x0200;

        struct Lump
        {
            std::int32_t offset = 0;
            std::int32_t length = 0;
        };

        struct LumpView
        {
            const std::uint8_t* data = nullptr;
            std::size_t size = 0;
        };

        struct Plane
        {
            Vec3 normal;
            float distance = 0.0f;
        };

        struct Vertex
        {
            Vec3 position;
        };

        struct Edge
        {
            std::uint16_t first = 0;
            std::uint16_t second = 0;
        };

        struct Face
        {
            std::uint16_t plane = 0;
            std::uint8_t side = 0;
            std::int32_t first_edge = 0;
            std::int16_t edge_count = 0;
            std::int16_t texinfo = 0;
            std::int16_t dispinfo = 0;
            std::array<std::uint8_t, 4> styles{};
            std::int32_t light_offset = 0;
            std::array<std::int32_t, 2> lightmap_mins{};
            std::array<std::int32_t, 2> lightmap_size{};
        };

        struct TexInfo
        {
            std::array<std::array<float, 4>, 2> texture_vectors{};
            std::array<std::array<float, 4>, 2> lightmap_vectors{};
            std::int32_t flags = 0;
            std::int32_t texdata = 0;
        };

        struct TexData
        {
            std::int32_t width = 0;
            std::int32_t height = 0;
            std::int32_t view_width = 0;
            std::int32_t view_height = 0;
        };

        struct Model
        {
            Vec3 mins;
            Vec3 maxs;
            Vec3 origin;
            std::int32_t head_node = 0;
            std::int32_t first_face = 0;
            std::int32_t face_count = 0;
        };

        struct DispInfo
        {
            Vec3 start_position;
            std::int32_t vert_start = 0;
            std::int32_t tri_start = 0;
            std::int32_t power = 0;
            std::uint16_t map_face = 0;
        };

        struct DispVert
        {
            Vec3 vector;
            float distance = 0.0f;
            float alpha = 0.0f;
        };

        struct FacePoint
        {
            Vec3 position;
            Vec2 uv;
        };

        struct Reader
        {
            const std::uint8_t* data = nullptr;
            std::size_t size = 0;
            std::size_t position = 0;

            bool read_u8(std::uint8_t& value)
            {
                if (position >= size)
                {
                    return false;
                }
                value = data[position++];
                return true;
            }

            bool read_u16(std::uint16_t& value)
            {
                if (position + sizeof(std::uint16_t) > size)
                {
                    return false;
                }
                std::memcpy(&value, data + position, sizeof(value));
                position += sizeof(value);
                return true;
            }

            bool read_i16(std::int16_t& value)
            {
                if (position + sizeof(std::int16_t) > size)
                {
                    return false;
                }
                std::memcpy(&value, data + position, sizeof(value));
                position += sizeof(value);
                return true;
            }

            bool read_i32(std::int32_t& value)
            {
                if (position + sizeof(std::int32_t) > size)
                {
                    return false;
                }
                std::memcpy(&value, data + position, sizeof(value));
                position += sizeof(value);
                return true;
            }

            bool read_f32(float& value)
            {
                if (position + sizeof(float) > size)
                {
                    return false;
                }
                std::memcpy(&value, data + position, sizeof(value));
                position += sizeof(value);
                return std::isfinite(value);
            }

            bool skip(std::size_t count)
            {
                if (position > size || count > size - position)
                {
                    return false;
                }
                position += count;
                return true;
            }
        };

        template<typename T> T read_value(const std::uint8_t* data)
        {
            T value{};
            std::memcpy(&value, data, sizeof(T));
            return value;
        }

        Vec2 lerp_vec2(const Vec2& a, const Vec2& b, float t)
        {
            return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t };
        }

        std::uint32_t light_color_linear(float red, float green, float blue)
        {
            auto channel = [](float linear) {
                const float corrected = 0.5f * std::pow(std::max(linear, 0.0f), 1.0f / 2.2f);
                return std::clamp(corrected, 0.0f, 1.0f);
            };
            return pack_color(channel(red), channel(green), channel(blue), 1.0f);
        }

        class BspFile
        {
        public:
            bool load(const std::string& path, std::string& error);
            Mesh build_mesh(const BspMapOptions& options, std::string& error);

            const BspMapInfo& info() const
            {
                return info_;
            }

        private:
            bool parse_lumps(std::string& error);
            bool get_lump(int index, LumpView& view, std::string& error) const;
            bool make_reader(int index, std::size_t record_size, Reader& reader, std::size_t& count, std::string& error) const;
            bool face_visible(const Face& face, const BspMapOptions& options) const;
            bool face_points(const Face& face, std::vector<FacePoint>& points) const;
            bool append_flat_face(const Face& face, Mesh& mesh) const;
            bool append_displacement_face(const Face& face, Mesh& mesh) const;
            std::uint32_t face_color(const Face& face) const;
            Vec2 face_uv(const Face& face, const Vec3& position) const;
            void update_bounds(const Mesh& mesh);

            std::vector<std::uint8_t> bytes_;
            std::array<Lump, kLumpCount> lumps_{};
            std::vector<Plane> planes_;
            std::vector<Vertex> vertices_;
            std::vector<Edge> edges_;
            std::vector<std::int32_t> surf_edges_;
            std::vector<Face> faces_;
            std::vector<TexInfo> texinfos_;
            std::vector<TexData> texdatas_;
            std::vector<Model> models_;
            std::vector<DispInfo> dispinfos_;
            std::vector<DispVert> dispverts_;
            const std::uint8_t* lighting_ = nullptr;
            std::size_t lighting_size_ = 0;
            std::size_t world_face_begin_ = 0;
            std::size_t world_face_end_ = 0;
            BspMapInfo info_;
        };

        bool BspFile::get_lump(int index, LumpView& view, std::string& error) const
        {
            view = {};
            if (index < 0 || index >= kLumpCount)
            {
                error = "BSP lump index is out of range";
                return false;
            }
            const Lump& lump = lumps_[static_cast<std::size_t>(index)];
            if (lump.length == 0)
            {
                return true;
            }
            if (lump.offset < 0 || lump.length < 0)
            {
                error = "BSP lump " + std::to_string(index) + " has an invalid header";
                return false;
            }
            const std::size_t offset = static_cast<std::size_t>(lump.offset);
            const std::size_t length = static_cast<std::size_t>(lump.length);
            if (offset > bytes_.size() || length > bytes_.size() - offset)
            {
                error = "BSP lump " + std::to_string(index) + " is outside the file";
                return false;
            }
            view.data = bytes_.data() + offset;
            view.size = length;
            return true;
        }

        bool BspFile::make_reader(int index, std::size_t record_size, Reader& reader, std::size_t& count, std::string& error) const
        {
            LumpView view;
            if (!get_lump(index, view, error))
            {
                return false;
            }
            reader = {};
            reader.data = view.data;
            reader.size = view.size;
            count = record_size > 0 ? view.size / record_size : 0;
            return true;
        }

        bool BspFile::load(const std::string& path, std::string& error)
        {
            std::vector<std::uint8_t> bytes;
            if (!read_binary_file(path, bytes, error))
            {
                return false;
            }
            if (bytes.size() < kHeaderSize)
            {
                error = "BSP file is too small";
                return false;
            }
            if (std::memcmp(bytes.data(), "VBSP", 4) != 0)
            {
                error = "file is not a Source BSP";
                return false;
            }

            const std::int32_t version = read_value<std::int32_t>(bytes.data() + 4);
            if (version != 20 && version != 21)
            {
                error = "unsupported BSP version " + std::to_string(version);
                return false;
            }

            bytes_ = std::move(bytes);
            lumps_.fill(Lump{});
            for (std::size_t index = 0; index < static_cast<std::size_t>(kLumpCount); ++index)
            {
                const std::uint8_t* header = bytes_.data() + 8 + index * kLumpHeaderSize;
                lumps_[index].offset = read_value<std::int32_t>(header);
                lumps_[index].length = read_value<std::int32_t>(header + 4);
            }

            if (!parse_lumps(error))
            {
                return false;
            }

            info_.name = file_stem(path);
            return true;
        }

        bool BspFile::parse_lumps(std::string& error)
        {
            Reader reader;
            std::size_t count = 0;

            if (!make_reader(kLumpPlanes, kPlaneSize, reader, count, error))
            {
                return false;
            }
            planes_.resize(count);
            for (Plane& plane : planes_)
            {
                Vec3 normal;
                float distance = 0.0f;
                if (!reader.read_f32(normal.x) || !reader.read_f32(normal.y) || !reader.read_f32(normal.z) || !reader.read_f32(distance))
                {
                    error = "BSP plane lump is truncated";
                    return false;
                }
                plane.normal = normalize(normal);
                plane.distance = distance;
                if (!reader.skip(4))
                {
                    error = "BSP plane lump is truncated";
                    return false;
                }
            }

            if (!make_reader(kLumpVertices, kVertexSize, reader, count, error))
            {
                return false;
            }
            vertices_.resize(count);
            for (Vertex& vertex : vertices_)
            {
                if (!reader.read_f32(vertex.position.x) || !reader.read_f32(vertex.position.y) || !reader.read_f32(vertex.position.z))
                {
                    error = "BSP vertex lump is truncated";
                    return false;
                }
            }

            if (!make_reader(kLumpEdges, kEdgeSize, reader, count, error))
            {
                return false;
            }
            edges_.resize(count);
            for (Edge& edge : edges_)
            {
                if (!reader.read_u16(edge.first) || !reader.read_u16(edge.second))
                {
                    error = "BSP edge lump is truncated";
                    return false;
                }
            }

            if (!make_reader(kLumpSurfEdges, kSurfEdgeSize, reader, count, error))
            {
                return false;
            }
            surf_edges_.resize(count);
            for (std::int32_t& surf_edge : surf_edges_)
            {
                if (!reader.read_i32(surf_edge))
                {
                    error = "BSP surfedge lump is truncated";
                    return false;
                }
            }

            if (!make_reader(kLumpFaces, kFaceSize, reader, count, error))
            {
                return false;
            }
            faces_.resize(count);
            for (Face& face : faces_)
            {
                if (!reader.read_u16(face.plane) || !reader.read_u8(face.side) || !reader.skip(1) || !reader.read_i32(face.first_edge)
                    || !reader.read_i16(face.edge_count) || !reader.read_i16(face.texinfo) || !reader.read_i16(face.dispinfo))
                {
                    error = "BSP face lump is truncated";
                    return false;
                }
                if (!reader.skip(2))
                {
                    error = "BSP face lump is truncated";
                    return false;
                }
                for (std::uint8_t& style : face.styles)
                {
                    if (!reader.read_u8(style))
                    {
                        error = "BSP face lump is truncated";
                        return false;
                    }
                }
                if (!reader.read_i32(face.light_offset) || !reader.skip(4))
                {
                    error = "BSP face lump is truncated";
                    return false;
                }
                if (!reader.read_i32(face.lightmap_mins[0]) || !reader.read_i32(face.lightmap_mins[1]) || !reader.read_i32(face.lightmap_size[0])
                    || !reader.read_i32(face.lightmap_size[1]))
                {
                    error = "BSP face lump is truncated";
                    return false;
                }
                if (!reader.skip(12))
                {
                    error = "BSP face lump is truncated";
                    return false;
                }
            }

            if (!make_reader(kLumpTexInfo, kTexInfoSize, reader, count, error))
            {
                return false;
            }
            texinfos_.resize(count);
            for (TexInfo& texinfo : texinfos_)
            {
                for (std::array<float, 4>& vector : texinfo.texture_vectors)
                {
                    for (float& component : vector)
                    {
                        if (!reader.read_f32(component))
                        {
                            error = "BSP texinfo lump is truncated";
                            return false;
                        }
                    }
                }
                for (std::array<float, 4>& vector : texinfo.lightmap_vectors)
                {
                    for (float& component : vector)
                    {
                        if (!reader.read_f32(component))
                        {
                            error = "BSP texinfo lump is truncated";
                            return false;
                        }
                    }
                }
                if (!reader.read_i32(texinfo.flags) || !reader.read_i32(texinfo.texdata))
                {
                    error = "BSP texinfo lump is truncated";
                    return false;
                }
            }

            if (!make_reader(kLumpTexData, kTexDataSize, reader, count, error))
            {
                return false;
            }
            texdatas_.resize(count);
            for (TexData& texdata : texdatas_)
            {
                if (!reader.skip(16))
                {
                    error = "BSP texdata lump is truncated";
                    return false;
                }
                if (!reader.read_i32(texdata.width) || !reader.read_i32(texdata.height) || !reader.read_i32(texdata.view_width)
                    || !reader.read_i32(texdata.view_height))
                {
                    error = "BSP texdata lump is truncated";
                    return false;
                }
            }

            if (!make_reader(kLumpModels, kModelSize, reader, count, error))
            {
                return false;
            }
            models_.resize(count);
            for (Model& model : models_)
            {
                if (!reader.read_f32(model.mins.x) || !reader.read_f32(model.mins.y) || !reader.read_f32(model.mins.z)
                    || !reader.read_f32(model.maxs.x) || !reader.read_f32(model.maxs.y) || !reader.read_f32(model.maxs.z)
                    || !reader.read_f32(model.origin.x) || !reader.read_f32(model.origin.y) || !reader.read_f32(model.origin.z)
                    || !reader.read_i32(model.head_node) || !reader.read_i32(model.first_face) || !reader.read_i32(model.face_count))
                {
                    error = "BSP model lump is truncated";
                    return false;
                }
            }

            if (!make_reader(kLumpDispInfo, kDispInfoSize, reader, count, error))
            {
                return false;
            }
            dispinfos_.resize(count);
            for (DispInfo& info : dispinfos_)
            {
                if (!reader.read_f32(info.start_position.x) || !reader.read_f32(info.start_position.y) || !reader.read_f32(info.start_position.z)
                    || !reader.read_i32(info.vert_start) || !reader.read_i32(info.tri_start) || !reader.read_i32(info.power))
                {
                    error = "BSP displacement info lump is truncated";
                    return false;
                }
                if (!reader.skip(12) || !reader.read_u16(info.map_face) || !reader.skip(2))
                {
                    error = "BSP displacement info lump is truncated";
                    return false;
                }
                if (!reader.skip(8) || !reader.skip(88) || !reader.skip(40))
                {
                    error = "BSP displacement info lump is truncated";
                    return false;
                }
            }

            if (!make_reader(kLumpDispVerts, kDispVertSize, reader, count, error))
            {
                return false;
            }
            dispverts_.resize(count);
            for (DispVert& vertex : dispverts_)
            {
                if (!reader.read_f32(vertex.vector.x) || !reader.read_f32(vertex.vector.y) || !reader.read_f32(vertex.vector.z)
                    || !reader.read_f32(vertex.distance) || !reader.read_f32(vertex.alpha))
                {
                    error = "BSP displacement vertex lump is truncated";
                    return false;
                }
            }

            LumpView lighting;
            if (!get_lump(kLumpLighting, lighting, error))
            {
                return false;
            }
            lighting_ = lighting.data;
            lighting_size_ = lighting.size;

            world_face_begin_ = 0;
            world_face_end_ = faces_.size();
            if (!models_.empty())
            {
                const Model& world = models_.front();
                if (world.face_count > 0 && world.first_face >= 0)
                {
                    const std::size_t begin = static_cast<std::size_t>(world.first_face);
                    const std::size_t requested = static_cast<std::size_t>(world.face_count);
                    if (begin < faces_.size())
                    {
                        world_face_begin_ = begin;
                        world_face_end_ = std::min(faces_.size(), begin + requested);
                    }
                }
            }
            return true;
        }

        bool BspFile::face_visible(const Face& face, const BspMapOptions& options) const
        {
            if (face.texinfo < 0 || static_cast<std::size_t>(face.texinfo) >= texinfos_.size())
            {
                return false;
            }
            const TexInfo& texinfo = texinfos_[static_cast<std::size_t>(face.texinfo)];
            const int flags = texinfo.flags;
            if ((flags & kSurfNodraw) != 0 || (flags & kSurfSkip) != 0 || (flags & kSurfHint) != 0)
            {
                return false;
            }
            if (!options.include_sky && (flags & (kSurfSky | kSurfSky2D)) != 0)
            {
                return false;
            }
            if (!options.include_water && (flags & kSurfWarp) != 0)
            {
                return false;
            }
            return true;
        }

        Vec2 BspFile::face_uv(const Face& face, const Vec3& position) const
        {
            if (face.texinfo < 0 || static_cast<std::size_t>(face.texinfo) >= texinfos_.size())
            {
                return {};
            }
            const TexInfo& texinfo = texinfos_[static_cast<std::size_t>(face.texinfo)];
            if (texinfo.texdata < 0 || static_cast<std::size_t>(texinfo.texdata) >= texdatas_.size())
            {
                return {};
            }
            const TexData& texdata = texdatas_[static_cast<std::size_t>(texinfo.texdata)];
            const float width = texdata.view_width > 0 ? static_cast<float>(texdata.view_width)
                                                       : (texdata.width > 0 ? static_cast<float>(texdata.width) : 1.0f);
            const float height = texdata.view_height > 0 ? static_cast<float>(texdata.view_height)
                                                         : (texdata.height > 0 ? static_cast<float>(texdata.height) : 1.0f);
            const auto& u = texinfo.texture_vectors[0];
            const auto& v = texinfo.texture_vectors[1];
            return {
                (u[0] * position.x + u[1] * position.y + u[2] * position.z + u[3]) / width,
                (v[0] * position.x + v[1] * position.y + v[2] * position.z + v[3]) / height,
            };
        }

        std::uint32_t BspFile::face_color(const Face& face) const
        {
            int style_count = 0;
            for (std::uint8_t style : face.styles)
            {
                if (style != 255)
                {
                    ++style_count;
                }
            }
            if (!lighting_ || lighting_size_ == 0 || style_count == 0 || face.light_offset < 0)
            {
                return pack_color(0.5f, 0.5f, 0.5f, 1.0f);
            }

            float red = 0.0f;
            float green = 0.0f;
            float blue = 0.0f;
            bool sampled = false;
            for (int style = 0; style < style_count; ++style)
            {
                const std::int64_t offset = static_cast<std::int64_t>(face.light_offset) - static_cast<std::int64_t>(style + 1) * 4;
                if (offset < 0 || static_cast<std::size_t>(offset) + 4 > lighting_size_)
                {
                    continue;
                }
                const std::uint8_t* sample = lighting_ + static_cast<std::size_t>(offset);
                const int exponent = sample[3] < 128 ? static_cast<int>(sample[3]) : static_cast<int>(sample[3]) - 256;
                const float scale = std::pow(2.0f, static_cast<float>(exponent)) / 255.0f;
                red += static_cast<float>(sample[0]) * scale;
                green += static_cast<float>(sample[1]) * scale;
                blue += static_cast<float>(sample[2]) * scale;
                sampled = true;
            }
            if (!sampled)
            {
                return pack_color(0.5f, 0.5f, 0.5f, 1.0f);
            }
            return light_color_linear(red, green, blue);
        }

        bool BspFile::face_points(const Face& face, std::vector<FacePoint>& points) const
        {
            if (face.first_edge < 0 || face.edge_count < 3)
            {
                return false;
            }
            const std::int64_t first = static_cast<std::int64_t>(face.first_edge);
            if (first < 0 || static_cast<std::size_t>(first) >= surf_edges_.size())
            {
                return false;
            }
            if (static_cast<std::size_t>(face.edge_count) > surf_edges_.size() - static_cast<std::size_t>(first))
            {
                return false;
            }
            points.clear();
            points.reserve(static_cast<std::size_t>(face.edge_count));
            for (int index = 0; index < face.edge_count; ++index)
            {
                const std::int32_t surf_edge = surf_edges_[static_cast<std::size_t>(first) + static_cast<std::size_t>(index)];
                const std::int64_t edge_index = surf_edge < 0 ? -static_cast<std::int64_t>(surf_edge) : static_cast<std::int64_t>(surf_edge);
                if (edge_index < 0 || static_cast<std::size_t>(edge_index) >= edges_.size())
                {
                    return false;
                }
                const Edge& edge = edges_[static_cast<std::size_t>(edge_index)];
                const std::uint16_t vertex_index = surf_edge >= 0 ? edge.first : edge.second;
                if (static_cast<std::size_t>(vertex_index) >= vertices_.size())
                {
                    return false;
                }
                const Vec3& position = vertices_[static_cast<std::size_t>(vertex_index)].position;
                points.push_back(FacePoint{ position, face_uv(face, position) });
            }
            return true;
        }

        void append_triangle(Mesh& mesh, std::uint32_t a, std::uint32_t b, std::uint32_t c, const Vec3& normal)
        {
            const Vec3& pa = mesh.vertices[a].position;
            const Vec3& pb = mesh.vertices[b].position;
            const Vec3& pc = mesh.vertices[c].position;
            const Vec3 triangle_normal = cross(pb - pa, pc - pa);
            if (length(triangle_normal) < 1.0e-6f)
            {
                return;
            }
            if (dot(triangle_normal, normal) < 0.0f)
            {
                std::swap(b, c);
            }
            mesh.indices.push_back(a);
            mesh.indices.push_back(b);
            mesh.indices.push_back(c);
        }

        bool BspFile::append_flat_face(const Face& face, Mesh& mesh) const
        {
            if (static_cast<std::size_t>(face.plane) >= planes_.size())
            {
                return false;
            }
            std::vector<FacePoint> points;
            if (!face_points(face, points) || points.size() < 3)
            {
                return false;
            }
            const Vec3 plane_normal = planes_[face.plane].normal;
            const Vec3 normal = face.side ? plane_normal * -1.0f : plane_normal;
            if (length(normal) < 1.0e-6f)
            {
                return false;
            }
            const std::uint32_t color = face_color(face);
            const std::uint32_t base = static_cast<std::uint32_t>(mesh.vertices.size());
            for (const FacePoint& point : points)
            {
                MeshVertex vertex;
                vertex.position = point.position;
                vertex.normal = normal;
                vertex.uv = point.uv;
                vertex.color = color;
                mesh.vertices.push_back(vertex);
            }
            const std::size_t index_begin = mesh.indices.size();
            for (std::size_t index = 1; index + 1 < points.size(); ++index)
            {
                append_triangle(mesh, base, base + static_cast<std::uint32_t>(index), base + static_cast<std::uint32_t>(index + 1), normal);
            }
            if (mesh.indices.size() == index_begin)
            {
                mesh.vertices.resize(base);
                return false;
            }
            return true;
        }

        bool BspFile::append_displacement_face(const Face& face, Mesh& mesh) const
        {
            if (face.dispinfo < 0 || static_cast<std::size_t>(face.dispinfo) >= dispinfos_.size())
            {
                return false;
            }
            if (static_cast<std::size_t>(face.plane) >= planes_.size())
            {
                return false;
            }
            const DispInfo& info = dispinfos_[static_cast<std::size_t>(face.dispinfo)];
            if (info.power < 2 || info.power > 4)
            {
                return false;
            }
            const int power = 1 << info.power;
            const int stride = power + 1;
            const std::size_t vertex_count = static_cast<std::size_t>(stride) * static_cast<std::size_t>(stride);
            if (info.vert_start < 0 || static_cast<std::size_t>(info.vert_start) >= dispverts_.size())
            {
                return false;
            }
            if (vertex_count > dispverts_.size() - static_cast<std::size_t>(info.vert_start))
            {
                return false;
            }

            std::vector<FacePoint> base_points;
            if (!face_points(face, base_points) || base_points.size() != 4)
            {
                return false;
            }

            std::size_t start_index = 0;
            float best_distance = std::numeric_limits<float>::max();
            for (std::size_t index = 0; index < base_points.size(); ++index)
            {
                const Vec3 delta = base_points[index].position - info.start_position;
                const float distance = dot(delta, delta);
                if (distance < best_distance)
                {
                    best_distance = distance;
                    start_index = index;
                }
            }

            std::array<FacePoint, 4> quad{};
            for (std::size_t index = 0; index < quad.size(); ++index)
            {
                quad[index] = base_points[(start_index + index) % base_points.size()];
            }

            const Vec3 plane_normal = planes_[face.plane].normal;
            const Vec3 normal = face.side ? plane_normal * -1.0f : plane_normal;
            if (length(normal) < 1.0e-6f)
            {
                return false;
            }
            const std::uint32_t color = face_color(face);
            const std::uint32_t base = static_cast<std::uint32_t>(mesh.vertices.size());
            const std::size_t index_begin = mesh.indices.size();
            const float denominator = static_cast<float>(power);

            for (int row = 0; row <= power; ++row)
            {
                const float t2 = static_cast<float>(row) / denominator;
                for (int column = 0; column <= power; ++column)
                {
                    const float t1 = static_cast<float>(column) / denominator;
                    const Vec3 edge_a = quad[0].position + (quad[3].position - quad[0].position) * t1;
                    const Vec3 edge_b = quad[1].position + (quad[2].position - quad[1].position) * t1;
                    const Vec3 flat_position = edge_a + (edge_b - edge_a) * t2;
                    const Vec2 flat_uv = lerp_vec2(lerp_vec2(quad[0].uv, quad[3].uv, t1), lerp_vec2(quad[1].uv, quad[2].uv, t1), t2);
                    const std::size_t disp_index = static_cast<std::size_t>(info.vert_start)
                        + static_cast<std::size_t>(row) * static_cast<std::size_t>(stride) + static_cast<std::size_t>(column);
                    const DispVert& disp = dispverts_[disp_index];
                    MeshVertex vertex;
                    vertex.position = flat_position + disp.vector * disp.distance;
                    vertex.normal = normal;
                    vertex.uv = flat_uv;
                    vertex.color = color;
                    mesh.vertices.push_back(vertex);
                }
            }

            for (int row = 0; row < power; ++row)
            {
                for (int column = 0; column < power; ++column)
                {
                    const std::uint32_t i1 = base + static_cast<std::uint32_t>(row * stride + column);
                    const std::uint32_t i2 = base + static_cast<std::uint32_t>((row + 1) * stride + column);
                    const std::uint32_t i3 = i2 + 1;
                    const std::uint32_t i4 = i1 + 1;
                    if ((row + column) % 2 == 0)
                    {
                        append_triangle(mesh, i1, i2, i3, normal);
                        append_triangle(mesh, i1, i3, i4, normal);
                    }
                    else
                    {
                        append_triangle(mesh, i1, i2, i4, normal);
                        append_triangle(mesh, i2, i3, i4, normal);
                    }
                }
            }

            if (mesh.indices.size() == index_begin)
            {
                mesh.vertices.resize(base);
                return false;
            }

            for (std::size_t index = base; index < mesh.vertices.size(); ++index)
            {
                mesh.vertices[index].normal = {};
            }
            for (std::size_t index = index_begin; index + 2 < mesh.indices.size(); index += 3)
            {
                const std::uint32_t ia = mesh.indices[index];
                const std::uint32_t ib = mesh.indices[index + 1];
                const std::uint32_t ic = mesh.indices[index + 2];
                const Vec3 triangle_normal = cross(
                    mesh.vertices[ib].position - mesh.vertices[ia].position, mesh.vertices[ic].position - mesh.vertices[ia].position);
                mesh.vertices[ia].normal += triangle_normal;
                mesh.vertices[ib].normal += triangle_normal;
                mesh.vertices[ic].normal += triangle_normal;
            }
            for (std::size_t index = base; index < mesh.vertices.size(); ++index)
            {
                Vec3 vertex_normal = mesh.vertices[index].normal;
                if (length(vertex_normal) < 1.0e-6f)
                {
                    vertex_normal = normal;
                }
                else
                {
                    vertex_normal = normalize(vertex_normal);
                    if (dot(vertex_normal, normal) < 0.0f)
                    {
                        vertex_normal = vertex_normal * -1.0f;
                    }
                }
                mesh.vertices[index].normal = vertex_normal;
            }
            return true;
        }

        void BspFile::update_bounds(const Mesh& mesh)
        {
            if (mesh.vertices.empty())
            {
                return;
            }
            Vec3 mins = mesh.vertices.front().position;
            Vec3 maxs = mins;
            for (const MeshVertex& vertex : mesh.vertices)
            {
                mins.x = std::min(mins.x, vertex.position.x);
                mins.y = std::min(mins.y, vertex.position.y);
                mins.z = std::min(mins.z, vertex.position.z);
                maxs.x = std::max(maxs.x, vertex.position.x);
                maxs.y = std::max(maxs.y, vertex.position.y);
                maxs.z = std::max(maxs.z, vertex.position.z);
            }
            info_.mins = mins;
            info_.maxs = maxs;
            info_.center = (mins + maxs) * 0.5f;
            info_.radius = length(maxs - mins) * 0.5f;
        }

        Mesh BspFile::build_mesh(const BspMapOptions& options, std::string& error)
        {
            Mesh mesh;
            std::size_t face_count = 0;
            std::size_t displacement_count = 0;
            for (std::size_t index = world_face_begin_; index < world_face_end_; ++index)
            {
                const Face& face = faces_[index];
                if (!face_visible(face, options))
                {
                    continue;
                }
                if (face.dispinfo >= 0)
                {
                    if (!options.include_displacements)
                    {
                        continue;
                    }
                    if (append_displacement_face(face, mesh))
                    {
                        ++face_count;
                        ++displacement_count;
                        continue;
                    }
                }
                if (append_flat_face(face, mesh))
                {
                    ++face_count;
                }
            }
            if (mesh.vertices.empty() || mesh.indices.empty())
            {
                error = "the BSP has no drawable world geometry";
                return {};
            }
            info_.faces = face_count;
            info_.displacement_faces = displacement_count;
            update_bounds(mesh);
            return mesh;
        }
    } // namespace

    // Based on NikNaks design of BSP parsing
    bool build_bsp_map_mesh(const std::string& path, const BspMapOptions& options, Mesh& mesh, BspMapInfo& info, std::string& error)
    {
        BspFile file;
        if (!file.load(path, error))
        {
            return false;
        }
        Mesh loaded = file.build_mesh(options, error);
        if (loaded.vertices.empty() || loaded.indices.empty())
        {
            if (error.empty())
            {
                error = "the BSP produced an empty mesh";
            }
            return false;
        }
        mesh = std::move(loaded);
        info = file.info();
        mesh.map_mesh = true;
        mesh.map_center = info.center;
        mesh.map_radius = info.radius;
        return true;
    }
} // namespace psl
