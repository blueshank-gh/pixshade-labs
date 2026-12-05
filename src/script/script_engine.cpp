#include "script_engine.h"

#include "data/util.h"

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

namespace psl
{
    namespace fs = std::filesystem;

    namespace
    {
        constexpr int kInstructionLimit = 250000;
        constexpr std::size_t kMaxLogBytes = 64 * 1024;

        int traceback_handler(lua_State* L)
        {
            const char* message = lua_tostring(L, 1);
            luaL_traceback(L, L, message ? message : "(error object is not a string)", 1);
            return 1;
        }

        void instruction_hook(lua_State* L, lua_Debug*)
        {
            luaL_error(L, "script exceeded the instruction limit (%d instructions)", kInstructionLimit);
        }

        std::string lua_error_message(lua_State* L)
        {
            std::size_t length = 0;
            const char* text = lua_tolstring(L, -1, &length);
            if (!text)
            {
                return "unknown Lua error";
            }
            return std::string(text, length);
        }
    } // namespace

    ScriptEngine::~ScriptEngine()
    {
        shutdown();
    }

    bool ScriptEngine::initialize(const std::string& project_root, std::string& error)
    {
        shutdown();
        if (!set_project_root(project_root, error))
        {
            return false;
        }

        state_ = luaL_newstate();
        if (!state_)
        {
            error = "could not create a Lua state";
            return false;
        }

        lua_pushcfunction(state_, traceback_handler);
        int handler = lua_gettop(state_);
        lua_pushlightuserdata(state_, this);
        lua_pushcclosure(state_, &ScriptEngine::setup_state, 1);
        int status = lua_pcall(state_, 0, 0, handler);
        if (status != LUA_OK)
        {
            error = "could not initialize the script engine: " + lua_error_message(state_);
            lua_settop(state_, 0);
            lua_close(state_);
            state_ = nullptr;
            return false;
        }

        lua_settop(state_, 0);
        last_log_.clear();
        return true;
    }

    void ScriptEngine::shutdown()
    {
        if (state_)
        {
            cache_.clear();
            lua_close(state_);
            state_ = nullptr;
        }
        cache_.clear();
        project_root_.clear();
        last_log_.clear();
    }

    bool ScriptEngine::set_project_root(const std::string& project_root, std::string& error)
    {
        error.clear();
        if (project_root.empty())
        {
            project_root_.clear();
            return true;
        }

        std::error_code code;
        fs::path root = fs::weakly_canonical(fs::path(project_root), code);
        if (code)
        {
            root = fs::absolute(fs::path(project_root), code);
        }
        if (code)
        {
            error = "could not resolve the project root: " + project_root;
            return false;
        }

        project_root_ = root.string();
        return true;
    }

    bool ScriptEngine::evaluate_file(const std::string& path, const ScriptContext& context, Vec4& result, std::string& error)
    {
        result = Vec4{};
        last_log_.clear();
        if (!state_)
        {
            error = path + ": script engine is not initialized";
            return false;
        }
        if (path.empty())
        {
            error = "script path is empty";
            return false;
        }

        std::error_code code;
        fs::path requested = fs::path(path);
        if (!requested.is_absolute() && !project_root_.empty())
        {
            requested = fs::path(project_root_) / requested;
        }

        fs::path resolved = fs::weakly_canonical(requested, code);
        if (code)
        {
            resolved = fs::absolute(requested, code);
        }
        if (code)
        {
            resolved = requested;
        }
        std::string display = resolved.string();
        std::string key = normalized_path(display);

        if (!fs::is_regular_file(resolved, code) || code)
        {
            cache_.erase(key);
            error = display + ": script file does not exist";
            return false;
        }

        fs::file_time_type write_time = fs::last_write_time(resolved, code);
        if (code)
        {
            error = display + ": could not read the script timestamp";
            return false;
        }
        std::uintmax_t file_size = fs::file_size(resolved, code);
        if (code)
        {
            error = display + ": could not read the script size";
            return false;
        }

        std::int64_t stamp_time = static_cast<std::int64_t>(write_time.time_since_epoch().count());
        std::uint64_t stamp_size = static_cast<std::uint64_t>(file_size);

        int base = lua_gettop(state_);
        lua_pushcfunction(state_, traceback_handler);
        int handler = lua_gettop(state_);

        int reference = LUA_NOREF;
        auto cached = cache_.find(key);
        if (cached != cache_.end() && cached->second.write_time == stamp_time && cached->second.size == stamp_size)
        {
            reference = cached->second.reference;
        }
        else
        {
            if (cached != cache_.end())
            {
                luaL_unref(state_, LUA_REGISTRYINDEX, cached->second.reference);
                cache_.erase(cached);
            }

            std::string source;
            std::string read_error;
            if (!read_text_file(display, source, read_error))
            {
                error = display + ": " + read_error;
                lua_settop(state_, base);
                return false;
            }
            if (source.size() >= 3 && static_cast<unsigned char>(source[0]) == 0xEFu && static_cast<unsigned char>(source[1]) == 0xBBu
                && static_cast<unsigned char>(source[2]) == 0xBFu)
            {
                source.erase(0, 3);
            }

            std::string chunk_name = "@" + display;
            int status = luaL_loadbufferx(state_, source.data(), source.size(), chunk_name.c_str(), "t");
            if (status != LUA_OK)
            {
                error = display + ": " + lua_error_message(state_);
                lua_settop(state_, base);
                return false;
            }

            reference = luaL_ref(state_, LUA_REGISTRYINDEX);
            CachedChunk entry;
            entry.write_time = stamp_time;
            entry.size = stamp_size;
            entry.reference = reference;
            cache_[key] = entry;
        }

        lua_pushnil(state_);
        lua_setglobal(state_, "evaluate");
        publish_context(context);
        lua_rawgeti(state_, LUA_REGISTRYINDEX, reference);
        lua_sethook(state_, instruction_hook, LUA_MASKCOUNT, kInstructionLimit);
        int status = lua_pcall(state_, 0, 0, handler);
        if (status != LUA_OK)
        {
            lua_sethook(state_, nullptr, 0, 0);
            error = display + ": " + lua_error_message(state_);
            lua_settop(state_, base);
            return false;
        }

        bool ok = call_evaluate(display, context, result, error, handler);
        lua_sethook(state_, nullptr, 0, 0);
        lua_settop(state_, base);
        return ok;
    }

    bool ScriptEngine::evaluate_source(
        const std::string& name, const std::string& source, const ScriptContext& context, Vec4& result, std::string& error)
    {
        result = Vec4{};
        last_log_.clear();
        std::string label = name.empty() ? std::string("script") : name;
        if (!state_)
        {
            error = label + ": script engine is not initialized";
            return false;
        }

        int base = lua_gettop(state_);
        lua_pushcfunction(state_, traceback_handler);
        int handler = lua_gettop(state_);

        std::string cleaned = source;
        if (cleaned.size() >= 3 && static_cast<unsigned char>(cleaned[0]) == 0xEFu && static_cast<unsigned char>(cleaned[1]) == 0xBBu
            && static_cast<unsigned char>(cleaned[2]) == 0xBFu)
        {
            cleaned.erase(0, 3);
        }
        int status = luaL_loadbufferx(state_, cleaned.data(), cleaned.size(), label.c_str(), "t");
        if (status != LUA_OK)
        {
            error = label + ": " + lua_error_message(state_);
            lua_settop(state_, base);
            return false;
        }

        lua_pushnil(state_);
        lua_setglobal(state_, "evaluate");
        publish_context(context);
        lua_sethook(state_, instruction_hook, LUA_MASKCOUNT, kInstructionLimit);
        status = lua_pcall(state_, 0, 0, handler);
        if (status != LUA_OK)
        {
            lua_sethook(state_, nullptr, 0, 0);
            error = label + ": " + lua_error_message(state_);
            lua_settop(state_, base);
            return false;
        }

        bool ok = call_evaluate(label, context, result, error, handler);
        lua_sethook(state_, nullptr, 0, 0);
        lua_settop(state_, base);
        return ok;
    }

    bool ScriptEngine::call_evaluate(const std::string& name, const ScriptContext& context, Vec4& result, std::string& error, int handler)
    {
        lua_State* L = state_;
        publish_context(context);

        lua_getglobal(L, "evaluate");
        if (!lua_isfunction(L, -1))
        {
            lua_pop(L, 1);
            error = name + ": script must define a global function evaluate(ctx)";
            return false;
        }

        push_context(context);
        int status = lua_pcall(L, 1, 1, handler);
        if (status != LUA_OK)
        {
            error = name + ": " + lua_error_message(L);
            return false;
        }

        return read_result(name, result, error, lua_gettop(L));
    }

    bool ScriptEngine::read_result(const std::string& name, Vec4& result, std::string& error, int index)
    {
        lua_State* L = state_;
        int type = lua_type(L, index);
        if (type == LUA_TNUMBER)
        {
            result = Vec4(static_cast<float>(lua_tonumber(L, index)), 0.0f, 0.0f, 0.0f);
            return true;
        }

        if (type != LUA_TTABLE)
        {
            error = name + ": evaluate must return a number or a table, got " + luaL_typename(L, index);
            return false;
        }

        float* components[] = { &result.x, &result.y, &result.z, &result.w };
        const char* keys[] = { "x", "y", "z", "w" };
        for (int i = 0; i < 4; ++i)
        {
            lua_getfield(L, index, keys[i]);
            if (lua_isnil(L, -1))
            {
                lua_pop(L, 1);
                continue;
            }
            if (lua_type(L, -1) != LUA_TNUMBER)
            {
                lua_pop(L, 1);
                error = name + ": evaluate result field '" + std::string(keys[i]) + "' must be a number";
                return false;
            }
            lua_Number value = lua_tonumber(L, -1);
            lua_pop(L, 1);
            *components[i] = static_cast<float>(value);
        }
        return true;
    }

    void ScriptEngine::publish_context(const ScriptContext& context)
    {
        lua_State* L = state_;
        lua_getglobal(L, "psl");
        if (!lua_istable(L, -1))
        {
            lua_pop(L, 1);
            return;
        }

        lua_pushnumber(L, context.time);
        lua_setfield(L, -2, "time");
        lua_pushnumber(L, context.delta);
        lua_setfield(L, -2, "delta");
        lua_pushinteger(L, static_cast<lua_Integer>(context.frame));
        lua_setfield(L, -2, "frame");
        lua_createtable(L, 0, 3);
        lua_pushnumber(L, static_cast<lua_Number>(context.eye.x));
        lua_setfield(L, -2, "x");
        lua_pushnumber(L, static_cast<lua_Number>(context.eye.y));
        lua_setfield(L, -2, "y");
        lua_pushnumber(L, static_cast<lua_Number>(context.eye.z));
        lua_setfield(L, -2, "z");
        lua_setfield(L, -2, "eye");
        const char* input_keys[] = { "a", "b", "c", "d" };
        lua_createtable(L, 4, 4);
        for (int index = 0; index < 4; ++index)
        {
            lua_pushnumber(L, static_cast<lua_Number>(context.inputs[index]));
            lua_rawseti(L, -2, index + 1);
            lua_pushnumber(L, static_cast<lua_Number>(context.inputs[index]));
            lua_setfield(L, -2, input_keys[index]);
        }
        lua_setfield(L, -2, "inputs");
        lua_pop(L, 1);
    }

    void ScriptEngine::push_context(const ScriptContext& context)
    {
        lua_State* L = state_;
        lua_createtable(L, 0, 5);
        lua_pushnumber(L, context.time);
        lua_setfield(L, -2, "time");
        lua_pushnumber(L, context.delta);
        lua_setfield(L, -2, "delta");
        lua_pushinteger(L, static_cast<lua_Integer>(context.frame));
        lua_setfield(L, -2, "frame");
        lua_createtable(L, 0, 3);
        lua_pushnumber(L, static_cast<lua_Number>(context.eye.x));
        lua_setfield(L, -2, "x");
        lua_pushnumber(L, static_cast<lua_Number>(context.eye.y));
        lua_setfield(L, -2, "y");
        lua_pushnumber(L, static_cast<lua_Number>(context.eye.z));
        lua_setfield(L, -2, "z");
        lua_setfield(L, -2, "eye");
        const char* input_keys[] = { "a", "b", "c", "d" };
        lua_createtable(L, 4, 4);
        for (int index = 0; index < 4; ++index)
        {
            lua_pushnumber(L, static_cast<lua_Number>(context.inputs[index]));
            lua_rawseti(L, -2, index + 1);
            lua_pushnumber(L, static_cast<lua_Number>(context.inputs[index]));
            lua_setfield(L, -2, input_keys[index]);
        }
        lua_setfield(L, -2, "inputs");
        for (int index = 0; index < 4; ++index)
        {
            lua_pushnumber(L, static_cast<lua_Number>(context.inputs[index]));
            lua_setfield(L, -2, input_keys[index]);
        }
    }

    int ScriptEngine::setup_state(lua_State* L)
    {
        ScriptEngine* engine = static_cast<ScriptEngine*>(lua_touserdata(L, lua_upvalueindex(1)));

        luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
        lua_pop(L, 1);

        const char* blocked[] = { LUA_GNAME, "dofile", "loadfile", "load", "collectgarbage" };
        for (const char* name : blocked)
        {
            lua_pushnil(L);
            lua_setglobal(L, name);
        }

        luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
        lua_pop(L, 1);
        luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
        lua_pop(L, 1);
        luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
        lua_pop(L, 1);
        luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
        lua_pop(L, 1);

        lua_createtable(L, 0, 5);
        lua_pushnumber(L, 0.0);
        lua_setfield(L, -2, "time");
        lua_pushnumber(L, 0.0);
        lua_setfield(L, -2, "delta");
        lua_pushinteger(L, 0);
        lua_setfield(L, -2, "frame");
        lua_createtable(L, 0, 3);
        lua_pushnumber(L, 0.0);
        lua_setfield(L, -2, "x");
        lua_pushnumber(L, 0.0);
        lua_setfield(L, -2, "y");
        lua_pushnumber(L, 0.0);
        lua_setfield(L, -2, "z");
        lua_setfield(L, -2, "eye");
        const char* input_keys[] = { "a", "b", "c", "d" };
        lua_createtable(L, 4, 4);
        for (int index = 0; index < 4; ++index)
        {
            lua_pushnumber(L, 0.0);
            lua_rawseti(L, -2, index + 1);
            lua_pushnumber(L, 0.0);
            lua_setfield(L, -2, input_keys[index]);
        }
        lua_setfield(L, -2, "inputs");
        lua_pushlightuserdata(L, engine);
        lua_pushcclosure(L, &ScriptEngine::log_callback, 1);
        lua_setfield(L, -2, "log");
        lua_setglobal(L, "psl");
        return 0;
    }

    int ScriptEngine::log_callback(lua_State* L)
    {
        ScriptEngine* engine = static_cast<ScriptEngine*>(lua_touserdata(L, lua_upvalueindex(1)));
        int count = lua_gettop(L);
        if (count <= 0)
        {
            return 0;
        }

        luaL_checkstack(L, count, "too many arguments to psl.log");
        for (int i = 1; i <= count; ++i)
        {
            luaL_tolstring(L, i, nullptr);
        }

        if (!engine)
        {
            return 0;
        }

        try
        {
            std::string line;
            for (int i = 0; i < count; ++i)
            {
                std::size_t length = 0;
                const char* text = lua_tolstring(L, count + 1 + i, &length);
                if (i > 0)
                {
                    line.push_back(' ');
                }
                if (text)
                {
                    line.append(text, length);
                }
            }
            engine->append_log(line);
        }
        catch (...)
        {
        }

        return 0;
    }

    void ScriptEngine::append_log(const std::string& line)
    {
        const std::size_t needed = line.size() + 1;
        if (needed >= kMaxLogBytes)
        {
            last_log_.assign(line, line.size() - (kMaxLogBytes - 1), kMaxLogBytes - 1);
            last_log_.push_back('\n');
            return;
        }
        if (last_log_.size() + needed > kMaxLogBytes)
        {
            last_log_.erase(0, last_log_.size() - (kMaxLogBytes - needed));
        }
        last_log_ += line;
        last_log_.push_back('\n');
    }

    const std::string& ScriptEngine::last_log() const
    {
        return last_log_;
    }
} // namespace psl
