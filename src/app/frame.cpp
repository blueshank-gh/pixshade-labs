#include "app_internal.h"
#include "imgui.h"
#include "imgui_impl_dx9.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <type_traits>
#include <vector>

namespace psl
{
    using namespace app_detail;

    void App::tick(double delta_seconds)
    {
        if (scene_graph.loaded)
        {
            const std::string desired = workflow_material_name();
            if (!workflow_enabled || desired != workflow_preview_material)
            {
                std::string workflow_failure;
                if (!enable_workflow(workflow_failure))
                {
                    if (workflow_error != workflow_failure)
                    {
                        workflow_error = workflow_failure;
                        status = "preview error: see Compiler tab";
                    }
                }
                else
                {
                    workflow_error.clear();
                }
            }
        }
        else
        {
            workflow_enabled = false;
        }
        ++frame_index;
        if (playing || capture_mode)
        {
            ++animation_frame;
        }
        animation_delta = playing ? delta_seconds : 0.0;
        if (delta_seconds > 0.0)
        {
            menu_time += delta_seconds;
            if (playing)
            {
                play_time += delta_seconds * static_cast<double>(time_scale);
            }
            fps = fps <= 0.0 ? 1.0 / delta_seconds : lerp(static_cast<float>(fps), static_cast<float>(1.0 / delta_seconds), 0.08f);
        }

        if (scene_width != pending_scene_width || scene_height != pending_scene_height)
        {
            std::string error;
            if (renderer.set_scene_size(pending_scene_width, pending_scene_height, error))
            {
                scene_width = pending_scene_width;
                scene_height = pending_scene_height;
                mark_mesh_dirty();
            }
            else
            {
                status = error;
                pending_scene_width = scene_width;
                pending_scene_height = scene_height;
            }
        }

        camera.update();

        double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time).count();
        if (now - last_poll_time > 0.25)
        {
            last_poll_time = now;
            std::vector<std::string> changed = library.poll_changes();
            for (const std::string& name : changed)
            {
                if (name == ps_name || name == vs_name)
                {
                    compile_shader(name);
                    status = "reloaded " + name;
                }
                else
                {
                    status = "shader changed: " + name;
                }
            }
        }

        if (now - last_rescan_time > 2.0)
        {
            last_rescan_time = now;
            size_t before = library.all_shaders().size();
            library.rescan();
            if (library.all_shaders().size() != before)
            {
                status = "shader directory rescanned";
                explorer_loaded = false;
                if (library_tab == 0)
                {
                    refresh_explorer();
                }
            }
        }
    }

    void App::update_model_translation()
    {
        if (!surface_params.auto_model_translation)
        {
            return;
        }
        switch (surface)
        {
            case SurfaceType::Terrain:
                surface_params.model_translation = { surface_params.cover, 0.0f, surface_params.depth };
                break;
            case SurfaceType::Sky:
            case SurfaceType::SkyDome:
                surface_params.model_translation = camera.eye;
                break;
            case SurfaceType::Object:
            case SurfaceType::Screen:
                surface_params.model_translation = { 0.0f, 0.0f, 0.0f };
                break;
        }
    }

    void App::rebuild_registers()
    {
        StageEdit& pixel_edit = ps_edits[ps_name];
        StageEdit& vertex_edit = vs_edits[vs_name];

        if (animate)
        {
            for (const RegisterAnimation& animation : animations)
            {
                double source_value = 0.0;
                switch (animation.source)
                {
                    case AnimationSource::Time:
                        source_value = play_time;
                        break;
                    case AnimationSource::Delta:
                        source_value = animation_delta;
                        break;
                    case AnimationSource::Frame:
                        source_value = static_cast<double>(animation_frame);
                        break;
                }

                double value = source_value * animation.scale + animation.offset;
                if (animation.wrap > 0.0)
                {
                    value = std::fmod(value, animation.wrap);
                    if (value < 0.0)
                    {
                        value += animation.wrap;
                    }
                }

                float component_value = static_cast<float>(value);
                std::array<Vec4, 256>* base = nullptr;
                if (animation.stage == "vs")
                {
                    if (animation.index < 0 || animation.index >= 256)
                    {
                        continue;
                    }
                    base = &vertex_edit.base;
                }
                else
                {
                    if (animation.index < 0 || animation.index >= 224)
                    {
                        continue;
                    }
                    base = &pixel_edit.base;
                }

                Vec4& target = (*base)[animation.index];
                if (animation.component == "x")
                {
                    target.x = component_value;
                }
                else if (animation.component == "y")
                {
                    target.y = component_value;
                }
                else if (animation.component == "z")
                {
                    target.z = component_value;
                }
                else if (animation.component == "w")
                {
                    target.w = component_value;
                }
                else
                {
                    target = Vec4(component_value, component_value, component_value, component_value);
                }
            }
        }

        for (int i = 0; i < 224; ++i)
        {
            ps_registers[i] = pixel_edit.base[i];
        }

        vs_registers = vertex_edit.base;

        update_model_translation();

        apply_overrides(vs_registers, vertex_edit.overrides);
        apply_overrides(ps_registers, pixel_edit.overrides);
    }

    bool App::frame(double delta_seconds)
    {
        if (!running)
        {
            return false;
        }

        renderer.reset_frame_counters();
        renderer.poll_gpu_timings();

        if (!capture_mode)
        {
            last_frame_ms = delta_seconds * 1000.0;
            profiler.begin_frame(last_frame_ms);
        }

        auto now = []() { return std::chrono::steady_clock::now(); };
        auto elapsed_ms = [](std::chrono::steady_clock::time_point start, std::chrono::steady_clock::time_point end) {
            return std::chrono::duration<double, std::milli>(end - start).count();
        };
        std::uint16_t sample_flags = 0;
        auto record_frame = [&](double tick_ms, double workflow_ms, double prepare_ms, double scene_ms, double ui_ms, double present_ms) {
            if (capture_mode)
            {
                return;
            }
            FrameSample& sample = profiler.frame();
            sample.frame_index = frame_index;
            sample.tick_ms = static_cast<float>(tick_ms);
            sample.workflow_ms = static_cast<float>(workflow_ms);
            sample.prepare_ms = static_cast<float>(prepare_ms);
            sample.scene_ms = static_cast<float>(scene_ms);
            sample.ui_ms = static_cast<float>(ui_ms);
            sample.present_ms = static_cast<float>(present_ms);
            const FrameCounters& counters = renderer.frame_counters();
            sample.draw_calls = counters.draw_calls;
            sample.triangles = counters.triangles;
            sample.texture_binds = counters.texture_binds;
            sample.constant_bytes = counters.constant_bytes;
            sample.mesh_uploads = counters.mesh_uploads;
            sample.state_changes = counters.state_changes;
            sample.shader_switches = counters.shader_switches;
            const GpuTimings& gpu = renderer.gpu_timings();
            if (gpu.available && gpu.sequence != last_gpu_sequence)
            {
                sample.gpu_draw_ms = static_cast<float>(gpu.draw_ms);
                sample.gpu_scene_ms = static_cast<float>(gpu.scene_ms);
                sample.gpu_frame_ms = static_cast<float>(gpu.frame_ms);
                sample.gpu_valid = true;
                sample.gpu_draw_valid = gpu.draw_available;
                last_gpu_sequence = gpu.sequence;
            }
            profiler.end_frame(sample_flags);
        };

        auto recover_device = [&]() {
            sample_flags = static_cast<std::uint16_t>(sample_flags | FrameSampleFlagDeviceReset);
            d3d11_preview.destroy();
            d3d12_preview.destroy();
            if (ui_initialized)
            {
                ImGui_ImplDX9_InvalidateDeviceObjects();
            }
            std::string error;
            if (!renderer.recover_device(error))
            {
                status = error;
                running = false;
                return false;
            }
            if (ui_initialized)
            {
                ImGui_ImplDX9_CreateDeviceObjects();
            }
            reload_after_reset();
            return true;
        };

        if (frame_rate_pending)
        {
            sample_flags = static_cast<std::uint16_t>(sample_flags | FrameSampleFlagFrameRateChange);
            frame_rate_pending = false;
            if (ui_initialized)
            {
                ImGui_ImplDX9_InvalidateDeviceObjects();
            }
            std::string frame_error;
            const std::uint64_t reset_before = renderer.reset_count();
            if (!renderer.set_presentation_interval(vsync ? D3DPRESENT_INTERVAL_DEFAULT : D3DPRESENT_INTERVAL_IMMEDIATE, frame_error))
            {
                status = frame_error;
            }
            else if (renderer.reset_count() != reset_before)
            {
                reload_after_reset();
            }
            if (ui_initialized)
            {
                ImGui_ImplDX9_CreateDeviceObjects();
            }
        }

        const auto tick_begin = now();
        tick(delta_seconds);
        const auto tick_end = now();
        const double tick_ms = elapsed_ms(tick_begin, tick_end);

        double prepare_ms = 0.0;
        auto prepare_begin = now();
        rebuild_registers();
        prepare_ms += elapsed_ms(prepare_begin, now());

        double workflow_ms = 0.0;
        if (workflow_enabled)
        {
            const auto workflow_begin = now();
            std::string workflow_failure;
            if (!evaluate_workflow(workflow_failure))
            {
                workflow_error = workflow_failure;
                status = "workflow error: see Compiler tab";
            }
            else
            {
                workflow_error.clear();
            }
            workflow_ms = elapsed_ms(workflow_begin, now());
        }

        prepare_begin = now();

        const SurfaceType preview_surface = workflow_enabled && scene_result.valid && !scene_result.items.empty() ? scene_result.items.front().surface
                                                                                                                  : surface;
        if (sync_sky_radius && !workflow_enabled && (preview_surface == SurfaceType::Sky || preview_surface == SurfaceType::SkyDome)
            && ps_registers[3].w >= 1.0f)
        {
            float radius = ps_registers[3].w;
            if (std::abs(surface_params.sky_radius - radius) > 0.01f)
            {
                surface_params.sky_radius = radius;
                mesh_dirty = true;
                state_dirty = true;
            }
        }

        if (mesh_dirty)
        {
            mesh = build_surface(surface, surface_params);
            ++mesh_revision;
            mesh_dirty = false;
        }

        struct DrawTarget
        {
            const Mesh* mesh = nullptr;
            std::uint64_t revision = 0;
            const MaterialResult* material = nullptr;
            bool screen = false;
            Mat4 world = Mat4::identity();
            bool per_item = false;
        };

        std::vector<DrawTarget> draw_targets;
        if (workflow_enabled && scene_result.valid)
        {
            if (!scene_result.items.empty())
            {
                for (const SceneDrawItem& item : scene_result.items)
                {
                    if (!item.mesh)
                    {
                        continue;
                    }
                    auto material = material_results.find(item.material);
                    if (material == material_results.end() || !material->second.valid || material->second.passes.empty())
                    {
                        continue;
                    }
                    draw_targets.push_back(
                        DrawTarget{ item.mesh.get(), item.revision, &material->second, item.surface == SurfaceType::Screen, item.world, true });
                }
            }
        }

        SurfaceParams frame_params;
        if (!scene_result.items.empty())
        {
            frame_params = scene_result.items.front().params;
        }
        const float frame_aspect = static_cast<float>(scene_width) / static_cast<float>(std::max(scene_height, 1));
        const SourceState frame_state = make_source_state(
            camera, frame_aspect, frame_params, scene_result.lighting ? &*scene_result.lighting : nullptr, Mat4::identity());

        auto item_vertex_registers = [&](const MaterialPass& pass, const Mat4& world) {
            if (pass.builtin_mesh)
            {
                std::array<Vec4, 256> registers{};
                SourceState item_state = frame_state;
                item_state.world = world;
                item_state.model_view_projection = world * item_state.view_projection;
                item_state.view_model = world * item_state.view;
                fill_vertex_constants(registers, item_state);
                return registers;
            }
            if (pass.vertex.empty())
            {
                return pass.vertex_registers;
            }
            auto registers = vs_edits[pass.vertex].base;
            if (pass.source_vertex_block)
            {
                SourceState item_state = frame_state;
                item_state.world = world;
                item_state.model_view_projection = world * item_state.view_projection;
                item_state.view_model = world * item_state.view;
                fill_vertex_constants(registers, item_state);
            }
            apply_overrides(registers, vs_edits[pass.vertex].overrides);
            copy_written(registers, pass.vertex_registers, pass.vertex_written);
            if (pass.vertex_written[4])
            {
                Mat4 camera_mvp{};
                for (int row = 0; row < 4; ++row)
                {
                    const Vec4& value = registers[4 + row];
                    camera_mvp.m[row][0] = value.x;
                    camera_mvp.m[row][1] = value.y;
                    camera_mvp.m[row][2] = value.z;
                    camera_mvp.m[row][3] = value.w;
                }
                const Mat4 mvp = world * camera_mvp;
                for (int row = 0; row < 4; ++row)
                {
                    registers[4 + row] = mvp.row(row);
                }
            }
            apply_overrides(registers, vs_edits[pass.vertex].overrides);
            return registers;
        };

        auto mesh_program_pixel_registers = [&](const MaterialPass& pass) {
            std::array<Vec4, 224> registers{};
            const MeshProgramSettings& settings = pass.mesh_program;
            registers[0] = Vec4(
                static_cast<float>(static_cast<int>(settings.mode)), settings.vertex_color ? 1.0f : 0.0f, settings.sun_strength,
                settings.ambient_strength);
            registers[1] = Vec4(settings.base_color.x, settings.base_color.y, settings.base_color.z, settings.two_sided ? 1.0f : 0.0f);
            const Vec3 sun = frame_state.sun_color * frame_state.sun_intensity;
            registers[2] = Vec4(sun.x, sun.y, sun.z, 1.0f);
            registers[3] = Vec4(-frame_state.sun_direction.x, -frame_state.sun_direction.y, -frame_state.sun_direction.z, 0.0f);
            registers[4] = Vec4(frame_state.ambient.x, frame_state.ambient.y, frame_state.ambient.z, 0.0f);
            return registers;
        };

        const bool preview_material = workflow_enabled && !draw_targets.empty();
        const bool render_screen = preview_surface == SurfaceType::Screen;
        bool targets_are_screen = false;
        for (const DrawTarget& target : draw_targets)
        {
            targets_are_screen = targets_are_screen || target.screen;
        }

        auto apply_int_map = [](auto& target, const auto& source) {
            for (const auto& [index, values] : source)
            {
                if (index >= 0 && index < static_cast<int>(target.size()))
                {
                    target[index] = Int4{ values[0], values[1], values[2], values[3] };
                }
            }
        };
        auto apply_bool_map = [](auto& target, const auto& source) {
            for (const auto& [index, values] : source)
            {
                if (index >= 0 && index < static_cast<int>(target.size()))
                {
                    target[index] = Bool4{ values[0] != 0, values[1] != 0, values[2] != 0, values[3] != 0 };
                }
            }
        };

        auto draw_material = [&](const Mesh& target_mesh, std::uint64_t target_revision, bool screen_mode, const std::string& pixel_name,
                                 const std::string& vertex_name, const RenderState& state, const std::array<Vec4, 256>& vertex_registers,
                                 const std::array<Vec4, 224>& pixel_registers, const std::map<int, std::string>& samplers,
                                 const std::map<int, std::string>* vertex_samplers) {
            ShaderEntry* pixel = library.find(pixel_name);
            ShaderEntry* vertex = library.find(vertex_name);

            std::array<Int4, 256> vertex_int_constants{};
            std::array<Int4, 224> pixel_int_constants{};
            std::array<Bool4, 256> vertex_bool_constants{};
            std::array<Bool4, 224> pixel_bool_constants{};

            if (auto iter = vs_int_registers.find(vertex_name); iter != vs_int_registers.end())
            {
                apply_int_map(vertex_int_constants, iter->second);
            }
            if (auto iter = vs_bool_registers.find(vertex_name); iter != vs_bool_registers.end())
            {
                apply_bool_map(vertex_bool_constants, iter->second);
            }
            if (auto iter = ps_int_registers.find(pixel_name); iter != ps_int_registers.end())
            {
                apply_int_map(pixel_int_constants, iter->second);
            }
            if (auto iter = ps_bool_registers.find(pixel_name); iter != ps_bool_registers.end())
            {
                apply_bool_map(pixel_bool_constants, iter->second);
            }

            DrawRequest request;
            request.pixel_shader = pixel ? pixel->pixel_shader.Get() : nullptr;
            request.vertex_shader = vertex ? vertex->vertex_shader.Get() : nullptr;
            request.vertex_constants = &vertex_registers;
            request.pixel_constants = &pixel_registers;
            request.state = state;
            request.screen = screen_mode;
            request.textures = bind_textures(pixel_name, samplers);
            request.vertex_int_constants = &vertex_int_constants;
            request.pixel_int_constants = &pixel_int_constants;
            request.vertex_bool_constants = &vertex_bool_constants;
            request.pixel_bool_constants = &pixel_bool_constants;

            if (auto iter = sampler_states.find(pixel_name); iter != sampler_states.end())
            {
                for (const auto& [index, sampler_state] : iter->second)
                {
                    if (index >= 0 && index < 16)
                    {
                        request.sampler_states[index] = sampler_state;
                    }
                }
            }
            for (const auto& [index, id] : samplers)
            {
                if (id == "depth" && index >= 0 && index < 16)
                {
                    request.sampler_states[index].filter = Point;
                    request.sampler_states[index].min_lod = 0.0f;
                }
            }

            if (vertex_samplers)
            {
                if (IDirect3DTexture9* white = textures.get("white"))
                {
                    for (int index = 0; index < 4; ++index)
                    {
                        request.vertex_textures[index] = white;
                    }
                }
                for (const auto& [index, id] : *vertex_samplers)
                {
                    if (index >= 0 && index < 4)
                    {
                        if (IDirect3DTexture9* texture = textures.get(id))
                        {
                            request.vertex_textures[index] = texture;
                        }
                    }
                }
            }
            else
            {
                for (int index = 0; index < 4; ++index)
                {
                    auto choice = vertex_sampler_choices.find(index);
                    if (choice != vertex_sampler_choices.end() && !choice->second.empty())
                    {
                        if (IDirect3DTexture9* texture = textures.get(choice->second))
                        {
                            request.vertex_textures[index] = texture;
                        }
                    }
                }
            }
            for (int index = 0; index < 4; ++index)
            {
                auto sampler_state = vertex_sampler_states.find(index);
                if (sampler_state != vertex_sampler_states.end())
                {
                    request.vertex_sampler_states[index] = sampler_state->second;
                }
            }

            renderer.draw(target_mesh, target_revision, request);
        };

        const RenderState clear_state = preview_material && !draw_targets.front().material->passes.empty()
            ? draw_targets.front().material->passes.front().state
            : render_state;

        const bool is_d3d11 = graphics_api == GraphicsApi::D3d11;
        const bool is_d3d12 = graphics_api == GraphicsApi::D3d12;
        const bool modern_preview = is_d3d11 || is_d3d12;
        const bool live_preview = graphics_api_has_live_preview(graphics_api);

        bool post_enabled = false;
        const bool post_backend = modern_preview ? true : renderer.post_process_available();
        if (preview_material && !targets_are_screen && !post_results.empty() && post_backend)
        {
            if (post_mesh.vertices.empty())
            {
                post_mesh = build_screen_quad();
            }
            post_mesh_revision = 0x7fffffffffffffffull;
            post_enabled = true;
        }
        if (!live_preview && !modern_preview)
        {
            post_enabled = false;
        }

        auto render_modern_preview = [&](auto& preview) -> void {
            using Preview = std::remove_reference_t<decltype(preview)>;
            using Extras = typename Preview::StageExtras;
            {
                const Mesh* preview_mesh = &mesh;
                uint64_t preview_revision = mesh_revision;
                Mat4 preview_view_projection = frame_state.model_view_projection;
                if (preview_material && !draw_targets.empty())
                {
                    const DrawTarget& target = draw_targets.front();
                    preview_mesh = target.mesh;
                    preview_revision = target.revision;
                    preview_view_projection = target.world * frame_state.view_projection;
                }

                std::string preview_error;
                if (!preview.available() || preview.width() != scene_width || preview.height() != scene_height)
                {
                    const bool ready = preview.available() ? preview.resize(scene_width, scene_height, preview_error)
                                                           : preview.create(renderer.device(), scene_width, scene_height, preview_error);
                    if (!ready)
                    {
                        status = preview_error;
                    }
                }
                if (preview.available())
                {
                    bool rendered = preview.begin_scene(clear_state.clear_color);
                    if (rendered && gradient_background)
                    {
                        preview.draw_background(clear_state.clear_color);
                    }
                    if (rendered && !project_loaded)
                    {
                        const float water_aspect = static_cast<float>(scene_width) / static_cast<float>(std::max(scene_height, 1));
                        preview.draw_water(menu_time, water_aspect);
                        rendered = preview.end_scene(preview_error);
                    }
                    else if (rendered)
                    {
                        if (preview_material)
                        {
                            for (const DrawTarget& target : draw_targets)
                            {
                                if (target.screen)
                                {
                                    continue;
                                }
                                for (const MaterialPass& pass : target.material->passes)
                                {
                                    const std::map<int, SamplerState> no_states;
                                    auto state_entry = sampler_states.find(pass.pixel);
                                    const std::map<int, SamplerState>& pass_states = state_entry != sampler_states.end() ? state_entry->second
                                                                                                                         : no_states;
                                    std::array<Vec4, 256> item_registers;
                                    const std::array<Vec4, 256>* vertex_registers = &pass.vertex_registers;
                                    if (target.per_item || pass.builtin_mesh)
                                    {
                                        item_registers = item_vertex_registers(pass, target.world);
                                        vertex_registers = &item_registers;
                                    }
                                    std::array<Int4, 256> vertex_int{};
                                    std::array<Int4, 224> pixel_int{};
                                    std::array<Bool4, 256> vertex_bool{};
                                    std::array<Bool4, 224> pixel_bool{};
                                    if (auto it = vs_int_registers.find(pass.vertex); it != vs_int_registers.end())
                                    {
                                        apply_int_map(vertex_int, it->second);
                                    }
                                    if (auto it = ps_int_registers.find(pass.pixel); it != ps_int_registers.end())
                                    {
                                        apply_int_map(pixel_int, it->second);
                                    }
                                    if (auto it = vs_bool_registers.find(pass.vertex); it != vs_bool_registers.end())
                                    {
                                        apply_bool_map(vertex_bool, it->second);
                                    }
                                    if (auto it = ps_bool_registers.find(pass.pixel); it != ps_bool_registers.end())
                                    {
                                        apply_bool_map(pixel_bool, it->second);
                                    }
                                    Extras extras;
                                    extras.vertex_int = &vertex_int;
                                    extras.pixel_int = &pixel_int;
                                    extras.vertex_bool = &vertex_bool;
                                    extras.pixel_bool = &pixel_bool;
                                    extras.vertex_samplers = &pass.vertex_samplers;
                                    extras.vertex_sampler_states = &vertex_sampler_states;
                                    if (!preview.render_pass(
                                            library, textures, *target.mesh, target.revision, pass.vertex, pass.pixel, *vertex_registers,
                                            pass.pixel_registers, pass.samplers, pass_states, pass.state, preview_error, false, extras))
                                    {
                                        rendered = false;
                                        break;
                                    }
                                }
                                if (!rendered)
                                {
                                    break;
                                }
                            }
                        }
                        else
                        {
                            const std::map<int, SamplerState> no_states;
                            auto state_entry = sampler_states.find(ps_name);
                            const std::map<int, SamplerState>& pixel_states = state_entry != sampler_states.end() ? state_entry->second : no_states;
                            std::array<Int4, 256> vertex_int{};
                            std::array<Int4, 224> pixel_int{};
                            std::array<Bool4, 256> vertex_bool{};
                            std::array<Bool4, 224> pixel_bool{};
                            if (auto it = vs_int_registers.find(vs_name); it != vs_int_registers.end())
                            {
                                apply_int_map(vertex_int, it->second);
                            }
                            if (auto it = ps_int_registers.find(ps_name); it != ps_int_registers.end())
                            {
                                apply_int_map(pixel_int, it->second);
                            }
                            if (auto it = vs_bool_registers.find(vs_name); it != vs_bool_registers.end())
                            {
                                apply_bool_map(vertex_bool, it->second);
                            }
                            if (auto it = ps_bool_registers.find(ps_name); it != ps_bool_registers.end())
                            {
                                apply_bool_map(pixel_bool, it->second);
                            }
                            Extras extras;
                            extras.vertex_int = &vertex_int;
                            extras.pixel_int = &pixel_int;
                            extras.vertex_bool = &vertex_bool;
                            extras.pixel_bool = &pixel_bool;
                            extras.vertex_samplers = &vertex_sampler_choices;
                            extras.vertex_sampler_states = &vertex_sampler_states;
                            rendered = preview.render_pass(
                                library, textures, mesh, mesh_revision, vs_name, ps_name, vs_registers, ps_registers, sampler_choices[ps_name],
                                pixel_states, render_state, preview_error, false, extras);
                        }
                        if (rendered && post_enabled)
                        {
                            rendered = preview.begin_post_chain(preview_error);
                            for (const MaterialResult& stage : post_results)
                            {
                                if (!rendered)
                                {
                                    break;
                                }
                                rendered = preview.begin_post_stage(preview_error);
                                for (const MaterialPass& pass : stage.passes)
                                {
                                    if (!rendered)
                                    {
                                        break;
                                    }
                                    RenderState post_state = pass.state;
                                    post_state.depth_test = false;
                                    post_state.depth_write = false;
                                    post_state.cull = CullMode::None;
                                    post_state.wireframe = false;
                                    const std::map<int, SamplerState> post_no_states;
                                    auto post_state_entry = sampler_states.find(pass.pixel);
                                    const std::map<int, SamplerState>& post_pass_states = post_state_entry != sampler_states.end()
                                        ? post_state_entry->second
                                        : post_no_states;
                                    std::array<Int4, 256> post_vertex_int{};
                                    std::array<Int4, 224> post_pixel_int{};
                                    std::array<Bool4, 256> post_vertex_bool{};
                                    std::array<Bool4, 224> post_pixel_bool{};
                                    if (auto it = vs_int_registers.find(pass.vertex); it != vs_int_registers.end())
                                    {
                                        apply_int_map(post_vertex_int, it->second);
                                    }
                                    if (auto it = ps_int_registers.find(pass.pixel); it != ps_int_registers.end())
                                    {
                                        apply_int_map(post_pixel_int, it->second);
                                    }
                                    if (auto it = vs_bool_registers.find(pass.vertex); it != vs_bool_registers.end())
                                    {
                                        apply_bool_map(post_vertex_bool, it->second);
                                    }
                                    if (auto it = ps_bool_registers.find(pass.pixel); it != ps_bool_registers.end())
                                    {
                                        apply_bool_map(post_pixel_bool, it->second);
                                    }
                                    Extras post_extras;
                                    post_extras.vertex_int = &post_vertex_int;
                                    post_extras.pixel_int = &post_pixel_int;
                                    post_extras.vertex_bool = &post_vertex_bool;
                                    post_extras.pixel_bool = &post_pixel_bool;
                                    post_extras.vertex_samplers = &pass.vertex_samplers;
                                    post_extras.vertex_sampler_states = &vertex_sampler_states;
                                    rendered = preview.render_pass(
                                        library, textures, post_mesh, post_mesh_revision, pass.vertex, pass.pixel, pass.vertex_registers,
                                        pass.pixel_registers, pass.samplers, post_pass_states, post_state, preview_error, true, post_extras);
                                }
                                if (rendered)
                                {
                                    preview.end_post_stage();
                                }
                            }
                            if (rendered)
                            {
                                rendered = preview.end_post_chain(preview_error);
                            }
                        }
                        else if (rendered)
                        {
                            rendered = preview.end_scene(preview_error);
                        }
                    }
                    if (!rendered
                        && !preview.render(*preview_mesh, preview_revision, preview_view_projection, clear_state.clear_color, preview_error))
                    {
                        status = preview_error;
                    }
                }
            }
        };

        if (is_d3d11)
        {
            render_modern_preview(d3d11_preview);
        }
        else if (is_d3d12)
        {
            render_modern_preview(d3d12_preview);
        }

        prepare_ms += elapsed_ms(prepare_begin, now());

        double scene_ms = 0.0;
        const auto scene_begin = now();
        if (!renderer.begin_scene(clear_state, live_preview && post_enabled))
        {
            const bool recovered = !renderer.device_lost() || recover_device();
            record_frame(tick_ms, workflow_ms, prepare_ms, elapsed_ms(scene_begin, now()), 0.0, 0.0);
            return recovered;
        }

        if (post_enabled && live_preview)
        {
            std::string depth_error;
            if (!renderer.begin_depth(camera.near_plane, camera.far_plane, depth_error))
            {
                renderer.end_scene_and_present(false);
                const bool recovered = !renderer.device_lost() || recover_device();
                record_frame(tick_ms, workflow_ms, prepare_ms, elapsed_ms(scene_begin, now()), 0.0, 0.0);
                return recovered;
            }
            for (const DrawTarget& target : draw_targets)
            {
                const MaterialPass& pass = target.material->passes.front();
                std::array<Vec4, 256> item_registers;
                const std::array<Vec4, 256>* registers = &pass.vertex_registers;
                if (target.per_item || pass.builtin_mesh)
                {
                    item_registers = item_vertex_registers(pass, target.world);
                    registers = &item_registers;
                }
                DrawRequest depth_request;
                depth_request.vertex_constants = registers;
                depth_request.state = pass.state;
                renderer.draw_depth(*target.mesh, target.revision, depth_request);
            }
            if (!renderer.restore_scene_target(depth_error))
            {
                renderer.end_scene_and_present(false);
                const bool recovered = !renderer.device_lost() || recover_device();
                record_frame(tick_ms, workflow_ms, prepare_ms, elapsed_ms(scene_begin, now()), 0.0, 0.0);
                return recovered;
            }
        }

        if (live_preview && gradient_background)
        {
            renderer.draw_background(clear_state.clear_color);
        }
        if (live_preview && preview_material)
        {
            for (const DrawTarget& target : draw_targets)
            {
                for (const MaterialPass& pass : target.material->passes)
                {
                    std::array<Vec4, 256> item_registers;
                    const std::array<Vec4, 256>* registers = &pass.vertex_registers;
                    if (target.per_item || pass.builtin_mesh)
                    {
                        item_registers = item_vertex_registers(pass, target.world);
                        registers = &item_registers;
                    }
                    if (pass.builtin_mesh)
                    {
                        const std::array<Vec4, 224> pixel_registers = mesh_program_pixel_registers(pass);
                        DrawRequest request;
                        request.vertex_shader = renderer.mesh_vertex_shader();
                        request.pixel_shader = renderer.mesh_pixel_shader();
                        request.vertex_constants = registers;
                        request.pixel_constants = &pixel_registers;
                        request.state = pass.state;
                        renderer.draw(*target.mesh, target.revision, request);
                        continue;
                    }
                    draw_material(
                        *target.mesh, target.revision, target.screen, pass.pixel, pass.vertex, pass.state, *registers, pass.pixel_registers,
                        pass.samplers, &pass.vertex_samplers);
                }
            }
        }
        else if (live_preview)
        {
            draw_material(
                mesh, mesh_revision, render_screen, ps_name, vs_name, render_state, vs_registers, ps_registers, sampler_choices[ps_name], nullptr);
        }
        if (post_enabled && live_preview)
        {
            std::string post_error;
            if (renderer.begin_post_chain(post_error))
            {
                for (const MaterialResult& stage : post_results)
                {
                    if (!renderer.begin_post_stage(post_error))
                    {
                        status = post_error;
                        break;
                    }
                    for (const MaterialPass& pass : stage.passes)
                    {
                        RenderState state = pass.state;
                        state.depth_test = false;
                        state.depth_write = false;
                        state.cull = CullMode::None;
                        state.wireframe = false;
                        draw_material(
                            post_mesh, post_mesh_revision, true, pass.pixel, pass.vertex, state, pass.vertex_registers, pass.pixel_registers,
                            pass.samplers, &pass.vertex_samplers);
                    }
                    renderer.end_post_stage();
                }
                if (!renderer.end_post_chain(post_error))
                {
                    status = post_error;
                }
            }
            else
            {
                status = post_error;
            }
        }
        if (!project_loaded && !modern_preview)
        {
            const float water_aspect = static_cast<float>(renderer.scene_width()) / static_cast<float>(std::max(renderer.scene_height(), 1));
            renderer.draw_water_background(menu_time, water_aspect);
        }
        scene_ms = elapsed_ms(scene_begin, now());

        double ui_ms = 0.0;
        double present_ms = 0.0;
        if (ui_initialized)
        {
            const auto ui_begin = now();
            if (!renderer.begin_overlay(render_state))
            {
                const auto present_begin = now();
                renderer.end_scene_and_present(false);
                present_ms = elapsed_ms(present_begin, now());
                record_frame(tick_ms, workflow_ms, prepare_ms, scene_ms, 0.0, present_ms);
                return true;
            }
            begin_ui_frame();
            draw_ui();
            end_ui_frame();
            ui_ms = elapsed_ms(ui_begin, now());
        }

        const auto present_begin = now();
        bool presented = renderer.end_scene_and_present(!capture_mode);
        present_ms = elapsed_ms(present_begin, now());
        if (!presented && renderer.device_lost())
        {
            if (!recover_device())
            {
                record_frame(tick_ms, workflow_ms, prepare_ms, scene_ms, ui_ms, present_ms);
                return false;
            }
        }
        record_frame(tick_ms, workflow_ms, prepare_ms, scene_ms, ui_ms, present_ms);
        return true;
    }

    std::array<IDirect3DTexture9*, 16> App::bind_textures(const std::string& pixel_name, const std::map<int, std::string>& choices)
    {
        std::array<IDirect3DTexture9*, 16> bindings{};
        IDirect3DTexture9* fallback = textures.get("white");
        bindings.fill(fallback);

        ShaderEntry* pixel = library.find(pixel_name);
        if (!pixel)
        {
            return bindings;
        }

        for (const SamplerInfo& sampler : pixel->samplers)
        {
            if (sampler.index < 0 || sampler.index >= 16)
            {
                continue;
            }
            auto it = choices.find(sampler.index);
            std::string id = it == choices.end() ? std::string() : it->second;
            if (id.empty())
            {
                id = textures.default_for_sampler(pixel_name, sampler.index, sampler.name);
            }
            IDirect3DTexture9* texture = nullptr;
            if (id == "scene")
            {
                texture = renderer.scene_source_texture();
            }
            else if (id == "previous" || id == "input")
            {
                texture = renderer.post_input_texture();
            }
            else if (id == "depth")
            {
                texture = renderer.depth_texture();
            }
            else
            {
                texture = textures.get(id);
            }
            bindings[sampler.index] = texture ? texture : fallback;
        }
        return bindings;
    }
} // namespace psl