#include "imgui.h"
#include "panels.h"
#include "ui/ui_common.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace psl
{
    namespace
    {
        void draw_profiler_panel_impl(App& app, int errors, int warnings)
        {
            Profiler& profiler = app.profiler;
            const std::string target = app.vsync ? "VSync"
                : app.frame_rate_limit > 0       ? std::to_string(app.frame_rate_limit) + " fps cap"
                                                 : "Unlimited";

            ImGui::TextUnformatted("Performance");
            ImGui::SameLine();
            ImGui::TextDisabled("CPU, submitted workload, and GPU timing");
            ImGui::SameLine();
            if (profiler.paused())
            {
                ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.35f, 1.0f), "Paused");
            }
            else
            {
                ImGui::TextColored(ImVec4(0.55f, 0.85f, 0.60f, 1.0f), "Live");
            }
            ImGui::Separator();

            char value[256]{};
            std::snprintf(value, sizeof(value), "%.1f fps", app.fps);
            ImGui::Text("Frame rate: %s", value);
            ImGui::SameLine();
            std::snprintf(value, sizeof(value), "%.2f ms", app.last_frame_ms);
            ImGui::Text("| Frame time: %s", value);
            ImGui::SameLine();
            ImGui::Text("| Target: %s", target.c_str());

            ImGui::Text("Scene: %d x %d", app.scene_width, app.scene_height);
            ImGui::SameLine();
            ImGui::Text("| Shaders: %d/%zu compiled", app.library.compiled_count(), app.library.all_shaders().size());
            ImGui::SameLine();
            ImGui::Text("| Problems: %d errors, %d warnings", errors, warnings);

            ImGui::Text("Last compile: %s %.1f ms", app.last_compile_name.empty() ? "(none)" : app.last_compile_name.c_str(), app.last_compile_ms);
            ImGui::SameLine();
            ImGui::Text("| Textures: %.1f ms", app.texture_generation_ms);
            ImGui::SameLine();
            ImGui::Text("| Device: %s", app.renderer.device_lost() ? "lost" : "ok");
            ImGui::SameLine();
            ImGui::Text("| Samples: %d", profiler.sample_count());

            const FrameSample& gpu_average = profiler.average();
            if (profiler.gpu_sample_count() > 0)
            {
                ImGui::Text("GPU draw: %.2f ms", gpu_average.gpu_draw_ms);
                ImGui::SameLine();
                ImGui::Text("| Scene: %.2f ms", gpu_average.gpu_scene_ms);
                ImGui::SameLine();
                ImGui::Text("| Frame: %.2f ms", gpu_average.gpu_frame_ms);
            }
            else if (app.renderer.gpu_timing_supported())
            {
                ImGui::TextDisabled("GPU timings: waiting for samples");
            }
            else
            {
                ImGui::TextDisabled("GPU timings: timestamp queries unavailable on this device");
            }
            ImGui::Separator();

            if (ImGui::Button(profiler.paused() ? "Resume" : "Pause"))
            {
                if (profiler.paused())
                {
                    profiler.resume();
                    app.status = "profiler resumed";
                }
                else
                {
                    profiler.pause();
                    app.status = "profiler paused";
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Reset"))
            {
                profiler.reset();
                app.last_gpu_sequence = app.renderer.gpu_timings().sequence;
                app.status = "profiler reset";
            }
            ImGui::SameLine();
            if (ImGui::Button("Copy report"))
            {
                const FrameSample& avg = profiler.average();
                const FrameSample& max_sample = profiler.maximum();
                const float wall = std::max(avg.wall_ms, 0.001f);
                char line[512]{};
                std::string report = "PSL profiler\n";
                std::snprintf(line, sizeof(line), "frame rate: %.1f fps\n", app.fps);
                report += line;
                std::snprintf(line, sizeof(line), "frame time: %.2f ms\n", app.last_frame_ms);
                report += line;
                report += "target: " + target + "\n";
                std::snprintf(line, sizeof(line), "scene: %d x %d\n", app.scene_width, app.scene_height);
                report += line;
                std::snprintf(line, sizeof(line), "shaders: %d/%zu compiled\n", app.library.compiled_count(), app.library.all_shaders().size());
                report += line;
                std::snprintf(
                    line, sizeof(line), "last compile: %s %.1f ms\n", app.last_compile_name.empty() ? "(none)" : app.last_compile_name.c_str(),
                    app.last_compile_ms);
                report += line;
                std::snprintf(line, sizeof(line), "texture generation: %.1f ms\n", app.texture_generation_ms);
                report += line;
                if (profiler.gpu_sample_count() > 0)
                {
                    std::snprintf(
                        line, sizeof(line), "gpu avg: draw %.2f ms, scene %.2f ms, frame %.2f ms over %d samples\n", avg.gpu_draw_ms,
                        avg.gpu_scene_ms, avg.gpu_frame_ms, profiler.gpu_sample_count());
                }
                else
                {
                    std::snprintf(
                        line, sizeof(line), "gpu avg: %s\n",
                        app.renderer.gpu_timing_supported() ? "waiting for samples" : "timestamp queries unavailable");
                }
                report += line;
                std::snprintf(line, sizeof(line), "problems: %d errors, %d warnings\n", errors, warnings);
                report += line;
                std::snprintf(
                    line, sizeof(line), "samples: %d in buffer, %d clean, %llu flagged since reset\n", profiler.sample_count(),
                    profiler.clean_sample_count(),
                    static_cast<unsigned long long>(profiler.frames_recorded() - static_cast<std::uint64_t>(profiler.clean_sample_count())));
                report += line;
                std::snprintf(line, sizeof(line), "max frame time: %.2f ms\n", max_sample.wall_ms);
                report += line;
                if (max_sample.gpu_valid)
                {
                    std::snprintf(
                        line, sizeof(line), "max gpu: draw %.2f ms, scene %.2f ms, frame %.2f ms\n", max_sample.gpu_draw_ms, max_sample.gpu_scene_ms,
                        max_sample.gpu_frame_ms);
                    report += line;
                }
                std::snprintf(
                    line, sizeof(line),
                    "stage avg: tick %.2f (%.0f%%), workflow %.2f (%.0f%%), prepare %.2f (%.0f%%), scene %.2f (%.0f%%), ui %.2f (%.0f%%), "
                    "present/VSync %.2f (%.0f%%), idle %.2f (%.0f%%)\n",
                    avg.tick_ms, avg.tick_ms / wall * 100.0f, avg.workflow_ms, avg.workflow_ms / wall * 100.0f, avg.prepare_ms,
                    avg.prepare_ms / wall * 100.0f, avg.scene_ms, avg.scene_ms / wall * 100.0f, avg.ui_ms, avg.ui_ms / wall * 100.0f, avg.present_ms,
                    avg.present_ms / wall * 100.0f, avg.idle_ms, avg.idle_ms / wall * 100.0f);
                report += line;
                std::snprintf(
                    line, sizeof(line),
                    "counters avg: draw calls %u, triangles %u, texture binds %u, constant bytes %u, mesh uploads %u, state changes %u, shader "
                    "switches %u\n",
                    avg.draw_calls, avg.triangles, avg.texture_binds, avg.constant_bytes, avg.mesh_uploads, avg.state_changes, avg.shader_switches);
                report += line;
                ImGui::SetClipboardText(report.c_str());
                app.status = "profile report copied";
            }
            ImGui::TextDisabled("Averages exclude device reset and frame-rate change frames.");
            ImGui::Separator();

            float wall_max = 0.0f;
            for (int index = 0; index < profiler.wall_history_size(); ++index)
            {
                wall_max = std::max(wall_max, profiler.wall_history()[index]);
            }
            const float wall_graph_max = std::max(33.3f, std::ceil(wall_max * 1.1f / 10.0f) * 10.0f);
            ImGui::TextUnformatted("Frame time history");
            ImGui::PlotLines(
                "##frame_time_history", profiler.wall_history().data(), profiler.wall_history_size(), profiler.wall_history_offset(), nullptr, 0.0f,
                wall_graph_max, ImVec2(-FLT_MIN, 96.0f));
            ImGui::TextDisabled("0 to %.1f ms. Frame time is the loop delta and includes idle or VSync wait.", wall_graph_max);
            ImGui::Separator();

            if (profiler.gpu_sample_count() > 0)
            {
                float gpu_max = 0.0f;
                for (int index = 0; index < profiler.gpu_history_size(); ++index)
                {
                    gpu_max = std::max(gpu_max, profiler.gpu_history()[index]);
                }
                const float gpu_graph_max = std::max(0.5f, std::ceil(gpu_max * 1.2f * 10.0f) / 10.0f);
                ImGui::TextUnformatted("GPU frame time history");
                ImGui::PlotLines(
                    "##gpu_frame_time_history", profiler.gpu_history().data(), profiler.gpu_history_size(), profiler.gpu_history_offset(), nullptr,
                    0.0f, gpu_graph_max, ImVec2(-FLT_MIN, 96.0f));
                ImGui::TextDisabled("0 to %.1f ms. GPU timings use D3D9 timestamp queries and arrive a few frames late.", gpu_graph_max);
                ImGui::Separator();
            }

            if (!profiler.has_samples())
            {
                ImGui::TextDisabled("No samples yet. Frame data appears once the app renders a frame.");
            }
            else
            {
                const FrameSample& avg = profiler.average();
                const float wall = std::max(avg.wall_ms, 0.001f);
                char stages[512]{};
                std::snprintf(
                    stages, sizeof(stages),
                    "tick %.2f ms (%.0f%%)  |  workflow %.2f ms (%.0f%%)  |  prepare %.2f ms (%.0f%%)  |  scene %.2f ms (%.0f%%)  |  UI %.2f ms "
                    "(%.0f%%)  |  present/VSync %.2f ms (%.0f%%)  |  idle %.2f ms (%.0f%%)",
                    avg.tick_ms, avg.tick_ms / wall * 100.0f, avg.workflow_ms, avg.workflow_ms / wall * 100.0f, avg.prepare_ms,
                    avg.prepare_ms / wall * 100.0f, avg.scene_ms, avg.scene_ms / wall * 100.0f, avg.ui_ms, avg.ui_ms / wall * 100.0f, avg.present_ms,
                    avg.present_ms / wall * 100.0f, avg.idle_ms, avg.idle_ms / wall * 100.0f);
                ImGui::TextUnformatted("Stage breakdown (avg)");
                ImGui::TextWrapped("%s", stages);

                ImGui::TextUnformatted("Counters (avg)");
                if (ImGui::BeginTable("##profiler_counters", 7, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV))
                {
                    const char* labels[7] = {
                        "Draw calls", "Triangles", "Texture binds", "Constant bytes", "Mesh uploads", "State changes", "Shader switches",
                    };
                    const std::uint32_t values[7] = {
                        avg.draw_calls,   avg.triangles,     avg.texture_binds,   avg.constant_bytes,
                        avg.mesh_uploads, avg.state_changes, avg.shader_switches,
                    };
                    for (int column = 0; column < 7; ++column)
                    {
                        ImGui::TableSetupColumn(labels[column], ImGuiTableColumnFlags_WidthStretch);
                    }
                    ImGui::TableHeadersRow();
                    ImGui::TableNextRow();
                    for (int column = 0; column < 7; ++column)
                    {
                        ImGui::TableSetColumnIndex(column);
                        ImGui::Text("%u", values[column]);
                    }
                    ImGui::EndTable();
                }
            }

            ImGui::TextDisabled("GPU draw covers all material passes, scene adds background and water, and frame adds the UI overlay.");
        }
    } // namespace

    void draw_profiler_panel(PanelContext& context)
    {
        draw_profiler_panel_impl(context.app, context.errors, context.warnings);
    }
} // namespace psl