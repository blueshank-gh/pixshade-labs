#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

class TextEditor;

namespace psl
{
    struct EditorDiagnostic
    {
        std::string path;
        int line = 1;
        int column = 1;
        std::string message;
    };

    class EditorTabs
    {
    public:
        EditorTabs();
        ~EditorTabs();
        EditorTabs(const EditorTabs&) = delete;
        EditorTabs& operator=(const EditorTabs&) = delete;

        void draw();
        void clear();
        bool open(const std::string& path, std::string& error);
        bool open_at(const std::string& path, int line, int column, std::string& error);
        void close_active();
        bool has_dirty() const;
        bool has_open_tabs() const;
        bool visible() const;
        bool focused() const;
        void set_visible(bool value);
        void toggle_visible();
        void focus_window();
        bool save_active(std::string* saved_path, std::string& error);
        bool save_all(std::vector<std::string>& saved_paths, std::string& error);
        std::vector<std::string> take_saved_paths();
        void set_diagnostics(const std::vector<EditorDiagnostic>& diagnostics);
        void set_project_root(const std::string& root);
        void focus_path(const std::string& path);
        const std::string& active_path() const;
        static bool is_text_file(const std::string& path);
        static std::string language_for_path(const std::string& path);

    private:
        struct Tab;

        int find_tab(const std::string& normalized) const;
        void remove_tab(int index);
        void request_close(int index);
        bool save_tab(int index, std::string* saved_path, std::string& error);
        void draw_close_modal();

        std::vector<std::unique_ptr<Tab>> tabs_;
        std::map<std::string, std::map<int, std::string>> markers_;
        std::vector<std::string> saved_paths_;
        std::string project_root_;
        std::string error_;
        std::string close_error_;
        int active_ = -1;
        int pending_close_ = -1;
        int next_tab_id_ = 1;
        bool visible_ = false;
        bool focused_ = false;
        bool window_open_ = false;
        bool focus_requested_ = false;
        bool select_requested_ = false;
    };
} // namespace psl
