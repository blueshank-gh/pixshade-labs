#include "util.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <windows.h>

namespace psl
{
    namespace fs = std::filesystem;

    std::string exe_directory()
    {
        wchar_t buffer[MAX_PATH * 4]{};
        DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
        if (length == 0)
        {
            return current_directory();
        }
        return parent_path(widen_to_utf8(std::wstring(buffer, length)));
    }

    std::string current_directory()
    {
        wchar_t buffer[MAX_PATH * 4]{};
        DWORD length = GetCurrentDirectoryW(static_cast<DWORD>(std::size(buffer)), buffer);
        if (length == 0)
        {
            return ".";
        }
        return widen_to_utf8(std::wstring(buffer, length));
    }

    std::string path_join(const std::string& a, const std::string& b)
    {
        if (a.empty())
        {
            return b;
        }
        if (b.empty())
        {
            return a;
        }
        char last = a.back();
        if (last == '\\' || last == '/')
        {
            return a + b;
        }
        return a + "\\" + b;
    }

    std::string absolute_path(const std::string& path)
    {
        std::error_code code;
        fs::path result = fs::absolute(fs::path(path), code);
        if (code)
        {
            return path;
        }
        return result.string();
    }

    std::string normalized_path(const std::string& path)
    {
        std::error_code code;
        fs::path result = fs::weakly_canonical(fs::path(path), code);
        if (code)
        {
            result = fs::absolute(fs::path(path), code);
            if (code)
            {
                return lowercase(path);
            }
        }
        std::string text = result.string();
        std::replace(text.begin(), text.end(), '/', '\\');
        return lowercase(text);
    }

    std::string project_relative_path(const std::string& root, const std::string& path)
    {
        if (root.empty() || path.empty())
        {
            return path;
        }
        std::error_code code;
        const fs::path root_path = fs::weakly_canonical(fs::path(root), code);
        if (code)
        {
            return path;
        }
        const fs::path target_path = fs::weakly_canonical(fs::path(path), code);
        if (code)
        {
            return path;
        }
        const fs::path relative = fs::relative(target_path, root_path, code);
        if (code || relative.empty())
        {
            return path;
        }
        const std::string text = relative.generic_string();
        if (text == ".." || text.rfind("../", 0) == 0)
        {
            return path;
        }
        return text;
    }

    std::string lowercase(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return value;
    }

    std::string file_name(const std::string& path)
    {
        return fs::path(path).filename().string();
    }

    std::string file_stem(const std::string& path)
    {
        return fs::path(path).stem().string();
    }

    std::string parent_path(const std::string& path)
    {
        return fs::path(path).parent_path().string();
    }

    std::string strip_extension(const std::string& path)
    {
        return fs::path(path).stem().string();
    }

    bool file_exists(const std::string& path)
    {
        std::error_code code;
        return fs::is_regular_file(fs::path(path), code);
    }

    bool directory_exists(const std::string& path)
    {
        std::error_code code;
        return fs::is_directory(fs::path(path), code);
    }

    uint64_t file_stamp(const std::string& path)
    {
        std::error_code code;
        fs::path file(path);
        if (!fs::is_regular_file(file, code))
        {
            return 0;
        }
        auto time = fs::last_write_time(file, code);
        if (code)
        {
            return 0;
        }
        auto size = fs::file_size(file, code);
        uint64_t stamp = static_cast<uint64_t>(time.time_since_epoch().count());
        stamp ^= static_cast<uint64_t>(size + 0x9e3779b97f4a7c15ull) + (stamp << 6) + (stamp >> 2);
        return stamp == 0 ? 1 : stamp;
    }

    bool read_text_file(const std::string& path, std::string& out, std::string& error)
    {
        std::error_code size_code;
        const std::uintmax_t size = fs::file_size(fs::path(path), size_code);
        constexpr std::uintmax_t kMaxTextBytes = 16ull * 1024ull * 1024ull;
        if (!size_code && size > kMaxTextBytes)
        {
            error = "file is too large: " + path;
            return false;
        }
        std::ifstream file(fs::path(path), std::ios::binary);
        if (!file)
        {
            error = "could not open " + path;
            return false;
        }
        std::ostringstream stream;
        stream << file.rdbuf();
        out = stream.str();
        return true;
    }

    bool read_binary_file(const std::string& path, std::vector<uint8_t>& out, std::string& error)
    {
        std::ifstream file(fs::path(path), std::ios::binary);
        if (!file)
        {
            error = "could not open " + path;
            return false;
        }
        file.seekg(0, std::ios::end);
        std::streamoff size = file.tellg();
        file.seekg(0, std::ios::beg);
        if (size < 0)
        {
            error = "could not size " + path;
            return false;
        }
        constexpr std::uintmax_t kMaxBinaryBytes = 256ull * 1024ull * 1024ull;
        if (static_cast<std::uintmax_t>(size) > kMaxBinaryBytes)
        {
            error = "file is too large: " + path;
            return false;
        }
        out.resize(static_cast<size_t>(size));
        if (size > 0)
        {
            file.read(reinterpret_cast<char*>(out.data()), size);
            if (!file || file.gcount() != size)
            {
                error = "could not read " + path;
                return false;
            }
        }
        return true;
    }

    bool write_text_file(const std::string& path, const std::string& text, std::string& error)
    {
        std::error_code code;
        fs::path parent = fs::path(path).parent_path();
        if (!parent.empty())
        {
            fs::create_directories(parent, code);
        }
        std::ofstream file(fs::path(path), std::ios::binary | std::ios::trunc);
        if (!file)
        {
            error = "could not write " + path;
            return false;
        }
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!file)
        {
            error = "write failed for " + path;
            return false;
        }
        return true;
    }

    std::string widen_to_utf8(const std::wstring& value)
    {
        if (value.empty())
        {
            return {};
        }
        int size = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
        if (size <= 0)
        {
            return {};
        }
        std::string result(static_cast<size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
        return result;
    }

    std::wstring utf8_to_widen(const std::string& value)
    {
        if (value.empty())
        {
            return {};
        }
        int size = MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
        if (size <= 0)
        {
            return {};
        }
        std::wstring result(static_cast<size_t>(size), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size);
        return result;
    }

    std::string find_shaders_directory(const std::string& start)
    {
        fs::path path = fs::absolute(fs::path(start));
        for (int depth = 0; depth < 10 && !path.empty(); ++depth)
        {
            fs::path candidate = path / "shaders";
            if (fs::is_directory(candidate) && fs::is_directory(candidate / "include"))
            {
                return candidate.string();
            }
            fs::path parent = path.parent_path();
            if (parent == path)
            {
                break;
            }
            path = parent;
        }
        return {};
    }

    std::string timestamp_string()
    {
        std::time_t now = std::time(nullptr);
        std::tm local{};
        localtime_s(&local, &now);
        char buffer[64]{};
        std::strftime(buffer, sizeof(buffer), "%Y%m%d_%H%M%S", &local);
        return buffer;
    }

    std::vector<std::string> split_string(const std::string& value, char separator)
    {
        std::vector<std::string> parts;
        std::string current;
        for (char c : value)
        {
            if (c == separator)
            {
                parts.push_back(current);
                current.clear();
            }
            else
            {
                current.push_back(c);
            }
        }
        parts.push_back(current);
        return parts;
    }

    std::string format_float(float value)
    {
        char buffer[64]{};
        std::snprintf(buffer, sizeof(buffer), "%.9g", value);
        return buffer;
    }

    std::string trim_string(const std::string& value)
    {
        size_t begin = 0;
        while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin])))
        {
            ++begin;
        }
        size_t end = value.size();
        while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])))
        {
            --end;
        }
        return value.substr(begin, end - begin);
    }

    bool Ini::load(const std::string& path, std::string& error)
    {
        std::string text;
        if (!read_text_file(path, text, error))
        {
            return false;
        }

        sections.clear();
        std::string section;
        std::istringstream stream(text);
        std::string line;
        while (std::getline(stream, line))
        {
            if (!line.empty() && line.back() == '\r')
            {
                line.pop_back();
            }
            std::string trimmed = trim_string(line);
            if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';')
            {
                continue;
            }
            if (trimmed.front() == '[' && trimmed.back() == ']')
            {
                section = trim_string(trimmed.substr(1, trimmed.size() - 2));
                continue;
            }
            size_t equals = trimmed.find('=');
            if (equals == std::string::npos)
            {
                continue;
            }
            std::string key = trim_string(trimmed.substr(0, equals));
            std::string value = trim_string(trimmed.substr(equals + 1));
            sections[section][key] = value;
        }
        return true;
    }

    bool Ini::save(const std::string& path, std::string& error) const
    {
        std::ostringstream stream;
        for (const auto& [section, values] : sections)
        {
            stream << "[" << section << "]\n";
            for (const auto& [key, value] : values)
            {
                stream << key << "=" << value << "\n";
            }
            stream << "\n";
        }
        return write_text_file(path, stream.str(), error);
    }

    bool Ini::has(const std::string& section, const std::string& key) const
    {
        auto section_it = sections.find(section);
        if (section_it == sections.end())
        {
            return false;
        }
        return section_it->second.find(key) != section_it->second.end();
    }

    std::string Ini::get(const std::string& section, const std::string& key, const std::string& fallback) const
    {
        auto section_it = sections.find(section);
        if (section_it == sections.end())
        {
            return fallback;
        }
        auto value_it = section_it->second.find(key);
        if (value_it == section_it->second.end())
        {
            return fallback;
        }
        return value_it->second;
    }

    float Ini::get_float(const std::string& section, const std::string& key, float fallback) const
    {
        std::string value = get(section, key);
        if (value.empty())
        {
            return fallback;
        }
        try
        {
            return std::stof(value);
        }
        catch (...)
        {
            return fallback;
        }
    }

    int Ini::get_int(const std::string& section, const std::string& key, int fallback) const
    {
        std::string value = get(section, key);
        if (value.empty())
        {
            return fallback;
        }
        try
        {
            return std::stoi(value);
        }
        catch (...)
        {
            return fallback;
        }
    }

    bool Ini::get_bool(const std::string& section, const std::string& key, bool fallback) const
    {
        std::string value = lowercase(get(section, key));
        if (value.empty())
        {
            return fallback;
        }
        if (value == "1" || value == "true" || value == "yes" || value == "on")
        {
            return true;
        }
        if (value == "0" || value == "false" || value == "no" || value == "off")
        {
            return false;
        }
        return fallback;
    }

    void Ini::set(const std::string& section, const std::string& key, const std::string& value)
    {
        sections[section][key] = value;
    }

    void Ini::set_float(const std::string& section, const std::string& key, float value)
    {
        sections[section][key] = format_float(value);
    }

    void Ini::set_int(const std::string& section, const std::string& key, int value)
    {
        sections[section][key] = std::to_string(value);
    }

    void Ini::set_bool(const std::string& section, const std::string& key, bool value)
    {
        sections[section][key] = value ? "1" : "0";
    }
} // namespace psl
