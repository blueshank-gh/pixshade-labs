#include "app_internal.h"

#include <algorithm>
#include <filesystem>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace psl
{
    using namespace app_detail;

    std::vector<App::Diagnostic> App::compile_diagnostics() const
    {
        std::vector<Diagnostic> diagnostics;
        static const std::regex pattern(R"(^\s*(.+?)\(\s*(\d+)\s*,\s*(\d+)(?:\s*-\s*\d+)?\s*\)\s*:\s*(.*)$)");
        auto parse_block = [&](const std::string& text, const std::string& shader, const std::string& source_path) {
            std::istringstream stream(text);
            std::string line;
            while (std::getline(stream, line))
            {
                if (!line.empty() && line.back() == '\r')
                {
                    line.pop_back();
                }
                std::smatch match;
                if (!std::regex_match(line, match, pattern))
                {
                    continue;
                }
                Diagnostic diagnostic;
                diagnostic.shader = shader;
                diagnostic.path = trim_string(match[1].str());
                if (diagnostic.path.size() >= 2 && diagnostic.path.front() == '"' && diagnostic.path.back() == '"')
                {
                    diagnostic.path = diagnostic.path.substr(1, diagnostic.path.size() - 2);
                }
                diagnostic.message = trim_string(match[4].str());
                try
                {
                    diagnostic.line = std::stoi(match[2].str());
                    diagnostic.column = std::stoi(match[3].str());
                }
                catch (...)
                {
                    continue;
                }
                if (!diagnostic.path.empty() && !std::filesystem::path(diagnostic.path).is_absolute())
                {
                    std::string resolved = project.resolve(diagnostic.path);
                    if (file_exists(resolved))
                    {
                        diagnostic.path = resolved;
                    }
                    else if (!source_path.empty())
                    {
                        std::string beside_source = path_join(parent_path(source_path), diagnostic.path);
                        if (file_exists(beside_source))
                        {
                            diagnostic.path = beside_source;
                        }
                    }
                }
                diagnostics.push_back(std::move(diagnostic));
            }
        };
        std::set<std::string> visited;
        for (const std::string& name : { ps_name, vs_name })
        {
            if (name.empty() || !visited.insert(name).second)
            {
                continue;
            }
            const ShaderEntry* entry = library.find(name);
            if (!entry || entry->error.empty())
            {
                continue;
            }
            parse_block(entry->error, name, entry->path);
        }
        if (diagnostics.empty() && !compile_error.empty())
        {
            parse_block(compile_error, last_compile_name, std::string());
        }
        return diagnostics;
    }

    std::vector<App::Problem> App::collect_problems() const
    {
        std::vector<Problem> problems;
        std::set<std::string> seen;

        auto add_problem = [&](ProblemSeverity severity, const std::string& source, const std::string& path, int line, int column,
                               const std::string& message, const std::string& detail) {
            if (message.empty())
            {
                return;
            }
            const std::string key = std::to_string(static_cast<int>(severity)) + "|" + source + "|" + path + "|" + std::to_string(line) + "|"
                + std::to_string(column) + "|" + message;
            if (!seen.insert(key).second)
            {
                return;
            }
            Problem problem;
            problem.severity = severity;
            problem.source = source;
            problem.path = path;
            problem.line = line;
            problem.column = column;
            problem.message = message;
            problem.detail = detail;
            problems.push_back(std::move(problem));
        };

        auto split_lines = [](const std::string& text) {
            std::vector<std::string> lines;
            std::istringstream stream(text);
            std::string line;
            while (std::getline(stream, line))
            {
                if (!line.empty() && line.back() == '\r')
                {
                    line.pop_back();
                }
                if (!line.empty())
                {
                    lines.push_back(line);
                }
            }
            return lines;
        };

        const std::vector<Diagnostic> shader_diagnostics = compile_diagnostics();
        for (const Diagnostic& diagnostic : shader_diagnostics)
        {
            const ProblemSeverity severity = lowercase(diagnostic.message).find("warning") != std::string::npos ? ProblemSeverity::Warning
                                                                                                                : ProblemSeverity::Error;
            add_problem(severity, "shader", diagnostic.path, diagnostic.line, diagnostic.column, diagnostic.message, diagnostic.shader);
        }
        if (shader_diagnostics.empty() && !compile_error.empty())
        {
            for (const std::string& line : split_lines(compile_error))
            {
                const ProblemSeverity severity = lowercase(line).find("warning") != std::string::npos ? ProblemSeverity::Warning
                                                                                                      : ProblemSeverity::Error;
                add_problem(severity, "shader", std::string(), 0, 0, line, compile_error);
            }
        }

        static const std::regex lua_error_pattern(R"(([A-Za-z]:[\\/][^:]+?\.lua):(\d+):\s*(.*))", std::regex::icase);
        for (const std::string& line : split_lines(workflow_error))
        {
            bool handled = false;
            std::smatch match;
            if (std::regex_search(line, match, lua_error_pattern))
            {
                int line_number = 0;
                try
                {
                    line_number = std::stoi(match[2].str());
                }
                catch (const std::exception&)
                {
                    line_number = 0;
                }
                add_problem(ProblemSeverity::Error, "lua", match[1].str(), line_number, 0, match[3].str(), line);
                handled = true;
            }
            if (!handled)
            {
                const std::string marker = ".lua:";
                const std::size_t lua_pos = line.rfind(marker);
                if (lua_pos != std::string::npos)
                {
                    const std::size_t path_start = line.rfind(": ", lua_pos);
                    if (path_start != std::string::npos)
                    {
                        std::string path = line.substr(path_start + 2, lua_pos + marker.size() - 1 - (path_start + 2));
                        if (!path.empty() && path.front() == '"')
                        {
                            path.erase(0, 1);
                        }
                        if (!path.empty() && path.back() == '"')
                        {
                            path.pop_back();
                        }
                        const std::size_t cursor = lua_pos + marker.size();
                        const std::size_t line_end = line.find(':', cursor);
                        if (!path.empty() && line_end != std::string::npos)
                        {
                            int line_number = 0;
                            try
                            {
                                line_number = std::stoi(line.substr(cursor, line_end - cursor));
                            }
                            catch (const std::exception&)
                            {
                                line_number = 0;
                            }
                            std::string message = line.substr(line_end + 1);
                            while (!message.empty() && (message.front() == ' ' || message.front() == '\t'))
                            {
                                message.erase(0, 1);
                            }
                            add_problem(ProblemSeverity::Error, "lua", path, line_number, 0, message, line);
                            handled = true;
                        }
                    }
                }
            }
            if (!handled)
            {
                const std::string lowered = lowercase(line);
                const std::string source = lowered.find("graph") != std::string::npos ? "graph" : "workflow";
                add_problem(ProblemSeverity::Error, source, std::string(), 0, 0, line, workflow_error);
            }
        }

        if (!project_error.empty())
        {
            add_problem(ProblemSeverity::Error, "project", std::string(), 0, 0, project_error, project_error);
        }
        for (const std::string& warning : explorer.errors)
        {
            add_problem(ProblemSeverity::Warning, "explorer", std::string(), 0, 0, warning, warning);
        }

        std::stable_sort(problems.begin(), problems.end(), [](const Problem& left, const Problem& right) {
            if (left.severity != right.severity)
            {
                return static_cast<int>(left.severity) < static_cast<int>(right.severity);
            }
            if (left.source != right.source)
            {
                return left.source < right.source;
            }
            if (left.path != right.path)
            {
                return left.path < right.path;
            }
            if (left.line != right.line)
            {
                return left.line < right.line;
            }
            return left.message < right.message;
        });
        return problems;
    }

    std::string App::resolve_source_path(const std::string& path) const
    {
        if (path.empty())
        {
            return {};
        }
        if (file_exists(path))
        {
            return path;
        }
        if (!std::filesystem::path(path).is_absolute())
        {
            std::string candidate = project.resolve(path);
            if (file_exists(candidate))
            {
                return candidate;
            }
        }
        std::vector<std::string> parts;
        for (const std::filesystem::path& part : std::filesystem::path(path))
        {
            parts.push_back(part.string());
        }
        for (std::size_t start = 1; start < parts.size(); ++start)
        {
            std::filesystem::path suffix;
            for (std::size_t index = start; index < parts.size(); ++index)
            {
                suffix /= parts[index];
            }
            const std::string candidate = (std::filesystem::path(project.root()) / suffix).string();
            if (file_exists(candidate))
            {
                return candidate;
            }
        }
        return {};
    }

    void App::sync_editor_diagnostics()
    {
        std::vector<EditorDiagnostic> converted;
        std::set<std::string> seen;
        std::string signature;
        for (const Problem& problem : collect_problems())
        {
            if (problem.path.empty() || problem.line <= 0)
            {
                continue;
            }
            const std::string resolved = resolve_source_path(problem.path);
            if (resolved.empty())
            {
                continue;
            }
            const int line = std::max(problem.line, 1);
            const int column = std::max(problem.column, 1);
            const std::string key = normalized_path(resolved) + "|" + std::to_string(line) + "|" + std::to_string(column) + "|" + problem.message;
            if (!seen.insert(key).second)
            {
                continue;
            }
            signature += key + "\n";
            EditorDiagnostic entry;
            entry.path = resolved;
            entry.line = line;
            entry.column = column;
            entry.message = problem.message;
            converted.push_back(std::move(entry));
        }
        if (signature == editor_diagnostics_signature)
        {
            return;
        }
        editor_diagnostics_signature = signature;
        editor.set_diagnostics(converted);
    }
} // namespace psl