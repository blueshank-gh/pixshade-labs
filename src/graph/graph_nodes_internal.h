#pragma once

#include "graph.h"

namespace psl
{
    namespace graph_detail
    {
        inline float param_float(const Json& params, const char* name, float fallback)
        {
            return static_cast<float>(params.get_number(name, static_cast<double>(fallback)));
        }

        inline int param_int(const Json& params, const char* name, int fallback)
        {
            return params.get_int(name, fallback);
        }

        inline bool param_bool(const Json& params, const char* name, bool fallback)
        {
            return params.get_bool(name, fallback);
        }

        inline std::string param_string(const Json& params, const char* name, const std::string& fallback = {})
        {
            return params.get_string(name, fallback);
        }

        inline Vec3 param_vec3(const Json& params, const char* name, const Vec3& fallback)
        {
            const Json* value = params.find(name);
            if (!value || !value->is_array() || value->size() < 3)
            {
                return fallback;
            }
            return {
                static_cast<float>(value->at(0).as_number(fallback.x)),
                static_cast<float>(value->at(1).as_number(fallback.y)),
                static_cast<float>(value->at(2).as_number(fallback.z)),
            };
        }

        inline Vec4 param_vec4(const Json& params, const char* name, const Vec4& fallback)
        {
            const Json* value = params.find(name);
            if (!value || !value->is_array() || value->size() < 4)
            {
                return fallback;
            }
            return {
                static_cast<float>(value->at(0).as_number(fallback.x)),
                static_cast<float>(value->at(1).as_number(fallback.y)),
                static_cast<float>(value->at(2).as_number(fallback.z)),
                static_cast<float>(value->at(3).as_number(fallback.w)),
            };
        }

        inline ParamDef float_param(const char* name, const char* label, double value, double minimum, double maximum, double step)
        {
            ParamDef param;
            param.name = name;
            param.label = label;
            param.kind = ParamKind::Float;
            param.default_value = Json(value);
            param.minimum = minimum;
            param.maximum = maximum;
            param.step = step;
            return param;
        }

        inline ParamDef int_param(const char* name, const char* label, int value, int minimum, int maximum)
        {
            ParamDef param;
            param.name = name;
            param.label = label;
            param.kind = ParamKind::Int;
            param.default_value = Json(value);
            param.minimum = static_cast<double>(minimum);
            param.maximum = static_cast<double>(maximum);
            param.step = 1.0;
            return param;
        }

        inline ParamDef bool_param(const char* name, const char* label, bool value)
        {
            ParamDef param;
            param.name = name;
            param.label = label;
            param.kind = ParamKind::Bool;
            param.default_value = Json(value);
            return param;
        }

        inline ParamDef string_param(const char* name, const char* label, const char* value)
        {
            ParamDef param;
            param.name = name;
            param.label = label;
            param.kind = ParamKind::String;
            param.default_value = Json(value);
            return param;
        }

        inline ParamDef path_param(const char* name, const char* label, const char* value)
        {
            ParamDef param;
            param.name = name;
            param.label = label;
            param.kind = ParamKind::Path;
            param.default_value = Json(value);
            return param;
        }

        inline ParamDef script_param(const char* name, const char* label, const char* value)
        {
            ParamDef param;
            param.name = name;
            param.label = label;
            param.kind = ParamKind::Script;
            param.default_value = Json(value);
            return param;
        }

        inline ParamDef enum_param(const char* name, const char* label, const char* value, std::vector<std::string> options)
        {
            ParamDef param;
            param.name = name;
            param.label = label;
            param.kind = ParamKind::Enum;
            param.default_value = Json(value);
            param.options = std::move(options);
            return param;
        }

        inline ParamDef vec3_param(const char* name, const char* label, const Vec3& value)
        {
            ParamDef param;
            param.name = name;
            param.label = label;
            param.kind = ParamKind::Vec3;
            Json array = Json(Json::Array{});
            array.push(static_cast<double>(value.x));
            array.push(static_cast<double>(value.y));
            array.push(static_cast<double>(value.z));
            param.default_value = array;
            return param;
        }

        inline ParamDef vec4_param(const char* name, const char* label, const Vec4& value, ParamKind kind = ParamKind::Vec4)
        {
            ParamDef param;
            param.name = name;
            param.label = label;
            param.kind = kind;
            Json array = Json(Json::Array{});
            array.push(static_cast<double>(value.x));
            array.push(static_cast<double>(value.y));
            array.push(static_cast<double>(value.z));
            array.push(static_cast<double>(value.w));
            param.default_value = array;
            return param;
        }

        inline ParamDef color_param(const char* name, const char* label, const Vec3& value)
        {
            return vec4_param(name, label, Vec4(value.x, value.y, value.z, 1.0f), ParamKind::Color);
        }

        inline float scalar_value(const Value& value)
        {
            switch (value.type)
            {
                case PortType::Float:
                    return value.number;
                case PortType::Int:
                    return static_cast<float>(value.integer);
                case PortType::Bool:
                    return value.boolean ? 1.0f : 0.0f;
                case PortType::Vec2:
                    return value.vec2.x;
                case PortType::Vec3:
                    return value.vec3.x;
                case PortType::Vec4:
                case PortType::Color:
                    return value.vec4.x;
                default:
                    return 0.0f;
            }
        }

        inline Vec4 vec4_value(const Value& value)
        {
            switch (value.type)
            {
                case PortType::Float:
                    return { value.number, 0.0f, 0.0f, 0.0f };
                case PortType::Int:
                    return { static_cast<float>(value.integer), 0.0f, 0.0f, 0.0f };
                case PortType::Bool:
                    return { value.boolean ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f };
                case PortType::Vec2:
                    return { value.vec2.x, value.vec2.y, 0.0f, 0.0f };
                case PortType::Vec3:
                    return { value.vec3.x, value.vec3.y, value.vec3.z, 0.0f };
                case PortType::Vec4:
                case PortType::Color:
                    return value.vec4;
                default:
                    return {};
            }
        }

        inline Vec3 vec3_value(const Value& value)
        {
            switch (value.type)
            {
                case PortType::Float:
                    return { value.number, 0.0f, 0.0f };
                case PortType::Int:
                    return { static_cast<float>(value.integer), 0.0f, 0.0f };
                case PortType::Vec2:
                    return { value.vec2.x, value.vec2.y, 0.0f };
                case PortType::Vec3:
                    return value.vec3;
                case PortType::Vec4:
                case PortType::Color:
                    return { value.vec4.x, value.vec4.y, value.vec4.z };
                default:
                    return {};
            }
        }

        inline float float_value(const Value& value)
        {
            switch (value.type)
            {
                case PortType::Float:
                    return value.number;
                case PortType::Int:
                    return static_cast<float>(value.integer);
                case PortType::Bool:
                    return value.boolean ? 1.0f : 0.0f;
                case PortType::Vec2:
                    return value.vec2.x;
                case PortType::Vec3:
                    return value.vec3.x;
                case PortType::Vec4:
                case PortType::Color:
                    return value.vec4.x;
                default:
                    return 0.0f;
            }
        }

        inline bool require_inputs(const Node& node, const std::vector<Value>& inputs, std::size_t count, std::string& error)
        {
            if (inputs.size() < count)
            {
                error = node.type + " is missing inputs";
                return false;
            }
            return true;
        }

        inline bool require_outputs(const Node& node, std::vector<Value>& outputs, std::size_t count, std::string& error)
        {
            if (outputs.size() < count)
            {
                error = node.type + " is missing outputs";
                return false;
            }
            return true;
        }

        void register_shader_constants(NodeRegistry& registry);
        void register_shader_math(NodeRegistry& registry);
        void register_shader_math_extended(NodeRegistry& registry);
        void register_shader_inputs(NodeRegistry& registry);
        void register_shader_vector(NodeRegistry& registry);
        void register_shader_matrix(NodeRegistry& registry);
        void register_shader_bindings(NodeRegistry& registry);
        void register_shader_material(NodeRegistry& registry);
        void register_shader_camera(NodeRegistry& registry);
        void register_shader_lua(NodeRegistry& registry);
        void register_scene_nodes(NodeRegistry& registry);
    } // namespace graph_detail
} // namespace psl
