#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace psl
{
    std::string exe_directory();
    std::string current_directory();
    std::string path_join(const std::string& a, const std::string& b);
    std::string absolute_path(const std::string& path);
    std::string normalized_path(const std::string& path);
    std::string project_relative_path(const std::string& root, const std::string& path);
    std::string lowercase(std::string value);
    std::string file_name(const std::string& path);
    std::string file_stem(const std::string& path);
    std::string parent_path(const std::string& path);
    std::string strip_extension(const std::string& path);

    bool file_exists(const std::string& path);
    bool directory_exists(const std::string& path);
    uint64_t file_stamp(const std::string& path);

    bool read_text_file(const std::string& path, std::string& out, std::string& error);
    bool read_binary_file(const std::string& path, std::vector<uint8_t>& out, std::string& error);
    bool write_text_file(const std::string& path, const std::string& text, std::string& error);

    std::string widen_to_utf8(const std::wstring& value);
    std::wstring utf8_to_widen(const std::string& value);

    std::string find_shaders_directory(const std::string& start);
    std::string timestamp_string();

    std::vector<std::string> split_string(const std::string& value, char separator);
    std::string format_float(float value);
    std::string trim_string(const std::string& value);

    struct Ini
    {
        std::map<std::string, std::map<std::string, std::string>> sections;

        bool load(const std::string& path, std::string& error);
        bool save(const std::string& path, std::string& error) const;

        bool has(const std::string& section, const std::string& key) const;
        std::string get(const std::string& section, const std::string& key, const std::string& fallback = {}) const;
        float get_float(const std::string& section, const std::string& key, float fallback) const;
        int get_int(const std::string& section, const std::string& key, int fallback) const;
        bool get_bool(const std::string& section, const std::string& key, bool fallback) const;

        void set(const std::string& section, const std::string& key, const std::string& value);
        void set_float(const std::string& section, const std::string& key, float value);
        void set_int(const std::string& section, const std::string& key, int value);
        void set_bool(const std::string& section, const std::string& key, bool value);
    };
} // namespace psl
