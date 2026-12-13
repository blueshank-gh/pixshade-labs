#pragma once

#include "backends/d3d11/backend.h"
#include "backends/d3d12/backend.h"
#include "backends/d3d9/backend.h"
#include "core/graphics_api.h"
#include "core/profiler.h"
#include "data/util.h"
#include "graph/graph.h"
#include "project/presets.h"
#include "project/project.h"
#include "project/scenario.h"
#include "render/shader.h"
#include "render/surfaces.h"
#include "render/textures.h"
#include "script/script_engine.h"
#include "ui/editor_tabs.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include <windows.h>

struct ImFont;

namespace psl
{
    struct AppOptions
    {
        std::string project_path;
        std::string shaders_directory;
        std::string state_path;
        std::string capture_path;
        std::string pixel;
        std::string vertex;
        std::string surface;
        std::string preset;
        int width = 1280;
        int height = 720;
        int capture_frames = 2;
        double capture_time = 1.0;
        double run_seconds = 0.0;
        bool hidden = false;
        bool capture = false;
        bool workflow = false;
        bool camera_eye_set = false;
        Vec3 camera_eye{};
        bool camera_yaw_set = false;
        float camera_yaw = 0.0f;
        bool camera_pitch_set = false;
        float camera_pitch = 0.0f;
        bool camera_near_set = false;
        float camera_near = 0.0f;
        bool camera_far_set = false;
        float camera_far = 0.0f;
    };

    struct StageEdit
    {
        std::array<Vec4, 256> base{};
        std::map<int, Vec4> overrides;
    };

    enum class PanelId
    {
        Project,
        Shaders,
        Compiler,
        Viewport,
        Inspector,
        Workflow,
        Profiler,
        CodeEditor,
        Count
    };

    inline constexpr int kPanelCount = static_cast<int>(PanelId::Count);

    class App
    {
    public:
        enum class GraphDialogAction
        {
            None,
            NewScene,
            NewShader,
            NewMeshGraph,
            Duplicate,
            Rename,
            Delete,
        };

        enum class ScenarioDialogAction
        {
            None,
            New,
            Duplicate,
            Rename,
            Delete,
        };

        enum class PendingClose
        {
            None,
            CloseProject,
            Exit,
            OpenProject,
        };

        struct PendingShaderImport
        {
            std::string source;
            std::string logical;
            std::string profile;
            std::string entry = "main";
            ShaderStage stage = ShaderStage::Pixel;
        };

        struct Diagnostic
        {
            std::string shader;
            std::string path;
            int line = 0;
            int column = 0;
            std::string message;
        };

        enum class ProblemSeverity
        {
            Error,
            Warning,
            Info,
        };

        struct Problem
        {
            ProblemSeverity severity = ProblemSeverity::Error;
            std::string source;
            std::string path;
            int line = 0;
            int column = 0;
            std::string message;
            std::string detail;
        };

        struct GraphClipboardNode
        {
            std::string type;
            Vec2 position;
            Json params;
        };

        struct GraphClipboardLink
        {
            int from = 0;
            int from_port = 0;
            int to = 0;
            int to_port = 0;
        };

        struct GraphClipboardAnnotation
        {
            AnnotationKind kind = AnnotationKind::Comment;
            Vec2 position;
            Vec2 size{ 360.0f, 160.0f };
            Vec4 color{ 0.95f, 0.72f, 0.30f, 1.0f };
            std::string text;
            int z = 0;
            int index = 0;
        };

        struct GraphClipboard
        {
            bool valid = false;
            GraphKind kind = GraphKind::Shader;
            std::vector<GraphClipboardNode> nodes;
            std::vector<GraphClipboardLink> links;
            std::vector<GraphClipboardAnnotation> annotations;
        };

        bool initialize(HWND window, const AppOptions& options, std::string& error);
        void shutdown();

        void on_window_resize(int width, int height);
        void reload_after_reset();
        void set_frame_rate(bool vsync_enabled, int limit);
        void tick(double delta_seconds);
        bool frame(double delta_seconds);
        bool capture_now(const std::string& path, std::string& error);

        void begin_ui_frame();
        void draw_ui();
        void end_ui_frame();

        bool open_project(const std::string& path, std::string& error);
        bool request_open_project(const std::string& path, std::string& error);
        void close_project();
        void open_project_dialog();
        void open_new_project_dialog();
        void draw_new_project_dialog();
        bool create_project(const std::string& directory, const std::string& name, std::string& error);
        bool open_example_as_copy(const std::string& path);
        bool choose_directory(std::string& path);
        void open_shader_import_dialog();
        void open_shader_folder_dialog();
        void prepare_shader_import(const std::vector<std::string>& paths);
        void commit_shader_import();
        void draw_shader_import_dialog();
        std::string shader_import_root() const;
        std::vector<std::string> shader_import_roots() const;
        void open_new_shader_dialog();
        void draw_new_shader_dialog();
        bool create_new_shader(
            const std::string& logical, ShaderStage stage, const std::string& profile, const std::string& entry, const std::string& macro_text,
            std::string& error);
        void open_new_folder_dialog(const std::string& parent = std::string());
        void open_new_file_dialog(const std::string& parent = std::string(), const std::string& default_name = std::string());
        void open_new_lua_dialog(const std::string& parent = std::string());
        void draw_new_explorer_dialog();
        bool create_explorer_entry(bool folder, const std::string& parent, const std::string& name, const std::string& content, std::string& error);
        std::vector<Diagnostic> compile_diagnostics() const;
        std::vector<Problem> collect_problems() const;
        void sync_editor_diagnostics();
        std::string resolve_source_path(const std::string& path) const;
        void open_source_at(const std::string& path, int line, int column);
        void open_source_external(const std::string& path, int line, int column);
        void open_active_shader_source();
        void refresh_explorer();
        void reveal_in_explorer(const std::string& path);
        void open_graph_dialog(GraphDialogAction action);
        void draw_graph_dialog();
        void open_scenario_dialog(ScenarioDialogAction action);
        void draw_scenario_dialog();
        bool save_current_scenario(std::string& error);
        bool create_scenario(const std::string& name, std::string& error);
        bool duplicate_current_scenario(const std::string& name, std::string& error);
        bool rename_current_scenario(const std::string& name, std::string& error);
        bool delete_current_scenario(std::string& error);
        std::string ensure_scenario_directory(std::string& error);
        bool reload_scenarios(std::string& error);
        void capture_current_preset(Preset& preset) const;
        void request_close_project();
        void request_exit();
        void start_project_close_transition();
        void draw_project_close_overlay();
        void draw_close_confirm();
        void draw_help_dialog();
        void draw_project_error_dialog();
        void draw_texture_preview();
        void draw_project_intro();
        void update_window_title();
        bool create_scene_graph(const std::string& name, std::string& error);
        bool open_scene_graph(const std::string& path, std::string& error);
        std::vector<std::string> scene_graph_paths() const;
        bool create_shader_graph(const std::string& name, std::string& error, bool mesh_program = false);
        bool duplicate_current_graph(const std::string& name, std::string& error);
        bool rename_current_graph(const std::string& name, std::string& error);
        bool delete_current_graph(std::string& error);
        bool open_template(const std::string& path);
        void refresh_templates();
        void load_recent_projects();
        void save_recent_projects();
        void remove_recent_project(const std::string& path);
        void add_recent_project(const std::string& path);
        void draw_start_screen();
        void draw_workflow_panel();
        void draw_node_inspector();
        bool load_graphs(std::string& error);
        bool save_project(std::string& error);
        bool save_project_as(const std::string& destination, std::string& error);
        void save_project_as_dialog();
        bool has_unsaved_changes() const;
        bool save_graphs(std::string* error = nullptr);
        bool save_graph(GraphDocument& document, std::string* error = nullptr);
        GraphDocument* active_shader_document();
        Graph* active_workflow_graph();
        void mark_graph_dirty();
        void sync_material_graph();
        bool assign_material_graph_for_pixel(const std::string& pixel);
        void open_lua_editor(const std::string& path);
        void draw_lua_editor();
        void save_lua_editor();
        std::string workflow_material_name();
        bool enable_workflow(std::string& error);
        bool evaluate_workflow(std::string& error);
        std::string config_path() const;
        std::string templates_directory() const;

        void apply_preset(const Preset& preset);
        bool apply_preset_by_id(const std::string& id);
        void select_pixel(const std::string& name);
        void select_vertex(const std::string& name);
        void set_surface(SurfaceType type);
        void compile_active();
        void compile_shader(const std::string& name);
        void compile_shaders(const std::vector<std::string>& names);
        void reload_shaders();
        void set_graphics_api(GraphicsApi api);
        void set_dx9_compatibility(bool enabled);
        void set_compile_options(const ShaderCompileOptions& compile_options);
        void refresh_shader_library();
        void ensure_sampler_defaults(const std::string& name);
        void ensure_edits(const std::string& name);

        void mark_state_dirty()
        {
            state_dirty = true;
        }

        void push_graph_undo(GraphDocument& document);
        void undo_graph(GraphDocument& document);
        void redo_graph(GraphDocument& document);
        void clear_graph_history();
        void open_path_default(const std::string& path);

        void reset_layout()
        {
            library_width = 292.0f;
            inspector_width = 438.0f;
            workflow_height = 320.0f;
            for (bool& visible : panel_visible)
            {
                visible = true;
            }
            panel_visible[static_cast<int>(PanelId::CodeEditor)] = false;
            panel_focus.fill(false);
            last_focused_panel = PanelId::Count;
            editor.set_visible(false);
            layout_load_pending = false;
            layout_default_pending = true;
        }

        void mark_mesh_dirty()
        {
            mesh_dirty = true;
            workflow_scene_dirty = true;
            state_dirty = true;
        }

        void rebuild_registers();
        bool save_state(std::string* error = nullptr);
        void load_state();
        void save_layout();
        bool save_state_to(const std::string& path, std::string* error = nullptr);
        bool load_state_from(const std::string& path);
        void open_texture_dialog(int sampler_index);
        void reset_camera_to_preset();
        void fit_sky_radius_to_register();
        std::string default_capture_path() const;

        StageEdit& ps_edit()
        {
            return ps_edits[ps_name];
        }

        StageEdit& vs_edit()
        {
            return vs_edits[vs_name];
        }

        const StageEdit& ps_edit() const;
        const StageEdit& vs_edit() const;

        ShaderEntry* active_pixel();
        ShaderEntry* active_vertex();

        struct TemplateInfo
        {
            std::string name;
            std::string path;
        };

        HWND window = nullptr;
        AppOptions options;
        std::string project_root;
        std::string state_path;
        std::string shaders_directory;
        std::string captures_directory;

        Project project;
        ScenarioLibrary scenarios;
        std::vector<TemplateInfo> templates;
        std::vector<std::string> recent_projects;
        bool project_loaded = false;
        bool show_start_screen = true;
        bool state_dirty = false;
        bool project_error_dialog_open = false;
        std::string project_error;
        std::string window_title;
        std::string shader_import_report;
        bool texture_preview_open = false;
        std::string texture_preview_id;
        bool shader_import_dialog_open = false;
        std::vector<PendingShaderImport> pending_shader_imports;
        std::string shader_import_error;
        std::string shader_import_destination;
        bool new_shader_dialog_open = false;
        char new_shader_name[128]{};
        char new_shader_entry[64]{};
        char new_shader_macros[4096]{};
        int new_shader_stage = 0;
        std::string new_shader_profile;
        std::string new_shader_error;
        bool new_explorer_dialog_open = false;
        bool new_explorer_is_folder = false;
        bool new_explorer_lua = false;
        std::string new_explorer_parent;
        char new_explorer_name[256]{};
        std::string new_explorer_error;
        bool new_project_dialog_open = false;
        bool new_project_starter_graphs = true;
        char new_project_name[128]{};
        char new_project_location[512]{};
        char new_project_error[512]{};
        GraphDialogAction graph_dialog_action = GraphDialogAction::None;
        bool graph_dialog_open = false;
        char graph_name_buffer[128]{};
        std::string graph_dialog_error;
        ScenarioDialogAction scenario_dialog_action = ScenarioDialogAction::None;
        bool scenario_dialog_open = false;
        char scenario_name_buffer[128]{};
        std::string scenario_dialog_error;
        GraphClipboard graph_clipboard;
        bool graph_copy_requested = false;
        bool graph_paste_requested = false;
        bool graph_frame_requested = false;
        bool graph_undo_requested = false;
        bool graph_redo_requested = false;
        Json graph_edit_snapshot;
        std::string graph_edit_path;
        bool graph_edit_snapshot_valid = false;
        std::vector<Json> graph_undo_stack;
        std::vector<Json> graph_redo_stack;
        std::string graph_undo_path;
        bool workflow_canvas_hovered = false;
        Vec2 workflow_canvas_min;
        Vec2 workflow_canvas_max;
        PendingClose pending_close = PendingClose::None;
        std::string pending_open_path;
        bool close_confirm_open = false;
        std::string close_confirm_error;
        bool skip_save_on_shutdown = false;
        bool help_dialog_open = false;

        NodeRegistry node_registry;
        GraphDocument scene_graph;
        std::vector<GraphDocument> shader_graphs;
        int active_shader_graph = 0;
        GraphKind workflow_kind = GraphKind::Scene;
        NodeId selected_node = 0;
        NodeId selected_annotation = 0;
        float workflow_height = 320.0f;
        float library_width = 292.0f;
        float inspector_width = 438.0f;
        bool workflow_enabled = false;
        std::string workflow_preview_material;
        bool workflow_scene_dirty = true;
        bool scene_is_map = false;
        bool focus_node_inspector = false;
        std::string workflow_error;
        std::string editor_diagnostics_signature;
        SceneResult scene_result;
        MaterialResult material_result;
        std::map<std::string, MaterialResult> material_results;
        std::vector<MaterialResult> post_results;
        Mesh post_mesh;
        std::uint64_t post_mesh_revision = 1;
        std::uint64_t workflow_mesh_revision = 0;
        ScriptEngine scripts;
        EditorTabs editor;
        ProjectExplorer explorer;
        bool explorer_loaded = false;
        int library_tab = 0;
        std::string explorer_selection;
        std::vector<std::string> explorer_selections;
        std::vector<std::string> shader_selections;
        std::string shader_selection_anchor;
        std::array<bool, kPanelCount> panel_visible = { true, true, true, true, true, true, true, false };
        std::array<bool, kPanelCount> panel_focus{};
        PanelId last_focused_panel = PanelId::Count;
        std::string layout_path;
        bool layout_load_pending = false;
        bool layout_default_pending = false;

        ShaderLibrary library;
        TextureLibrary textures;
        TextureLibrary brand_textures;
        ComPtr<IDirect3DTexture9> brand_logo;
        int brand_logo_width = 0;
        int brand_logo_height = 0;
        Renderer renderer;
        D3D11Preview d3d11_preview;
        D3D12Preview d3d12_preview;

        std::string ps_name;
        std::string vs_name;
        std::string preset_id;
        GraphicsApi graphics_api = GraphicsApi::D3d9;
        SurfaceType surface = SurfaceType::Sky;
        SurfaceParams surface_params;
        Camera camera;
        bool camera_override = false;
        RenderState render_state;
        bool gradient_background = true;
        std::vector<RegisterAnimation> animations;
        double animation_delta = 0.0;

        std::map<std::string, StageEdit> ps_edits;
        std::map<std::string, StageEdit> vs_edits;
        std::map<std::string, std::map<int, std::string>> sampler_choices;
        std::map<std::string, std::map<int, SamplerState>> sampler_states;
        std::map<int, std::string> vertex_sampler_choices;
        std::map<int, SamplerState> vertex_sampler_states;
        std::map<std::string, std::map<int, std::array<int, 4>>> ps_int_registers;
        std::map<std::string, std::map<int, std::array<int, 4>>> ps_bool_registers;
        std::map<std::string, std::map<int, std::array<int, 4>>> vs_int_registers;
        std::map<std::string, std::map<int, std::array<int, 4>>> vs_bool_registers;

        std::array<Vec4, 256> vs_registers{};
        std::array<Vec4, 224> ps_registers{};

        bool animate = true;
        bool playing = true;
        double play_time = 0.0;
        float time_scale = 1.0f;
        bool sync_sky_radius = false;

        bool show_all_registers = false;
        bool show_used_only = true;
        int register_stage = 0;
        std::string register_filter;

        std::string status;
        std::string compile_error;
        std::string last_compile_name;
        double last_compile_ms = 0.0;
        double texture_generation_ms = 0.0;

        int scene_width = 1280;
        int scene_height = 720;
        int pending_scene_width = 1280;
        int pending_scene_height = 720;
        bool vsync = true;
        int frame_rate_limit = 0;
        bool frame_rate_pending = false;

        Mesh mesh;
        uint64_t mesh_revision = 1;
        bool mesh_dirty = true;

        bool ui_initialized = false;
        bool initialized = false;
        bool capture_mode = false;
        bool running = true;
        ImFont* title_font = nullptr;
        bool start_menu_hidden = false;
        float start_menu_reveal = 0.0f;
        float start_menu_intro_delay = 1.15f;
        float start_logo_center_y = -1.0f;
        float project_intro_time = 1.0f;
        bool project_intro_from_start = false;
        bool project_closing = false;
        float project_close_time = 0.0f;
        double menu_time = 0.0;
        double fps = 0.0;
        double last_poll_time = 0.0;
        double last_rescan_time = 0.0;
        double last_frame_ms = 0.0;
        std::uint64_t frame_index = 0;
        std::uint64_t animation_frame = 0;
        std::uint64_t last_gpu_sequence = 0;
        Profiler profiler;

        std::chrono::steady_clock::time_point start_time;
        double last_ui_time = 0.0;

    private:
        void update_model_translation();
        void load_brand_asset();
        void initialize_ui();
        void shutdown_ui();
        std::array<IDirect3DTexture9*, 16> bind_textures(const std::string& pixel_name, const std::map<int, std::string>& choices);
        void apply_editor_saved_paths(const std::vector<std::string>& saved_paths);
        std::string shader_error_text();
        void save_register_sections(struct Ini& ini, const std::string& prefix, const std::map<std::string, StageEdit>& edits, bool overrides) const;
        bool restore_graph_snapshot(GraphDocument& document, const Json& snapshot);
    };

    void reset_graph_ui();
} // namespace psl
