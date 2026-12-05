#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace psl
{
    class Json
    {
    public:
        enum class Type
        {
            Null,
            Bool,
            Number,
            String,
            Array,
            Object,
        };

        using Array = std::vector<Json>;
        using Member = std::pair<std::string, Json>;
        using Object = std::vector<Member>;

        Json() = default;
        Json(std::nullptr_t);
        Json(bool value);
        Json(int value);
        Json(double value);
        Json(const char* value);
        Json(std::string value);
        Json(Array value);
        Json(Object value);

        Type type() const;
        bool is_null() const;
        bool is_bool() const;
        bool is_number() const;
        bool is_string() const;
        bool is_array() const;
        bool is_object() const;

        bool as_bool(bool fallback = false) const;
        double as_number(double fallback = 0.0) const;
        int as_int(int fallback = 0) const;
        std::string as_string(const std::string& fallback = {}) const;

        const Array& as_array() const;
        const Object& as_object() const;
        Array& array();
        Object& object();

        bool has(const std::string& key) const;
        const Json* find(const std::string& key) const;

        Json& operator[](const std::string& key);
        Json& operator[](std::size_t index);
        const Json& at(std::size_t index) const;

        void push(Json value);
        std::size_t size() const;
        bool empty() const;

        bool get_bool(const std::string& key, bool fallback = false) const;
        double get_number(const std::string& key, double fallback = 0.0) const;
        int get_int(const std::string& key, int fallback = 0) const;
        std::string get_string(const std::string& key, const std::string& fallback = {}) const;

        void set(const std::string& key, Json value);

        std::string dump(int indent = 2) const;

        static bool parse(std::string_view text, Json& out, std::string& error);
        static bool load_file(const std::string& path, Json& out, std::string& error);
        static bool save_file(const std::string& path, const Json& value, std::string& error, int indent = 2);

    private:
        Type type_ = Type::Null;
        bool bool_ = false;
        double number_ = 0.0;
        std::string string_;
        Array array_;
        Object object_;
    };

    const char* json_type_name(Json::Type type);
} // namespace psl
