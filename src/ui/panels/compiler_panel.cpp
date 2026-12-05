#include "app/app.h"
#include "imgui.h"
#include "panels.h"

#include <algorithm>
#include <string>
#include <vector>

namespace psl
{
    namespace
    {
        void draw_problems_tab(App& app, const std::vector<App::Problem>& problems)
        {
            int errors = 0;
            int warnings = 0;
            for (const App::Problem& problem : problems)
            {
                if (problem.severity == App::ProblemSeverity::Error)
                {
                    ++errors;
                }
                else if (problem.severity == App::ProblemSeverity::Warning)
                {
                    ++warnings;
                }
            }
            ImGui::AlignTextToFramePadding();
            if (problems.empty())
            {
                ImGui::TextColored(ImVec4(0.55f, 0.85f, 0.58f, 1.0f), "No problems");
            }
            else if (errors > 0 && warnings > 0)
            {
                ImGui::TextColored(
                    ImVec4(1.0f, 0.62f, 0.38f, 1.0f), "%d error%s, %d warning%s", errors, errors == 1 ? "" : "s", warnings, warnings == 1 ? "" : "s");
            }
            else if (errors > 0)
            {
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.38f, 1.0f), "%d error%s", errors, errors == 1 ? "" : "s");
            }
            else
            {
                ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.30f, 1.0f), "%d warning%s", warnings, warnings == 1 ? "" : "s");
            }
            ImGui::SameLine();
            if (ImGui::Button("Copy all"))
            {
                std::string text;
                for (const App::Problem& problem : problems)
                {
                    text += problem.source;
                    if (!problem.path.empty())
                    {
                        text += " " + problem.path;
                        if (problem.line > 0)
                        {
                            text += ":" + std::to_string(problem.line);
                            if (problem.column > 0)
                            {
                                text += ":" + std::to_string(problem.column);
                            }
                        }
                    }
                    text += ": " + problem.message + "\n";
                }
                ImGui::SetClipboardText(text.c_str());
            }
            ImGui::BeginChild("##problems", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
            ImGui::SetScrollX(0.0f);
            if (problems.empty())
            {
                ImGui::TextDisabled("No problems.");
            }
            for (int index = 0; index < static_cast<int>(problems.size()); ++index)
            {
                const App::Problem& problem = problems[index];
                const char marker = problem.severity == App::ProblemSeverity::Error ? 'E'
                    : problem.severity == App::ProblemSeverity::Warning             ? 'W'
                                                                                    : 'I';
                std::string header = std::string("[") + marker + "] " + problem.source;
                if (!problem.path.empty())
                {
                    header += "  " + file_name(problem.path);
                    if (problem.line > 0)
                    {
                        header += ":" + std::to_string(problem.line);
                    }
                }
                const ImVec4 color = problem.severity == App::ProblemSeverity::Error ? ImVec4(1.0f, 0.45f, 0.38f, 1.0f)
                    : problem.severity == App::ProblemSeverity::Warning              ? ImVec4(1.0f, 0.78f, 0.30f, 1.0f)
                                                                                     : ImVec4(0.62f, 0.78f, 1.0f, 1.0f);
                ImGui::PushID(index);
                ImGui::PushStyleColor(ImGuiCol_Text, color);
                if (ImGui::Selectable(header.c_str()))
                {
                    if (!problem.path.empty())
                    {
                        app.open_source_at(problem.path, std::max(1, problem.line), std::max(1, problem.column));
                    }
                    else
                    {
                        app.status = problem.message;
                    }
                }
                ImGui::PopStyleColor();
                if (ImGui::BeginPopupContextItem("##problem_menu"))
                {
                    if (!problem.path.empty())
                    {
                        if (ImGui::MenuItem("Quick edit in PSL"))
                        {
                            app.open_source_at(problem.path, std::max(1, problem.line), std::max(1, problem.column));
                        }
                        if (ImGui::MenuItem("Open in external editor"))
                        {
                            app.open_source_external(problem.path, std::max(1, problem.line), std::max(1, problem.column));
                        }
                        if (ImGui::MenuItem("Reveal in Explorer"))
                        {
                            app.reveal_in_explorer(problem.path);
                        }
                        if (ImGui::MenuItem("Copy path"))
                        {
                            ImGui::SetClipboardText(problem.path.c_str());
                        }
                        ImGui::Separator();
                    }
                    if (ImGui::MenuItem("Copy error"))
                    {
                        std::string text = problem.source;
                        if (!problem.path.empty())
                        {
                            text += " " + problem.path;
                            if (problem.line > 0)
                            {
                                text += ":" + std::to_string(problem.line);
                                if (problem.column > 0)
                                {
                                    text += ":" + std::to_string(problem.column);
                                }
                            }
                        }
                        text += ": " + problem.message;
                        ImGui::SetClipboardText(text.c_str());
                    }
                    ImGui::EndPopup();
                }
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.78f, 0.80f, 0.84f, 1.0f));
                ImGui::TextWrapped("%s", problem.message.c_str());
                ImGui::PopStyleColor();
                ImGui::Separator();
                ImGui::PopID();
            }
            ImGui::EndChild();
        }
    } // namespace

    void draw_compiler_panel(PanelContext& context)
    {
        draw_problems_tab(context.app, context.problems);
    }
} // namespace psl