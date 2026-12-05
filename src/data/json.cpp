#include "json.h"

#include "util.h"

#include <cmath>
#include <filesystem>
#include <limits>
#include <nlohmann/json.hpp>
#include <system_error>

namespace psl
{
    namespace
    {
        using NJson = nlohmann::ordered_json;

        const Json& null_json()
        {
            static const Json value;
            return value;
        }

        const Json::Array& empty_array()
        {
            static const Json::Array value;
            return value;
        }

        const Json::Object& empty_object()
        {
            static const Json::Object value;
            return value;
        }

        bool to_nlohmann(const Json& source, NJson& target, int depth)
        {
            if (depth > 128)
            {
                return false;
            }

            switch (source.type())
            {
                case Json::Type::Null:
                    target = nullptr;
                    return true;
                case Json::Type::Bool:
                    target = source.as_bool();
                    return true;
                case Json::Type::Number:
                {
                    double number = source.as_number();
                    if (!std::isfinite(number))
                    {
                        target = nullptr;
                    }
                    else if (number >= -9007199254740992.0 && number <= 9007199254740992.0 && std::floor(number) == number)
                    {
                        target = static_cast<long long>(number);
                    }
                    else
                    {
                        target = number;
                    }
                    return true;
                }
                case Json::Type::String:
                    target = source.as_string();
                    return true;
                case Json::Type::Array:
                {
                    NJson array = NJson::array();
                    for (const Json& item : source.as_array())
                    {
                        NJson child;
                        if (!to_nlohmann(item, child, depth + 1))
                        {
                            return false;
                        }
                        array.push_back(std::move(child));
                    }
                    target = std::move(array);
                    return true;
                }
                case Json::Type::Object:
                {
                    NJson object = NJson::object();
                    for (const Json::Member& member : source.as_object())
                    {
                        NJson child;
                        if (!to_nlohmann(member.second, child, depth + 1))
                        {
                            return false;
                        }
                        object[member.first] = std::move(child);
                    }
                    target = std::move(object);
                    return true;
                }
            }
            return false;
        }

        bool from_nlohmann(const NJson& source, Json& target, int depth, std::string& error)
        {
            if (depth > 128)
            {
                error = "maximum nesting depth exceeded";
                return false;
            }

            if (source.is_null())
            {
                target = Json();
                return true;
            }
            if (source.is_boolean())
            {
                target = Json(source.get<bool>());
                return true;
            }
            if (source.is_number_integer())
            {
                target = Json(static_cast<double>(source.get<long long>()));
                return true;
            }
            if (source.is_number_unsigned())
            {
                target = Json(static_cast<double>(source.get<unsigned long long>()));
                return true;
            }
            if (source.is_number_float())
            {
                target = Json(source.get<double>());
                return true;
            }
            if (source.is_string())
            {
                target = Json(source.get<std::string>());
                return true;
            }
            if (source.is_array())
            {
                Json::Array items;
                items.reserve(source.size());
                for (const NJson& item : source)
                {
                    Json child;
                    if (!from_nlohmann(item, child, depth + 1, error))
                    {
                        return false;
                    }
                    items.push_back(std::move(child));
                }
                target = Json(std::move(items));
                return true;
            }
            if (source.is_object())
            {
                Json::Object members;
                members.reserve(source.size());
                for (auto it = source.begin(); it != source.end(); ++it)
                {
                    Json child;
                    if (!from_nlohmann(it.value(), child, depth + 1, error))
                    {
                        return false;
                    }
                    members.emplace_back(it.key(), std::move(child));
                }
                target = Json(std::move(members));
                return true;
            }

            error = "unsupported JSON value";
            return false;
        }
    } // namespace

    Json::Json(std::nullptr_t)
    {
    }

    Json::Json(bool value)
        : type_(Type::Bool)
        , bool_(value)
    {
    }

    Json::Json(int value)
        : type_(Type::Number)
        , number_(static_cast<double>(value))
    {
    }

    Json::Json(double value)
        : type_(Type::Number)
        , number_(value)
    {
    }

    Json::Json(const char* value)
        : type_(Type::String)
        , string_(value ? value : "")
    {
    }

    Json::Json(std::string value)
        : type_(Type::String)
        , string_(std::move(value))
    {
    }

    Json::Json(Array value)
        : type_(Type::Array)
        , array_(std::move(value))
    {
    }

    Json::Json(Object value)
        : type_(Type::Object)
        , object_(std::move(value))
    {
    }

    Json::Type Json::type() const
    {
        return type_;
    }

    bool Json::is_null() const
    {
        return type_ == Type::Null;
    }

    bool Json::is_bool() const
    {
        return type_ == Type::Bool;
    }

    bool Json::is_number() const
    {
        return type_ == Type::Number;
    }

    bool Json::is_string() const
    {
        return type_ == Type::String;
    }

    bool Json::is_array() const
    {
        return type_ == Type::Array;
    }

    bool Json::is_object() const
    {
        return type_ == Type::Object;
    }

    bool Json::as_bool(bool fallback) const
    {
        return type_ == Type::Bool ? bool_ : fallback;
    }

    double Json::as_number(double fallback) const
    {
        return type_ == Type::Number ? number_ : fallback;
    }

    int Json::as_int(int fallback) const
    {
        if (type_ != Type::Number)
        {
            return fallback;
        }
        if (number_ < static_cast<double>(std::numeric_limits<int>::min()) || number_ > static_cast<double>(std::numeric_limits<int>::max()))
        {
            return fallback;
        }
        return static_cast<int>(number_);
    }

    std::string Json::as_string(const std::string& fallback) const
    {
        return type_ == Type::String ? string_ : fallback;
    }

    const Json::Array& Json::as_array() const
    {
        return type_ == Type::Array ? array_ : empty_array();
    }

    const Json::Object& Json::as_object() const
    {
        return type_ == Type::Object ? object_ : empty_object();
    }

    Json::Array& Json::array()
    {
        if (type_ != Type::Array)
        {
            type_ = Type::Array;
            array_.clear();
        }
        return array_;
    }

    Json::Object& Json::object()
    {
        if (type_ != Type::Object)
        {
            type_ = Type::Object;
            object_.clear();
        }
        return object_;
    }

    bool Json::has(const std::string& key) const
    {
        return find(key) != nullptr;
    }

    const Json* Json::find(const std::string& key) const
    {
        if (type_ != Type::Object)
        {
            return nullptr;
        }
        for (const Member& member : object_)
        {
            if (member.first == key)
            {
                return &member.second;
            }
        }
        return nullptr;
    }

    Json& Json::operator[](const std::string& key)
    {
        if (type_ != Type::Object)
        {
            type_ = Type::Object;
            object_.clear();
        }
        for (Member& member : object_)
        {
            if (member.first == key)
            {
                return member.second;
            }
        }
        object_.emplace_back(key, Json());
        return object_.back().second;
    }

    Json& Json::operator[](std::size_t index)
    {
        if (type_ != Type::Array)
        {
            type_ = Type::Array;
            array_.clear();
        }
        if (index >= array_.size())
        {
            array_.resize(index + 1);
        }
        return array_[index];
    }

    const Json& Json::at(std::size_t index) const
    {
        if (type_ != Type::Array || index >= array_.size())
        {
            return null_json();
        }
        return array_[index];
    }

    void Json::push(Json value)
    {
        array().push_back(std::move(value));
    }

    std::size_t Json::size() const
    {
        if (type_ == Type::Array)
        {
            return array_.size();
        }
        if (type_ == Type::Object)
        {
            return object_.size();
        }
        return 0;
    }

    bool Json::empty() const
    {
        return size() == 0;
    }

    bool Json::get_bool(const std::string& key, bool fallback) const
    {
        const Json* value = find(key);
        return value ? value->as_bool(fallback) : fallback;
    }

    double Json::get_number(const std::string& key, double fallback) const
    {
        const Json* value = find(key);
        return value ? value->as_number(fallback) : fallback;
    }

    int Json::get_int(const std::string& key, int fallback) const
    {
        const Json* value = find(key);
        return value ? value->as_int(fallback) : fallback;
    }

    std::string Json::get_string(const std::string& key, const std::string& fallback) const
    {
        const Json* value = find(key);
        return value ? value->as_string(fallback) : fallback;
    }

    void Json::set(const std::string& key, Json value)
    {
        (*this)[key] = std::move(value);
    }

    std::string Json::dump(int indent) const
    {
        NJson value;
        if (!to_nlohmann(*this, value, 0))
        {
            return "null";
        }
        try
        {
            return value.dump(indent < 0 ? -1 : indent);
        }
        catch (const std::exception&)
        {
            return "null";
        }
    }

    bool Json::parse(std::string_view text, Json& out, std::string& error)
    {
        std::string_view body = text;
        if (body.size() >= 3 && static_cast<unsigned char>(body[0]) == 0xEFu && static_cast<unsigned char>(body[1]) == 0xBBu
            && static_cast<unsigned char>(body[2]) == 0xBFu)
        {
            body.remove_prefix(3);
        }

        try
        {
            NJson parsed = NJson::parse(body.begin(), body.end());
            return from_nlohmann(parsed, out, 0, error);
        }
        catch (const NJson::parse_error& exception)
        {
            error = exception.what();
            return false;
        }
        catch (const std::exception& exception)
        {
            error = exception.what();
            return false;
        }
    }

    bool Json::load_file(const std::string& path, Json& out, std::string& error)
    {
        std::string text;
        if (!read_text_file(path, text, error))
        {
            return false;
        }
        std::string parse_error;
        if (!parse(text, out, parse_error))
        {
            error = path + ": " + parse_error;
            return false;
        }
        return true;
    }

    bool Json::save_file(const std::string& path, const Json& value, std::string& error, int indent)
    {
        std::filesystem::path target(path);
        if (target.has_parent_path())
        {
            std::error_code code;
            std::filesystem::create_directories(target.parent_path(), code);
            if (code)
            {
                error = "could not create directory " + target.parent_path().string() + ": " + code.message();
                return false;
            }
        }
        return write_text_file(path, value.dump(indent) + "\n", error);
    }

    const char* json_type_name(Json::Type type)
    {
        switch (type)
        {
            case Json::Type::Null:
                return "null";
            case Json::Type::Bool:
                return "bool";
            case Json::Type::Number:
                return "number";
            case Json::Type::String:
                return "string";
            case Json::Type::Array:
                return "array";
            case Json::Type::Object:
                return "object";
        }
        return "unknown";
    }
} // namespace psl
