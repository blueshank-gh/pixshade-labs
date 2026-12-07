#include "editor_tabs.h"

#include "TextEditor.h"
#include "data/util.h"
#include "imgui.h"

#include <algorithm>
#include <cfloat>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace psl
{
    namespace
    {
        constexpr std::size_t kMaxFileSize = 2u * 1024u * 1024u;

        std::string file_extension(const std::string& path)
        {
            return lowercase(std::filesystem::path(path).extension().string());
        }

        void apply_language(TextEditor& editor, const std::string& language)
        {
            if (language == "HLSL")
            {
                editor.SetLanguageDefinition(TextEditor::LanguageDefinition::HLSL());
            }
            else if (language == "Lua")
            {
                editor.SetLanguageDefinition(TextEditor::LanguageDefinition::Lua());
            }
            else if (language == "C++")
            {
                editor.SetLanguageDefinition(TextEditor::LanguageDefinition::CPlusPlus());
            }
        }

        std::string marker_message(const std::string& message)
        {
            return message.empty() ? std::string("error") : message;
        }
    } // namespace

    struct EditorTabs::Tab
    {
        std::unique_ptr<TextEditor> editor;
        std::string path;
        std::string normalized;
        std::string display;
        std::string language;
        std::map<int, std::string> markers;
        int id = 0;
        bool dirty = false;
        bool close_flag = true;
    };

    EditorTabs::EditorTabs() = default;

    EditorTabs::~EditorTabs() = default;

    void EditorTabs::clear()
    {
        tabs_.clear();
        markers_.clear();
        saved_paths_.clear();
        error_.clear();
        close_error_.clear();
        active_ = -1;
        pending_close_ = -1;
        visible_ = false;
        focused_ = false;
        window_open_ = false;
        focus_requested_ = false;
        select_requested_ = false;
    }

    void EditorTabs::set_project_root(const std::string& root)
    {
        project_root_ = root;
    }

    bool EditorTabs::is_text_file(const std::string& path)
    {
        std::string extension = file_extension(path);
        return extension == ".hlsl" || extension == ".hlsli" || extension == ".fx" || extension == ".h" || extension == ".hpp" || extension == ".c"
            || extension == ".cpp" || extension == ".cc" || extension == ".lua" || extension == ".json" || extension == ".md" || extension == ".txt"
            || extension == ".ini" || extension == ".asm";
    }

    std::string EditorTabs::language_for_path(const std::string& path)
    {
        std::string extension = file_extension(path);
        if (extension == ".hlsl" || extension == ".hlsli" || extension == ".fx")
        {
            return "HLSL";
        }
        if (extension == ".lua")
        {
            return "Lua";
        }
        if (extension == ".c" || extension == ".cpp" || extension == ".h" || extension == ".hpp" || extension == ".cc")
        {
            return "C++";
        }
        return {};
    }

    int EditorTabs::find_tab(const std::string& normalized) const
    {
        for (int index = 0; index < static_cast<int>(tabs_.size()); ++index)
        {
            if (tabs_[index]->normalized == normalized)
            {
                return index;
            }
        }
        return -1;
    }

    bool EditorTabs::open(const std::string& path, std::string& error)
    {
        error.clear();
        if (path.empty())
        {
            error = "no file path was provided";
            return false;
        }

        std::string absolute = absolute_path(path);
        std::string normalized = normalized_path(absolute);
        int existing = find_tab(normalized);
        if (existing >= 0)
        {
            active_ = existing;
            visible_ = true;
            window_open_ = true;
            focus_requested_ = true;
            select_requested_ = true;
            return true;
        }

        std::error_code size_error;
        std::uintmax_t size = std::filesystem::file_size(std::filesystem::path(absolute), size_error);
        if (!size_error && size > kMaxFileSize)
        {
            error = "file is larger than 2 MB: " + file_name(absolute);
            return false;
        }

        std::string text;
        if (!read_text_file(absolute, text, error))
        {
            return false;
        }
        if (text.size() > kMaxFileSize)
        {
            error = "file is larger than 2 MB: " + file_name(absolute);
            return false;
        }
        if (text.find('\0') != std::string::npos)
        {
            error = "file contains NUL bytes: " + file_name(absolute);
            return false;
        }

        std::unique_ptr<Tab> tab = std::make_unique<Tab>();
        tab->id = next_tab_id_++;
        tab->path = absolute;
        tab->normalized = normalized;
        tab->display = file_name(absolute);
        tab->language = language_for_path(absolute);
        tab->editor = std::make_unique<TextEditor>();
        tab->editor->SetPalette(TextEditor::GetDarkPalette());
        apply_language(*tab->editor, tab->language);
        tab->editor->SetText(text);

        auto stored = markers_.find(normalized);
        if (stored != markers_.end())
        {
            tab->markers = stored->second;
            tab->editor->SetErrorMarkers(tab->markers);
        }

        tabs_.push_back(std::move(tab));
        active_ = static_cast<int>(tabs_.size()) - 1;
        visible_ = true;
        window_open_ = true;
        focus_requested_ = true;
        select_requested_ = true;
        error_.clear();
        return true;
    }

    bool EditorTabs::open_at(const std::string& path, int line, int column, std::string& error)
    {
        if (!open(path, error))
        {
            return false;
        }

        std::string normalized = normalized_path(absolute_path(path));
        int index = find_tab(normalized);
        if (index < 0)
        {
            error = "could not open " + path;
            return false;
        }

        line = std::max(line, 1);
        column = std::max(column, 1);
        active_ = index;
        tabs_[index]->editor->SetCursorPosition(TextEditor::Coordinates(line - 1, column - 1));
        visible_ = true;
        window_open_ = true;
        focus_requested_ = true;
        select_requested_ = true;
        return true;
    }

    void EditorTabs::close_active()
    {
        if (active_ < 0 || active_ >= static_cast<int>(tabs_.size()))
        {
            return;
        }
        request_close(active_);
    }

    bool EditorTabs::has_dirty() const
    {
        for (const std::unique_ptr<Tab>& tab : tabs_)
        {
            if (tab->dirty)
            {
                return true;
            }
        }
        return false;
    }

    bool EditorTabs::has_open_tabs() const
    {
        return !tabs_.empty();
    }

    bool EditorTabs::visible() const
    {
        return visible_;
    }

    bool EditorTabs::focused() const
    {
        return focused_;
    }

    void EditorTabs::set_visible(bool value)
    {
        visible_ = value;
        window_open_ = value;
        if (value)
        {
            focus_requested_ = true;
        }
    }

    void EditorTabs::toggle_visible()
    {
        if (visible_)
        {
            visible_ = false;
            window_open_ = false;
        }
        else
        {
            visible_ = true;
            window_open_ = true;
            focus_requested_ = true;
        }
    }

    void EditorTabs::focus_window()
    {
        visible_ = true;
        window_open_ = true;
        focus_requested_ = true;
    }

    bool EditorTabs::save_tab(int index, std::string* saved_path, std::string& error)
    {
        error.clear();
        if (index < 0 || index >= static_cast<int>(tabs_.size()))
        {
            error = "no active editor tab";
            return false;
        }

        Tab& tab = *tabs_[index];
        if (!write_text_file(tab.path, tab.editor->GetText(), error))
        {
            return false;
        }

        tab.dirty = false;
        saved_paths_.push_back(tab.path);
        if (saved_path)
        {
            *saved_path = tab.path;
        }
        return true;
    }

    bool EditorTabs::save_active(std::string* saved_path, std::string& error)
    {
        if (!save_tab(active_, saved_path, error))
        {
            error_ = error;
            return false;
        }
        error_.clear();
        return true;
    }

    bool EditorTabs::save_all(std::vector<std::string>& saved_paths, std::string& error)
    {
        error.clear();
        bool ok = true;
        for (int index = 0; index < static_cast<int>(tabs_.size()); ++index)
        {
            if (!tabs_[index]->dirty)
            {
                continue;
            }
            std::string path;
            std::string tab_error;
            if (!save_tab(index, &path, tab_error))
            {
                if (ok)
                {
                    error = tab_error;
                }
                ok = false;
                continue;
            }
            saved_paths.push_back(path);
        }
        if (!ok)
        {
            error_ = error;
        }
        else
        {
            error_.clear();
        }
        return ok;
    }

    std::vector<std::string> EditorTabs::take_saved_paths()
    {
        std::vector<std::string> result;
        result.swap(saved_paths_);
        return result;
    }

    void EditorTabs::set_diagnostics(const std::vector<EditorDiagnostic>& diagnostics)
    {
        markers_.clear();
        for (const EditorDiagnostic& diagnostic : diagnostics)
        {
            if (diagnostic.path.empty())
            {
                continue;
            }
            std::string normalized = normalized_path(diagnostic.path);
            int line = std::max(diagnostic.line, 1);
            auto& lines = markers_[normalized];
            auto existing = lines.find(line);
            std::string message = marker_message(diagnostic.message);
            if (existing == lines.end())
            {
                lines[line] = message;
            }
            else
            {
                existing->second += "\n" + message;
            }
        }

        for (std::unique_ptr<Tab>& tab : tabs_)
        {
            auto stored = markers_.find(tab->normalized);
            tab->markers = stored == markers_.end() ? std::map<int, std::string>() : stored->second;
            tab->editor->SetErrorMarkers(tab->markers);
        }
    }

    void EditorTabs::focus_path(const std::string& path)
    {
        int index = find_tab(normalized_path(absolute_path(path)));
        if (index < 0)
        {
            return;
        }
        active_ = index;
        visible_ = true;
        window_open_ = true;
        focus_requested_ = true;
        select_requested_ = true;
    }

    const std::string& EditorTabs::active_path() const
    {
        static const std::string empty;
        if (active_ < 0 || active_ >= static_cast<int>(tabs_.size()))
        {
            return empty;
        }
        return tabs_[active_]->path;
    }

    void EditorTabs::remove_tab(int index)
    {
        if (index < 0 || index >= static_cast<int>(tabs_.size()))
        {
            return;
        }
        bool was_active = index == active_;
        tabs_.erase(tabs_.begin() + index);
        if (tabs_.empty())
        {
            active_ = -1;
        }
        else if (was_active)
        {
            active_ = std::min(index, static_cast<int>(tabs_.size()) - 1);
        }
        else if (index < active_)
        {
            --active_;
        }
        if (pending_close_ == index)
        {
            pending_close_ = -1;
            close_error_.clear();
        }
        else if (pending_close_ > index)
        {
            --pending_close_;
        }
    }

    void EditorTabs::request_close(int index)
    {
        if (index < 0 || index >= static_cast<int>(tabs_.size()))
        {
            return;
        }
        Tab& tab = *tabs_[index];
        tab.close_flag = true;
        if (tab.dirty)
        {
            pending_close_ = index;
            close_error_.clear();
            return;
        }
        remove_tab(index);
    }

    void EditorTabs::draw_close_modal()
    {
        if (pending_close_ < 0)
        {
            return;
        }
        if (pending_close_ >= static_cast<int>(tabs_.size()))
        {
            pending_close_ = -1;
            close_error_.clear();
            return;
        }

        if (!ImGui::IsPopupOpen("Close Editor Tab"))
        {
            ImGui::OpenPopup("Close Editor Tab");
        }
        if (!ImGui::BeginPopupModal("Close Editor Tab", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            return;
        }

        const Tab& tab = *tabs_[pending_close_];
        ImGui::TextWrapped("Save changes to \"%s\" before closing?", tab.display.c_str());
        if (!close_error_.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.38f, 1.0f), "%s", close_error_.c_str());
        }
        ImGui::Spacing();
        if (ImGui::Button("Save", ImVec2(100.0f, 0.0f)))
        {
            int index = pending_close_;
            std::string saved_path;
            std::string error;
            if (save_tab(index, &saved_path, error))
            {
                pending_close_ = -1;
                close_error_.clear();
                remove_tab(index);
                ImGui::CloseCurrentPopup();
            }
            else
            {
                close_error_ = error;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Discard", ImVec2(100.0f, 0.0f)))
        {
            int index = pending_close_;
            pending_close_ = -1;
            close_error_.clear();
            remove_tab(index);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f)))
        {
            pending_close_ = -1;
            close_error_.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void EditorTabs::draw()
    {
        if (!visible_)
        {
            focused_ = false;
            return;
        }

        if (focus_requested_)
        {
            ImGui::SetNextWindowFocus();
            focus_requested_ = false;
        }
        ImGui::SetNextWindowSize(ImVec2(900.0f, 600.0f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(ImVec2(480.0f, 320.0f), ImVec2(FLT_MAX, FLT_MAX));

        bool open = window_open_;
        bool body = ImGui::Begin("Code Editor###code_editor", &open, ImGuiWindowFlags_NoCollapse);
        focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        if (body)
        {
            int close_request = -1;

            if (tabs_.empty())
            {
                ImGui::TextDisabled("No files open.");
            }
            else
            {
                if (ImGui::Button("Save"))
                {
                    std::string saved_path;
                    std::string error;
                    save_active(&saved_path, error);
                }
                ImGui::SameLine();
                if (ImGui::Button("Save All"))
                {
                    std::vector<std::string> saved_paths;
                    std::string error;
                    save_all(saved_paths, error);
                }
                ImGui::SameLine();
                if (ImGui::Button("Close"))
                {
                    close_request = active_;
                }
            }

            if (!error_.empty())
            {
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.38f, 1.0f), "%s", error_.c_str());
            }

            if (ImGui::BeginTabBar("##EditorTabs", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll))
            {
                for (int index = 0; index < static_cast<int>(tabs_.size()); ++index)
                {
                    Tab& tab = *tabs_[index];
                    std::string label = tab.display;
                    if (tab.dirty)
                    {
                        label += " *";
                    }
                    label += "###";
                    label += std::to_string(tab.id);

                    bool tab_open = tab.close_flag;
                    ImGuiTabItemFlags tab_flags = ImGuiTabItemFlags_None;
                    if (select_requested_ && index == active_)
                    {
                        tab_flags |= ImGuiTabItemFlags_SetSelected;
                    }
                    if (ImGui::BeginTabItem(label.c_str(), &tab_open, tab_flags))
                    {
                        active_ = index;
                        const std::string display_path = project_relative_path(project_root_, tab.path);
                        ImGui::TextDisabled("%s  %s", tab.language.empty() ? "plain text" : tab.language.c_str(), display_path.c_str());
                        std::string content_id = "##editor" + std::to_string(tab.id);
                        tab.editor->Render(content_id.c_str(), ImVec2(0.0f, 0.0f), true);
                        if (tab.editor->IsTextChanged())
                        {
                            tab.dirty = true;
                        }
                        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S))
                        {
                            std::string saved_path;
                            std::string error;
                            save_active(&saved_path, error);
                        }
                        ImGui::EndTabItem();
                    }
                    if (!tab_open)
                    {
                        tab.close_flag = true;
                        close_request = index;
                    }
                }
                ImGui::EndTabBar();
                select_requested_ = false;
            }

            if (close_request >= 0)
            {
                request_close(close_request);
            }
        }
        ImGui::End();

        window_open_ = open;
        if (!window_open_)
        {
            visible_ = false;
            focused_ = false;
        }

        draw_close_modal();
    }
} // namespace psl
