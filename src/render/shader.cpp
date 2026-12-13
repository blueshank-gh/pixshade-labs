#include "shader.h"

#include "data/util.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <deque>
#include <filesystem>
#include <regex>
#include <set>
#include <unordered_map>

namespace psl
{
    namespace fs = std::filesystem;

    namespace
    {
        constexpr std::size_t kMaxScanFiles = 10000;
        constexpr int kMaxScanDepth = 16;

        struct CtabEntry
        {
            uint32_t name_offset = 0;
            uint16_t register_set = 0;
            uint16_t register_index = 0;
            uint16_t register_count = 0;
            uint32_t type_offset = 0;
        };

        struct TypeInfoRaw
        {
            uint16_t cls = 0;
            uint16_t type = 0;
            uint16_t rows = 0;
            uint16_t columns = 0;
            uint16_t elements = 0;
            uint16_t members = 0;
            uint32_t member_info = 0;
        };

        std::string type_base_name(uint16_t type)
        {
            switch (type)
            {
                case 1:
                    return "bool";
                case 2:
                    return "int";
                case 3:
                    return "float";
                case 4:
                    return "string";
                case 5:
                    return "texture";
                case 6:
                    return "texture1D";
                case 7:
                    return "texture2D";
                case 8:
                    return "texture3D";
                case 9:
                    return "textureCube";
                case 10:
                    return "sampler";
                case 11:
                    return "sampler1D";
                case 12:
                    return "sampler2D";
                case 13:
                    return "sampler3D";
                case 14:
                    return "samplerCube";
                case 15:
                    return "pixelshader";
                case 16:
                    return "vertexshader";
                default:
                    return "value";
            }
        }

        std::string format_type(const TypeInfoRaw& info)
        {
            std::string base = type_base_name(info.type);
            if (info.cls == 1)
            {
                if (info.columns <= 1)
                {
                    return base;
                }
                return base + std::to_string(info.columns);
            }
            if (info.cls == 2 || info.cls == 3)
            {
                return base + std::to_string(info.rows) + "x" + std::to_string(info.columns);
            }
            if (info.cls == 4)
            {
                return base;
            }
            if (info.cls == 5)
            {
                return "struct";
            }
            return base;
        }

        bool read_u32(const std::vector<uint8_t>& data, size_t offset, uint32_t& value)
        {
            if (offset + 4 > data.size())
            {
                return false;
            }
            std::memcpy(&value, data.data() + offset, 4);
            return true;
        }

        bool read_u16(const std::vector<uint8_t>& data, size_t offset, uint16_t& value)
        {
            if (offset + 2 > data.size())
            {
                return false;
            }
            std::memcpy(&value, data.data() + offset, 2);
            return true;
        }

        bool parse_constant_table(const std::vector<uint8_t>& bytecode, std::vector<ConstantInfo>& constants, std::vector<SamplerInfo>& samplers)
        {
            static const uint8_t tag[4] = { 'C', 'T', 'A', 'B' };
            auto found = std::search(bytecode.begin(), bytecode.end(), std::begin(tag), std::end(tag));
            if (found == bytecode.end())
            {
                return false;
            }

            size_t tag_offset = static_cast<size_t>(std::distance(bytecode.begin(), found));
            size_t table = tag_offset + 4;
            uint32_t size = 0;
            uint32_t creator = 0;
            uint32_t version = 0;
            uint32_t count = 0;
            uint32_t info_offset = 0;
            if (!read_u32(bytecode, table, size) || !read_u32(bytecode, table + 4, creator) || !read_u32(bytecode, table + 8, version)
                || !read_u32(bytecode, table + 12, count) || !read_u32(bytecode, table + 16, info_offset))
            {
                return false;
            }
            (void)creator;
            (void)version;

            if (size < 28 || count > 4096 || info_offset < 28)
            {
                return false;
            }
            if (table + size > bytecode.size())
            {
                return false;
            }
            if (table + info_offset + static_cast<size_t>(count) * 20 > bytecode.size())
            {
                return false;
            }

            for (uint32_t index = 0; index < count; ++index)
            {
                size_t entry_offset = table + info_offset + static_cast<size_t>(index) * 20;
                CtabEntry entry;
                if (!read_u32(bytecode, entry_offset, entry.name_offset) || !read_u16(bytecode, entry_offset + 4, entry.register_set)
                    || !read_u16(bytecode, entry_offset + 6, entry.register_index) || !read_u16(bytecode, entry_offset + 8, entry.register_count)
                    || !read_u32(bytecode, entry_offset + 12, entry.type_offset))
                {
                    return false;
                }

                size_t name_start = table + entry.name_offset;
                if (name_start >= bytecode.size())
                {
                    continue;
                }
                size_t name_end = name_start;
                while (name_end < bytecode.size() && bytecode[name_end] != 0)
                {
                    ++name_end;
                }
                std::string name(reinterpret_cast<const char*>(bytecode.data() + name_start), name_end - name_start);

                ConstantInfo info;
                info.name = name;
                info.register_set = entry.register_set;
                info.register_index = entry.register_index;
                info.register_count = entry.register_count;
                info.is_float4 = entry.register_set == 2;

                if (entry.type_offset != 0 && table + entry.type_offset + 16 <= bytecode.size())
                {
                    size_t type_offset = table + entry.type_offset;
                    TypeInfoRaw raw;
                    read_u16(bytecode, type_offset, raw.cls);
                    read_u16(bytecode, type_offset + 2, raw.type);
                    read_u16(bytecode, type_offset + 4, raw.rows);
                    read_u16(bytecode, type_offset + 6, raw.columns);
                    read_u16(bytecode, type_offset + 8, raw.elements);
                    read_u16(bytecode, type_offset + 10, raw.members);
                    read_u32(bytecode, type_offset + 12, raw.member_info);
                    info.type_name = format_type(raw);
                }

                if (entry.register_set == 3)
                {
                    SamplerInfo sampler;
                    sampler.name = name;
                    sampler.index = entry.register_index;
                    samplers.push_back(sampler);
                }
                else
                {
                    constants.push_back(info);
                }
            }
            return true;
        }

        std::string shader_input_type_prefix(D3D_SHADER_INPUT_TYPE type)
        {
            switch (type)
            {
                case D3D_SIT_CBUFFER:
                case D3D_SIT_TBUFFER:
                    return "b";
                case D3D_SIT_TEXTURE:
                case D3D_SIT_STRUCTURED:
                case D3D_SIT_BYTEADDRESS:
                    return "t";
                case D3D_SIT_SAMPLER:
                    return "s";
                case D3D_SIT_UAV_RWTYPED:
                case D3D_SIT_UAV_RWSTRUCTURED:
                case D3D_SIT_UAV_RWBYTEADDRESS:
                case D3D_SIT_UAV_APPEND_STRUCTURED:
                case D3D_SIT_UAV_CONSUME_STRUCTURED:
                case D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER:
                    return "u";
            }
            return "?";
        }

        bool reflect_shader_blob(
            const std::vector<uint8_t>& bytecode, std::vector<SamplerInfo>& samplers, std::vector<ConstantBufferInfo>& constant_buffers,
            std::vector<ResourceBindingInfo>& resource_bindings)
        {
            ComPtr<ID3D11ShaderReflection> reflector;
            const HRESULT result = D3DReflect(
                bytecode.data(), bytecode.size(), __uuidof(ID3D11ShaderReflection), reinterpret_cast<void**>(reflector.GetAddressOf()));
            if (FAILED(result) || !reflector)
            {
                return false;
            }

            D3D11_SHADER_DESC desc{};
            if (FAILED(reflector->GetDesc(&desc)))
            {
                return false;
            }

            std::map<std::string, int> cbuffer_binds;
            for (UINT index = 0; index < desc.BoundResources; ++index)
            {
                D3D11_SHADER_INPUT_BIND_DESC binding{};
                if (FAILED(reflector->GetResourceBindingDesc(index, &binding)) || !binding.Name)
                {
                    continue;
                }
                const std::string prefix = shader_input_type_prefix(binding.Type);
                if (prefix == "b")
                {
                    cbuffer_binds[binding.Name] = static_cast<int>(binding.BindPoint);
                }
                else if (prefix == "s")
                {
                    samplers.push_back(SamplerInfo{ binding.Name, static_cast<int>(binding.BindPoint) });
                }
                ResourceBindingInfo info;
                info.name = binding.Name;
                info.bind_point = static_cast<int>(binding.BindPoint);
                info.type = prefix;
                resource_bindings.push_back(std::move(info));
            }

            for (UINT index = 0; index < desc.ConstantBuffers; ++index)
            {
                ID3D11ShaderReflectionConstantBuffer* buffer = reflector->GetConstantBufferByIndex(index);
                if (!buffer)
                {
                    continue;
                }
                D3D11_SHADER_BUFFER_DESC buffer_desc{};
                if (FAILED(buffer->GetDesc(&buffer_desc)) || !buffer_desc.Name)
                {
                    continue;
                }
                ConstantBufferInfo info;
                info.name = buffer_desc.Name;
                info.size_bytes = static_cast<int>(buffer_desc.Size);
                auto bind = cbuffer_binds.find(info.name);
                info.bind_point = bind == cbuffer_binds.end() ? -1 : bind->second;
                constant_buffers.push_back(std::move(info));
            }
            return true;
        }

        std::string replace_separators(std::string value)
        {
            std::replace(value.begin(), value.end(), '\\', '/');
            return value;
        }

        std::string glob_to_regex(const std::string& glob)
        {
            std::string result = "^";
            for (size_t index = 0; index < glob.size(); ++index)
            {
                char character = glob[index];
                if (character == '*')
                {
                    if (index + 1 < glob.size() && glob[index + 1] == '*')
                    {
                        if (index + 2 < glob.size() && (glob[index + 2] == '/' || glob[index + 2] == '\\'))
                        {
                            result += "(?:.*/)?";
                            index += 2;
                        }
                        else
                        {
                            result += ".*";
                            ++index;
                        }
                    }
                    else
                    {
                        result += "[^/]*";
                    }
                }
                else if (character == '?')
                {
                    result += "[^/]";
                }
                else if (character == '/' || character == '\\')
                {
                    result += "/";
                }
                else if (std::strchr(".^$+()[]{}|\\", character))
                {
                    result.push_back('\\');
                    result.push_back(character);
                }
                else
                {
                    result.push_back(character);
                }
            }
            result += "$";
            return result;
        }

        bool glob_has_separator(const std::string& glob)
        {
            return glob.find('/') != std::string::npos || glob.find('\\') != std::string::npos;
        }

        bool matches_glob(const std::string& glob, const std::string& relative_path, const std::string& file_name)
        {
            try
            {
                std::regex pattern(glob_to_regex(glob), std::regex::icase);
                const std::string& target = glob_has_separator(glob) ? relative_path : file_name;
                return std::regex_match(target, pattern);
            }
            catch (const std::regex_error&)
            {
                return false;
            }
        }

        bool excluded_directory(const std::string& name, const std::vector<std::string>& patterns)
        {
            for (const std::string& pattern : patterns)
            {
                if (pattern.empty())
                {
                    continue;
                }
                if (pattern.find('*') == std::string::npos && pattern.find('?') == std::string::npos)
                {
                    if (lowercase(name) == lowercase(pattern))
                    {
                        return true;
                    }
                }
                else
                {
                    try
                    {
                        if (std::regex_match(name, std::regex(glob_to_regex(pattern), std::regex::icase)))
                        {
                            return true;
                        }
                    }
                    catch (const std::regex_error&)
                    {
                    }
                }
            }
            return false;
        }

        std::string default_profile(ShaderStage stage, const ShaderLibraryConfig& config)
        {
            return stage == ShaderStage::Pixel ? config.pixel_profile : config.vertex_profile;
        }

        std::string logical_from_path(const std::string& path)
        {
            return fs::path(path).stem().string();
        }

        struct MacroList
        {
            std::vector<std::pair<std::string, std::string>> storage;
            std::vector<D3D_SHADER_MACRO> macros;

            void add(const std::string& name, const std::string& value)
            {
                storage.emplace_back(name, value);
            }

            void finish()
            {
                macros.clear();
                macros.reserve(storage.size() + 1);
                for (auto& [name, value] : storage)
                {
                    macros.push_back({ name.c_str(), value.c_str() });
                }
                macros.push_back({ nullptr, nullptr });
            }
        };

        MacroList macros_for_profile(const std::string& profile, const std::map<std::string, std::string>& custom)
        {
            MacroList list;
            if (profile == "ps_5_1")
            {
                list.add("SHADER_MODEL_PS_5_1", "1");
            }
            else if (profile == "ps_5_0")
            {
                list.add("SHADER_MODEL_PS_5_0", "1");
            }
            else if (profile == "ps_4_1")
            {
                list.add("SHADER_MODEL_PS_4_1", "1");
            }
            else if (profile == "ps_4_0_level_9_3")
            {
                list.add("SHADER_MODEL_PS_4_0", "1");
                list.add("SHADER_MODEL_PS_4_0_LEVEL_9", "1");
            }
            else if (profile == "ps_4_0_level_9_1")
            {
                list.add("SHADER_MODEL_PS_4_0", "1");
                list.add("SHADER_MODEL_PS_4_0_LEVEL_9", "1");
            }
            else if (profile == "ps_4_0")
            {
                list.add("SHADER_MODEL_PS_4_0", "1");
            }
            else if (profile == "ps_3_0")
            {
                list.add("SHADER_MODEL_PS_3_0", "1");
            }
            else if (profile == "ps_2_b")
            {
                list.add("SHADER_MODEL_PS_2_0", "1");
                list.add("SHADER_MODEL_PS_2_B", "1");
            }
            else if (profile == "ps_2_0")
            {
                list.add("SHADER_MODEL_PS_2_0", "1");
            }
            else if (profile == "vs_5_1")
            {
                list.add("SHADER_MODEL_VS_5_1", "1");
            }
            else if (profile == "vs_5_0")
            {
                list.add("SHADER_MODEL_VS_5_0", "1");
            }
            else if (profile == "vs_4_1")
            {
                list.add("SHADER_MODEL_VS_4_1", "1");
            }
            else if (profile == "vs_4_0_level_9_3")
            {
                list.add("SHADER_MODEL_VS_4_0", "1");
                list.add("SHADER_MODEL_VS_4_0_LEVEL_9", "1");
            }
            else if (profile == "vs_4_0_level_9_1")
            {
                list.add("SHADER_MODEL_VS_4_0", "1");
                list.add("SHADER_MODEL_VS_4_0_LEVEL_9", "1");
            }
            else if (profile == "vs_4_0")
            {
                list.add("SHADER_MODEL_VS_4_0", "1");
            }
            else if (profile == "vs_3_0")
            {
                list.add("SHADER_MODEL_VS_3_0", "1");
            }
            else if (profile == "vs_2_0")
            {
                list.add("SHADER_MODEL_VS_2_0", "1");
            }
            else if (profile == "vs_1_1")
            {
                list.add("SHADER_MODEL_VS_1_1", "1");
            }
            for (const auto& [name, value] : custom)
            {
                list.add(name, value);
            }
            list.finish();
            return list;
        }

        std::string hresult_text(HRESULT result)
        {
            char buffer[32]{};
            std::snprintf(buffer, sizeof(buffer), "0x%08lX", static_cast<unsigned long>(result));
            return buffer;
        }

        class IncludeHandler final : public ID3DInclude
        {
        public:
            IncludeHandler(
                const std::vector<std::string>& roots, const std::vector<std::string>& include_roots, const std::vector<std::string>& exclude,
                bool recursive, const std::string& source_path, const void* source_data)
                : include_roots_(include_roots.empty() ? roots : include_roots)
                , exclude_(exclude)
                , recursive_(recursive)
            {
                parent_paths_[source_data] = normalized_path(source_path);
                if (recursive_)
                {
                    build_index();
                }
            }

            HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR file_name, LPCVOID parent_data, LPCVOID* data, UINT* bytes) override
            {
                if (!file_name || !data || !bytes)
                {
                    return E_INVALIDARG;
                }

                std::string name = replace_separators(file_name);
                std::vector<std::string> candidates;
                if (fs::path(name).is_absolute())
                {
                    candidates.push_back(name);
                }
                else
                {
                    auto parent = parent_paths_.find(parent_data);
                    if (parent != parent_paths_.end())
                    {
                        candidates.push_back(path_join(parent_path(parent->second), name));
                    }
                    for (const std::string& root : include_roots_)
                    {
                        candidates.push_back(path_join(root, name));
                    }
                }

                for (const std::string& candidate : candidates)
                {
                    if (!file_exists(candidate))
                    {
                        continue;
                    }
                    if (open_candidate(candidate, data, bytes))
                    {
                        return S_OK;
                    }
                }

                if (recursive_)
                {
                    std::string relative = replace_separators(name);
                    auto exact = recursive_index_.find(lowercase(relative));
                    if (exact != recursive_index_.end())
                    {
                        if (open_candidate(exact->second, data, bytes))
                        {
                            return S_OK;
                        }
                    }

                    std::string suffix = "/" + lowercase(relative);
                    std::vector<std::string> suffix_matches;
                    for (const auto& [key, path] : recursive_index_)
                    {
                        if (key.size() >= suffix.size() && key.compare(key.size() - suffix.size(), suffix.size(), suffix) == 0)
                        {
                            suffix_matches.push_back(path);
                        }
                    }
                    std::sort(suffix_matches.begin(), suffix_matches.end());
                    suffix_matches.erase(std::unique(suffix_matches.begin(), suffix_matches.end()), suffix_matches.end());
                    if (suffix_matches.size() == 1)
                    {
                        if (open_candidate(suffix_matches.front(), data, bytes))
                        {
                            return S_OK;
                        }
                    }
                    else if (suffix_matches.size() > 1)
                    {
                        include_error_ = "ambiguous include \"" + name + "\" resolved by " + std::to_string(suffix_matches.size()) + " files";
                    }
                }

                if (include_error_.empty())
                {
                    include_error_ = "could not resolve include \"" + name + "\"";
                }
                return E_FAIL;
            }

            HRESULT __stdcall Close(LPCVOID) override
            {
                return S_OK;
            }

            const std::vector<std::string>& dependencies() const
            {
                return dependencies_;
            }

            const std::string& include_error() const
            {
                return include_error_;
            }

        private:
            bool is_inside_include_roots(const std::string& candidate) const
            {
                for (const std::string& root : include_roots_)
                {
                    std::error_code code;
                    fs::path relative = fs::relative(fs::path(candidate), fs::path(root), code);
                    if (code || relative.empty())
                    {
                        continue;
                    }
                    const std::string text = relative.generic_string();
                    if (text != ".." && text.rfind("../", 0) != 0)
                    {
                        return true;
                    }
                }
                return false;
            }

            bool open_candidate(const std::string& candidate, LPCVOID* data, UINT* bytes)
            {
                if (!is_inside_include_roots(candidate))
                {
                    return false;
                }
                std::vector<uint8_t> buffer;
                std::string error;
                if (!read_binary_file(candidate, buffer, error))
                {
                    include_error_ = error;
                    return false;
                }
                std::string normalized = normalized_path(candidate);
                if (std::find(dependencies_.begin(), dependencies_.end(), normalized) == dependencies_.end())
                {
                    dependencies_.push_back(normalized);
                }
                storage_.push_back(std::move(buffer));
                const std::vector<uint8_t>& stored = storage_.back();
                parent_paths_[stored.data()] = normalized;
                *data = stored.data();
                *bytes = static_cast<UINT>(stored.size());
                return true;
            }

            void build_index()
            {
                std::size_t scanned = 0;
                for (const std::string& root : include_roots_)
                {
                    std::error_code code;
                    fs::recursive_directory_iterator iterator(root, fs::directory_options::skip_permission_denied, code);
                    if (code)
                    {
                        continue;
                    }
                    for (const fs::directory_entry& entry : iterator)
                    {
                        if (iterator.depth() >= kMaxScanDepth)
                        {
                            iterator.disable_recursion_pending();
                            continue;
                        }
                        if (entry.is_symlink(code))
                        {
                            if (entry.is_directory(code))
                            {
                                iterator.disable_recursion_pending();
                            }
                            continue;
                        }
                        if (++scanned > kMaxScanFiles)
                        {
                            return;
                        }
                        if (entry.is_directory(code))
                        {
                            if (excluded_directory(entry.path().filename().string(), exclude_))
                            {
                                iterator.disable_recursion_pending();
                            }
                            continue;
                        }
                        if (!entry.is_regular_file(code))
                        {
                            continue;
                        }
                        std::error_code relative_error;
                        fs::path relative = fs::relative(entry.path(), root, relative_error);
                        if (relative_error)
                        {
                            continue;
                        }
                        std::string key = lowercase(replace_separators(relative.generic_string()));
                        recursive_index_.emplace(key, normalized_path(entry.path().string()));
                    }
                }
            }

            std::vector<std::string> include_roots_;
            std::vector<std::string> exclude_;
            bool recursive_ = true;
            std::unordered_map<const void*, std::string> parent_paths_;
            std::map<std::string, std::string> recursive_index_;
            std::deque<std::vector<uint8_t>> storage_;
            std::vector<std::string> dependencies_;
            std::string include_error_;
        };

        struct EntryMetadata
        {
            std::string logical;
            std::string path;
            std::string entry;
            ShaderStage stage = ShaderStage::Pixel;
            std::string profile;
            std::map<std::string, std::string> macros;
        };

        bool same_metadata(const ShaderEntry& entry, const EntryMetadata& metadata)
        {
            return entry.path == metadata.path && entry.entry_point == metadata.entry && entry.stage == metadata.stage
                && entry.profile == metadata.profile && entry.macros == metadata.macros;
        }

        bool is_fundamental_type(const std::string& type)
        {
            static const char* names[] = {
                "void",     "bool",      "int",    "uint",   "dword",  "half",   "float", "double", "min16float", "min10float", "min16int",
                "min12int", "min16uint", "float1", "float2", "float3", "float4", "int1",  "int2",   "int3",       "int4",       "uint1",
                "uint2",    "uint3",     "uint4",  "bool1",  "bool2",  "bool3",  "bool4", "half1",  "half2",      "half3",      "half4",
            };
            for (const char* name : names)
            {
                if (type == name)
                {
                    return true;
                }
            }
            return false;
        }

        void inject_pixel_position_input(std::string& source, const std::string& entry)
        {
            if (source.find("SV_POSITION") != std::string::npos)
            {
                return;
            }
            const std::string needle = entry + "(";
            size_t search = 0;
            while ((search = source.find(needle, search)) != std::string::npos)
            {
                size_t cursor = search + needle.size();
                while (cursor < source.size() && std::isspace(static_cast<unsigned char>(source[cursor])) != 0)
                {
                    ++cursor;
                }
                if (source.compare(cursor, 5, "const") == 0)
                {
                    cursor += 5;
                    while (cursor < source.size() && std::isspace(static_cast<unsigned char>(source[cursor])) != 0)
                    {
                        ++cursor;
                    }
                }
                const size_t begin = cursor;
                while (cursor < source.size() && (std::isalnum(static_cast<unsigned char>(source[cursor])) != 0 || source[cursor] == '_'))
                {
                    ++cursor;
                }
                if (cursor > begin)
                {
                    const std::string type = source.substr(begin, cursor - begin);
                    if (!is_fundamental_type(type))
                    {
                        const size_t struct_position = source.find("struct " + type);
                        if (struct_position != std::string::npos)
                        {
                            const size_t brace = source.find('{', struct_position);
                            if (brace != std::string::npos)
                            {
                                source.insert(brace + 1, "\n    float4 psl_position : SV_POSITION;");
                                return;
                            }
                        }
                    }
                }
                search += needle.size();
            }
        }

        bool compile_bytecode(
            const ShaderLibraryConfig& config, const ShaderEntry& entry, ComPtr<ID3DBlob>& bytecode, std::vector<std::string>* dependencies,
            std::string* include_error, std::string& error)
        {
            std::string source;
            if (!read_text_file(entry.path, source, error))
            {
                return false;
            }

            if ((config.api == GraphicsApi::D3d11 || config.api == GraphicsApi::D3d12) && entry.stage == ShaderStage::Pixel)
            {
                inject_pixel_position_input(source, entry.entry_point);
            }

            MacroList macros = macros_for_profile(entry.profile, entry.macros);
            IncludeHandler include_handler(config.roots, config.include_roots, config.exclude, config.recursive_includes, entry.path, source.data());
            ComPtr<ID3DBlob> errors;

            UINT flags = config.options.column_major ? D3DCOMPILE_PACK_MATRIX_COLUMN_MAJOR : D3DCOMPILE_PACK_MATRIX_ROW_MAJOR;
            switch (config.options.optimization)
            {
                case 0:
                    flags |= D3DCOMPILE_OPTIMIZATION_LEVEL0;
                    break;
                case 2:
                    flags |= D3DCOMPILE_OPTIMIZATION_LEVEL2;
                    break;
                case 3:
                    flags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
                    break;
                default:
                    flags |= D3DCOMPILE_OPTIMIZATION_LEVEL1;
                    break;
            }
            if (config.options.debug_info)
            {
                flags |= D3DCOMPILE_DEBUG;
            }
            if (config.options.warnings_as_errors)
            {
                flags |= D3DCOMPILE_WARNINGS_ARE_ERRORS;
            }
            if (config.options.ieee_strict)
            {
                flags |= D3DCOMPILE_IEEE_STRICTNESS;
            }
            if (!shader_profile_is_sm4_plus(entry.profile))
            {
                if (config.options.avoid_flow_control)
                {
                    flags |= D3DCOMPILE_AVOID_FLOW_CONTROL;
                }
                if (config.options.prefer_flow_control)
                {
                    flags |= D3DCOMPILE_PREFER_FLOW_CONTROL;
                }
                if (config.options.partial_precision)
                {
                    flags |= D3DCOMPILE_PARTIAL_PRECISION;
                }
            }
            if (!shader_profile_is_sm4_plus(entry.profile) || config.dx9_compatibility)
            {
                flags |= D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY;
            }
            const HRESULT result = D3DCompile(
                source.data(), source.size(), entry.path.c_str(), macros.macros.data(), &include_handler, entry.entry_point.c_str(),
                entry.profile.c_str(), flags, 0, &bytecode, &errors);

            if (dependencies)
            {
                *dependencies = include_handler.dependencies();
                dependencies->push_back(absolute_path(entry.path));
                std::sort(dependencies->begin(), dependencies->end());
                dependencies->erase(std::unique(dependencies->begin(), dependencies->end()), dependencies->end());
            }
            if (include_error)
            {
                *include_error = include_handler.include_error();
            }

            if (FAILED(result) || !bytecode)
            {
                if (errors && errors->GetBufferSize() > 0)
                {
                    error.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
                }
                else if (!include_handler.include_error().empty())
                {
                    error = include_handler.include_error();
                }
                else
                {
                    error = "compile failed with " + hresult_text(result);
                }
                return false;
            }
            return true;
        }

        void append_u32(std::string& out, uint32_t value)
        {
            const char bytes[4] = {
                static_cast<char>(value & 0xFF),
                static_cast<char>((value >> 8) & 0xFF),
                static_cast<char>((value >> 16) & 0xFF),
                static_cast<char>((value >> 24) & 0xFF),
            };
            out.append(bytes, sizeof(bytes));
        }
    } // namespace

    bool ShaderLibrary::initialize(const ShaderLibraryConfig& config, std::string& error)
    {
        config_ = config;
        duplicate_error_.clear();
        if (config_.roots.empty())
        {
            error = "the project does not declare any shader roots";
            return false;
        }

        std::vector<std::string> roots;
        for (const std::string& root : config_.roots)
        {
            std::string absolute = absolute_path(root);
            if (!directory_exists(absolute))
            {
                error = "shader root does not exist: " + absolute;
                return false;
            }
            roots.push_back(absolute);
        }
        config_.roots = std::move(roots);

        if (config_.include_roots.empty())
        {
            config_.include_roots = config_.roots;
        }
        else
        {
            std::vector<std::string> includes;
            for (const std::string& root : config_.include_roots)
            {
                includes.push_back(absolute_path(root));
            }
            config_.include_roots = std::move(includes);
        }

        if (config_.discovery.empty() && config_.entries.empty())
        {
            error = "the project does not declare shader discovery rules or explicit entries";
            return false;
        }

        rescan();
        if (!duplicate_error_.empty())
        {
            error = duplicate_error_;
            return false;
        }
        if (entries_.empty())
        {
            error = "no shader sources matched the project discovery rules";
            return false;
        }
        return true;
    }

    void ShaderLibrary::rescan()
    {
        duplicate_error_.clear();
        std::vector<EntryMetadata> desired;
        std::map<std::string, std::string> paths_by_logical;

        auto add_metadata = [&](EntryMetadata metadata) {
            auto existing = paths_by_logical.find(metadata.logical);
            if (existing != paths_by_logical.end())
            {
                if (normalized_path(existing->second) != normalized_path(metadata.path) && duplicate_error_.empty())
                {
                    duplicate_error_ = "duplicate shader logical name \"" + metadata.logical + "\": " + existing->second + " and " + metadata.path;
                }
                return false;
            }
            paths_by_logical.emplace(metadata.logical, metadata.path);
            desired.push_back(std::move(metadata));
            return true;
        };

        for (const ShaderEntrySpec& spec : config_.entries)
        {
            if (spec.logical.empty())
            {
                continue;
            }
            EntryMetadata metadata;
            metadata.logical = spec.logical;
            metadata.path = absolute_path(spec.path);
            metadata.entry = spec.entry.empty() ? "main" : spec.entry;
            metadata.stage = spec.stage;
            metadata.profile = spec.profile.empty() ? default_profile(spec.stage, config_) : spec.profile;
            metadata.macros = spec.macros;
            add_metadata(std::move(metadata));
        }

        std::size_t scanned = 0;
        bool limit_reached = false;
        for (const std::string& root : config_.roots)
        {
            std::error_code code;
            if (config_.recursive_discovery)
            {
                fs::recursive_directory_iterator iterator(root, fs::directory_options::skip_permission_denied, code);
                if (code)
                {
                    continue;
                }
                for (const fs::directory_entry& item : iterator)
                {
                    if (iterator.depth() >= kMaxScanDepth)
                    {
                        iterator.disable_recursion_pending();
                        continue;
                    }
                    if (item.is_symlink(code))
                    {
                        if (item.is_directory(code))
                        {
                            iterator.disable_recursion_pending();
                        }
                        continue;
                    }
                    if (++scanned > kMaxScanFiles)
                    {
                        duplicate_error_ = "shader scan limit reached";
                        limit_reached = true;
                        break;
                    }
                    if (item.is_directory(code))
                    {
                        if (excluded_directory(item.path().filename().string(), config_.exclude))
                        {
                            iterator.disable_recursion_pending();
                        }
                        continue;
                    }
                    if (!item.is_regular_file(code))
                    {
                        continue;
                    }
                    std::error_code relative_error;
                    fs::path relative = fs::relative(item.path(), root, relative_error);
                    if (relative_error)
                    {
                        continue;
                    }
                    std::string relative_text = replace_separators(relative.generic_string());
                    std::string file_name = item.path().filename().string();
                    for (const ShaderDiscoveryRule& rule : config_.discovery)
                    {
                        if (!matches_glob(rule.glob, relative_text, file_name))
                        {
                            continue;
                        }
                        EntryMetadata metadata;
                        metadata.logical = logical_from_path(item.path().string());
                        metadata.path = normalized_path(item.path().string());
                        metadata.entry = rule.entry.empty() ? "main" : rule.entry;
                        metadata.stage = rule.stage;
                        metadata.profile = rule.profile.empty() ? default_profile(rule.stage, config_) : rule.profile;
                        metadata.macros = rule.macros;
                        add_metadata(std::move(metadata));
                        break;
                    }
                }
            }
            else
            {
                for (const fs::directory_entry& item : fs::directory_iterator(root, fs::directory_options::skip_permission_denied, code))
                {
                    if (code || !item.is_regular_file() || item.is_symlink(code))
                    {
                        continue;
                    }
                    if (++scanned > kMaxScanFiles)
                    {
                        duplicate_error_ = "shader scan limit reached";
                        limit_reached = true;
                        break;
                    }
                    std::string file_name = item.path().filename().string();
                    for (const ShaderDiscoveryRule& rule : config_.discovery)
                    {
                        if (!matches_glob(rule.glob, file_name, file_name))
                        {
                            continue;
                        }
                        EntryMetadata metadata;
                        metadata.logical = logical_from_path(item.path().string());
                        metadata.path = normalized_path(item.path().string());
                        metadata.entry = rule.entry.empty() ? "main" : rule.entry;
                        metadata.stage = rule.stage;
                        metadata.profile = rule.profile.empty() ? default_profile(rule.stage, config_) : rule.profile;
                        metadata.macros = rule.macros;
                        add_metadata(std::move(metadata));
                        break;
                    }
                }
            }
            if (limit_reached)
            {
                break;
            }
        }

        std::map<std::string, ShaderEntry> next;
        for (EntryMetadata& metadata : desired)
        {
            auto existing = entries_.find(metadata.logical);
            if (existing != entries_.end() && same_metadata(existing->second, metadata))
            {
                next.emplace(metadata.logical, std::move(existing->second));
                continue;
            }

            ShaderEntry entry;
            entry.logical = metadata.logical;
            entry.path = metadata.path;
            entry.entry_point = metadata.entry;
            entry.stage = metadata.stage;
            entry.profile = metadata.profile;
            entry.macros = std::move(metadata.macros);
            entry.dependency_stamps[normalized_path(entry.path)] = file_stamp(entry.path);
            entry.stale = true;
            next.emplace(metadata.logical, std::move(entry));
        }
        entries_ = std::move(next);
    }

    std::string ShaderLibrary::roots_summary() const
    {
        std::string summary;
        for (const std::string& root : config_.roots)
        {
            if (!summary.empty())
            {
                summary += ", ";
            }
            summary += root;
        }
        return summary;
    }

    std::vector<std::string> ShaderLibrary::pixel_shaders() const
    {
        std::vector<std::string> names;
        for (const auto& [name, entry] : entries_)
        {
            if (entry.stage == ShaderStage::Pixel)
            {
                names.push_back(name);
            }
        }
        return names;
    }

    std::vector<std::string> ShaderLibrary::vertex_shaders() const
    {
        std::vector<std::string> names;
        for (const auto& [name, entry] : entries_)
        {
            if (entry.stage == ShaderStage::Vertex)
            {
                names.push_back(name);
            }
        }
        return names;
    }

    std::vector<std::string> ShaderLibrary::all_shaders() const
    {
        std::vector<std::string> names;
        names.reserve(entries_.size());
        for (const auto& [name, entry] : entries_)
        {
            (void)entry;
            names.push_back(name);
        }
        return names;
    }

    ShaderEntry* ShaderLibrary::find(const std::string& logical)
    {
        auto it = entries_.find(logical);
        return it == entries_.end() ? nullptr : &it->second;
    }

    const ShaderEntry* ShaderLibrary::find(const std::string& logical) const
    {
        auto it = entries_.find(logical);
        return it == entries_.end() ? nullptr : &it->second;
    }

    bool ShaderLibrary::compile(const std::string& logical, IDirect3DDevice9* device, std::string& error)
    {
        auto it = entries_.find(logical);
        if (it == entries_.end())
        {
            error = "unknown shader: " + logical;
            return false;
        }
        return compile_entry(it->second, device);
    }

    bool ShaderLibrary::compile_entry(ShaderEntry& entry, IDirect3DDevice9* device)
    {
        auto started = std::chrono::steady_clock::now();
        include_error_.clear();

        auto finish = [&]() {
            auto elapsed = std::chrono::steady_clock::now() - started;
            entry.compile_ms = std::chrono::duration<double, std::milli>(elapsed).count();
            entry.pending = false;
        };

        ComPtr<ID3DBlob> bytecode;
        std::string error;
        std::string include_error;
        if (!compile_bytecode(config_, entry, bytecode, &entry.dependencies, &include_error, error))
        {
            if (!include_error.empty() && error == include_error)
            {
                include_error_ = include_error;
            }
            entry.error = error;
            for (const std::string& dependency : entry.dependencies)
            {
                entry.dependency_stamps[normalized_path(dependency)] = file_stamp(dependency);
            }
            entry.compiled = false;
            entry.stale = false;
            if (entry.stage == ShaderStage::Pixel)
            {
                entry.pixel_shader.Reset();
            }
            else
            {
                entry.vertex_shader.Reset();
            }
            finish();
            return false;
        }

        std::map<std::string, uint64_t> stamps;
        for (const std::string& dependency : entry.dependencies)
        {
            stamps[normalized_path(dependency)] = file_stamp(dependency);
        }

        std::vector<ConstantInfo> constants;
        std::vector<SamplerInfo> samplers;
        std::vector<ConstantBufferInfo> constant_buffers;
        std::vector<ResourceBindingInfo> resource_bindings;
        const uint8_t* data = static_cast<const uint8_t*>(bytecode->GetBufferPointer());
        std::vector<uint8_t> bytes(data, data + bytecode->GetBufferSize());
        if (shader_profile_is_sm4_plus(entry.profile))
        {
            reflect_shader_blob(bytes, samplers, constant_buffers, resource_bindings);
        }
        else
        {
            parse_constant_table(bytes, constants, samplers);
        }

        ComPtr<IDirect3DPixelShader9> new_pixel;
        ComPtr<IDirect3DVertexShader9> new_vertex;
        if (device && !shader_profile_is_sm4_plus(entry.profile))
        {
            HRESULT create_result = E_FAIL;
            if (entry.stage == ShaderStage::Pixel)
            {
                create_result = device->CreatePixelShader(reinterpret_cast<const DWORD*>(data), &new_pixel);
            }
            else
            {
                create_result = device->CreateVertexShader(reinterpret_cast<const DWORD*>(data), &new_vertex);
            }
            if (FAILED(create_result))
            {
                entry.error = "shader object creation failed with " + hresult_text(create_result);
                for (const std::string& dependency : entry.dependencies)
                {
                    entry.dependency_stamps[normalized_path(dependency)] = file_stamp(dependency);
                }
                entry.compiled = false;
                entry.stale = false;
                if (entry.stage == ShaderStage::Pixel)
                {
                    entry.pixel_shader.Reset();
                }
                else
                {
                    entry.vertex_shader.Reset();
                }
                finish();
                return false;
            }
        }

        if (entry.stage == ShaderStage::Pixel)
        {
            entry.pixel_shader = std::move(new_pixel);
        }
        else
        {
            entry.vertex_shader = std::move(new_vertex);
        }

        entry.constants = std::move(constants);
        entry.samplers = std::move(samplers);
        entry.constant_buffers = std::move(constant_buffers);
        entry.resource_bindings = std::move(resource_bindings);
        entry.dependency_stamps = std::move(stamps);
        entry.bytecode = bytes;
        entry.byte_count = bytecode->GetBufferSize();
        entry.error.clear();
        entry.compiled = true;
        entry.stale = false;
        entry.compiled_at = GetTickCount64();
        finish();
        return true;
    }

    bool ShaderLibrary::compile_all(IDirect3DDevice9* device, std::vector<std::string>& failures)
    {
        failures.clear();
        for (auto& [name, entry] : entries_)
        {
            if (!compile_entry(entry, device))
            {
                failures.push_back(name);
            }
        }
        return failures.empty();
    }

    bool ShaderLibrary::export_compiled(const std::string& logical, ShaderExportFormat format, const std::string& path, std::string& error)
    {
        ShaderEntry* entry = find(logical);
        if (!entry)
        {
            error = "unknown shader: " + logical;
            return false;
        }

        ComPtr<ID3DBlob> bytecode;
        if (!compile_bytecode(config_, *entry, bytecode, nullptr, nullptr, error))
        {
            return false;
        }

        const char* data = static_cast<const char*>(bytecode->GetBufferPointer());
        const std::size_t size = bytecode->GetBufferSize();

        if (format == ShaderExportFormat::Cso)
        {
            return write_text_file(path, std::string(data, size), error);
        }

        if (format == ShaderExportFormat::Asm)
        {
            ComPtr<ID3DBlob> listing;
            const HRESULT result = D3DDisassemble(data, size, 0, nullptr, &listing);
            if (FAILED(result) || !listing)
            {
                error = "disassembly failed with " + hresult_text(result);
                return false;
            }
            std::size_t text_size = listing->GetBufferSize();
            if (text_size > 0 && static_cast<const char*>(listing->GetBufferPointer())[text_size - 1] == '\0')
            {
                --text_size;
            }
            return write_text_file(path, std::string(static_cast<const char*>(listing->GetBufferPointer()), text_size), error);
        }

        if (shader_profile_is_sm4_plus(entry->profile))
        {
            error = "vcs export is only valid for Direct3D 9 shader models";
            return false;
        }

        constexpr uint32_t kSentinel = 0xFFFFFFFFu;
        constexpr uint32_t kUncompressedBlock = 0x80000000u;
        const uint32_t combo_size = static_cast<uint32_t>(size);

        std::string out;
        append_u32(out, 6);
        append_u32(out, 1);
        append_u32(out, 1);
        append_u32(out, 0);
        append_u32(out, 0);
        append_u32(out, 2);
        append_u32(out, 0);

        const std::size_t dictionary_offset = out.size();
        append_u32(out, 0);
        append_u32(out, 0);
        append_u32(out, kSentinel);
        append_u32(out, 0);
        append_u32(out, 0);

        const uint32_t combo_offset = static_cast<uint32_t>(out.size());
        append_u32(out, kUncompressedBlock | (8u + combo_size));
        append_u32(out, 0);
        append_u32(out, combo_size);
        out.append(data, size);
        append_u32(out, kSentinel);

        const uint32_t end_offset = static_cast<uint32_t>(out.size());
        auto patch_u32 = [&out](std::size_t offset, uint32_t value) {
            out[offset + 0] = static_cast<char>(value & 0xFF);
            out[offset + 1] = static_cast<char>((value >> 8) & 0xFF);
            out[offset + 2] = static_cast<char>((value >> 16) & 0xFF);
            out[offset + 3] = static_cast<char>((value >> 24) & 0xFF);
        };
        patch_u32(dictionary_offset + 4, combo_offset);
        patch_u32(dictionary_offset + 12, end_offset);

        return write_text_file(path, out, error);
    }

    std::vector<std::string> ShaderLibrary::poll_changes()
    {
        std::vector<std::string> changed;
        for (auto& [name, entry] : entries_)
        {
            for (auto& [dependency, stamp] : entry.dependency_stamps)
            {
                uint64_t current = file_stamp(dependency);
                if (current != stamp)
                {
                    stamp = current;
                    entry.stale = true;
                    changed.push_back(name);
                    break;
                }
            }
        }
        std::sort(changed.begin(), changed.end());
        changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
        return changed;
    }

    std::string ShaderLibrary::take_include_error()
    {
        std::string result = include_error_;
        include_error_.clear();
        return result;
    }

    int ShaderLibrary::compiled_count() const
    {
        int count = 0;
        for (const auto& [name, entry] : entries_)
        {
            (void)name;
            if (entry.compiled)
            {
                ++count;
            }
        }
        return count;
    }

    int ShaderLibrary::error_count() const
    {
        int count = 0;
        for (const auto& [name, entry] : entries_)
        {
            (void)name;
            if (!entry.error.empty())
            {
                ++count;
            }
        }
        return count;
    }
} // namespace psl
