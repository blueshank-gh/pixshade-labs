#pragma once

#include "core/math_types.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>

struct lua_State;

namespace psl
{
    struct ScriptContext
    {
        double time = 0.0;
        double delta = 0.0;
        std::uint64_t frame = 0;
        Vec3 eye;
        std::array<float, 4> inputs{};
    };

    class ScriptEngine
    {
    public:
        ScriptEngine() = default;
        ~ScriptEngine();
        ScriptEngine(const ScriptEngine&) = delete;
        ScriptEngine& operator=(const ScriptEngine&) = delete;

        bool initialize(const std::string& project_root, std::string& error);
        void shutdown();
        bool evaluate_file(const std::string& path, const ScriptContext& context, Vec4& result, std::string& error);
        bool evaluate_source(const std::string& name, const std::string& source, const ScriptContext& context, Vec4& result, std::string& error);
        bool set_project_root(const std::string& project_root, std::string& error);
        const std::string& last_log() const;

    private:
        struct CachedChunk
        {
            std::int64_t write_time = 0;
            std::uint64_t size = 0;
            int reference = 0;
        };

        static int setup_state(lua_State* L);
        static int log_callback(lua_State* L);
        bool call_evaluate(const std::string& name, const ScriptContext& context, Vec4& result, std::string& error, int handler);
        bool read_result(const std::string& name, Vec4& result, std::string& error, int index);
        void publish_context(const ScriptContext& context);
        void push_context(const ScriptContext& context);
        void append_log(const std::string& line);

        lua_State* state_ = nullptr;
        std::string project_root_;
        std::string last_log_;
        std::map<std::string, CachedChunk> cache_;
    };
} // namespace psl
