#include "imgui.h"
#include "panels.h"
#include "ui/ui_common.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace psl
{
    namespace
    {
        struct AxisLine
        {
            Vec3 direction;
            const char* label;
            ImU32 color;
            ImU32 dim;
        };

        struct ProjectedAxis
        {
            const AxisLine* axis;
            ImVec2 direction;
            float screen_length;
            float depth;
        };

        void draw_view_axis_gizmo(ImDrawList* draw, ImVec2 center, float radius, const Camera& camera)
        {
            const Vec3 right = normalize(cross(Vec3(0.0f, 0.0f, 1.0f), camera.forward));
            const Vec3 up = normalize(cross(camera.forward, right));

            const AxisLine axes[] = {
                { { 1.0f, 0.0f, 0.0f }, "X", IM_COL32(234, 90, 90, 255), IM_COL32(234, 90, 90, 70) },
                { { 0.0f, 1.0f, 0.0f }, "Y", IM_COL32(112, 208, 118, 255), IM_COL32(112, 208, 118, 70) },
                { { 0.0f, 0.0f, 1.0f }, "Z", IM_COL32(100, 154, 246, 255), IM_COL32(100, 154, 246, 70) },
            };

            ProjectedAxis projected[3]{};
            for (int i = 0; i < 3; ++i)
            {
                const float dx = dot(axes[i].direction, right);
                const float dy = -dot(axes[i].direction, up);
                const float len = std::sqrt(dx * dx + dy * dy);
                projected[i].axis = &axes[i];
                projected[i].screen_length = len * radius;
                projected[i].depth = dot(axes[i].direction, camera.forward);
                if (len > 0.001f)
                {
                    projected[i].direction = ImVec2(dx / len, dy / len);
                }
                else if (axes[i].direction.x != 0.0f)
                {
                    projected[i].direction = ImVec2(1.0f, 0.0f);
                }
                else if (axes[i].direction.y != 0.0f)
                {
                    projected[i].direction = ImVec2(0.0f, 1.0f);
                }
                else
                {
                    projected[i].direction = ImVec2(0.0f, -1.0f);
                }
            }

            std::sort(projected, projected + 3, [](const ProjectedAxis& a, const ProjectedAxis& b) { return a.depth > b.depth; });

            const float halo = radius + 17.0f;
            draw->AddCircleFilled(center, halo, IM_COL32(8, 10, 14, 150), 32);
            draw->AddCircle(center, halo, IM_COL32(92, 104, 124, 120), 32, 1.0f);

            for (const ProjectedAxis& axis : projected)
            {
                const ImVec2 tip(center.x + axis.direction.x * axis.screen_length, center.y + axis.direction.y * axis.screen_length);
                const ImVec2 tail(center.x - axis.direction.x * axis.screen_length, center.y - axis.direction.y * axis.screen_length);
                draw->AddLine(center, tail, axis.axis->dim, 1.5f);
                draw->AddLine(center, tip, axis.axis->color, 2.0f);
                draw->AddCircleFilled(tip, 3.0f, axis.axis->color, 12);
            }

            for (const ProjectedAxis& axis : projected)
            {
                if (axis.screen_length < radius * 0.12f)
                {
                    draw->AddCircle(center, 7.0f, axis.axis->color, 16, 1.5f);
                }
            }

            draw->AddCircleFilled(center, 3.5f, IM_COL32(236, 242, 252, 255), 12);

            ImVec2 anchors[3]{};
            ImVec2 label_positions[3]{};
            for (int i = 0; i < 3; ++i)
            {
                const ProjectedAxis& axis = projected[i];
                anchors[i] = ImVec2(center.x + axis.direction.x * axis.screen_length, center.y + axis.direction.y * axis.screen_length);
                const float label_distance = std::max(axis.screen_length + 9.0f, 19.0f);
                label_positions[i] = ImVec2(center.x + axis.direction.x * label_distance, center.y + axis.direction.y * label_distance);
            }

            for (int pass = 0; pass < 4; ++pass)
            {
                for (int i = 0; i < 3; ++i)
                {
                    for (int j = i + 1; j < 3; ++j)
                    {
                        ImVec2 delta(label_positions[j].x - label_positions[i].x, label_positions[j].y - label_positions[i].y);
                        float distance = std::sqrt(delta.x * delta.x + delta.y * delta.y);
                        const float min_distance = 16.0f;
                        if (distance >= min_distance)
                        {
                            continue;
                        }
                        if (distance < 0.001f)
                        {
                            delta = ImVec2(0.0f, 1.0f);
                            distance = 1.0f;
                        }
                        const float push = (min_distance - distance) * 0.5f;
                        const ImVec2 offset(delta.x / distance * push, delta.y / distance * push);
                        label_positions[i].x -= offset.x;
                        label_positions[i].y -= offset.y;
                        label_positions[j].x += offset.x;
                        label_positions[j].y += offset.y;
                    }
                }
            }

            const float label_limit = halo - 9.0f;
            for (int i = 0; i < 3; ++i)
            {
                const ImVec2 delta(label_positions[i].x - center.x, label_positions[i].y - center.y);
                const float distance = std::sqrt(delta.x * delta.x + delta.y * delta.y);
                if (distance > label_limit)
                {
                    label_positions[i].x = center.x + delta.x / distance * label_limit;
                    label_positions[i].y = center.y + delta.y / distance * label_limit;
                }
            }

            for (int i = 0; i < 3; ++i)
            {
                draw->AddLine(anchors[i], label_positions[i], projected[i].axis->dim, 1.0f);
            }
            for (int i = 0; i < 3; ++i)
            {
                const ImVec2 text_size = ImGui::CalcTextSize(projected[i].axis->label);
                const ImVec2 text_pos(label_positions[i].x - text_size.x * 0.5f, label_positions[i].y - text_size.y * 0.5f);
                draw->AddText(ImVec2(text_pos.x + 1.0f, text_pos.y + 1.0f), IM_COL32(0, 0, 0, 220), projected[i].axis->label);
                draw->AddText(text_pos, projected[i].axis->color, projected[i].axis->label);
            }
        }

        void draw_viewport_panel_impl(App& app, int errors, int warnings)
        {
            IDirect3DTexture9* preview_texture = app.renderer.scene_texture();
            if (app.graphics_api == GraphicsApi::D3d11)
            {
                if (!app.d3d11_preview.available())
                {
                    ImGui::TextDisabled("DirectX 11 preview is starting...");
                    return;
                }
                preview_texture = app.d3d11_preview.display_texture();
            }
            else if (app.graphics_api == GraphicsApi::D3d12)
            {
                if (!app.d3d12_preview.available())
                {
                    ImGui::TextDisabled("DirectX 12 preview is starting...");
                    return;
                }
                preview_texture = app.d3d12_preview.display_texture();
            }
            else if (!graphics_api_has_live_preview(app.graphics_api))
            {
                ImGui::TextDisabled("%s target: live preview is not available.", graphics_api_label(app.graphics_api));
                ImGui::TextDisabled("Compile and export still work. Switch to DirectX 9, 11, or 12 to preview.");
                return;
            }

            if (!preview_texture)
            {
                ImGui::TextDisabled("No preview available.");
                return;
            }

            ImVec2 region = ImGui::GetContentRegionAvail();
            if (region.x <= 1.0f || region.y <= 1.0f)
            {
                return;
            }
            const float aspect = static_cast<float>(app.scene_width) / static_cast<float>(std::max(app.scene_height, 1));
            float display_width = region.x;
            float display_height = display_width / aspect;
            if (display_height > region.y)
            {
                display_height = region.y;
                display_width = display_height * aspect;
            }
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            const ImVec2 offset((region.x - display_width) * 0.5f, (region.y - display_height) * 0.5f);
            ImGui::SetCursorScreenPos(ImVec2(origin.x + offset.x, origin.y + offset.y));
            ImGui::Image(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(preview_texture)), ImVec2(display_width, display_height));

            ImGui::SetCursorScreenPos(ImVec2(origin.x + offset.x, origin.y + offset.y));
            ImGui::InvisibleButton(
                "##viewport_input", ImVec2(display_width, display_height), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
            const bool hovered = ImGui::IsItemHovered();
            const bool active = ImGui::IsItemActive();

            ImGuiIO& io = ImGui::GetIO();
            if (active)
            {
                const ImVec2 delta = io.MouseDelta;
                const bool panning = ImGui::IsMouseDown(ImGuiMouseButton_Middle) || (ImGui::IsMouseDown(ImGuiMouseButton_Left) && io.KeyShift);
                if (panning && app.surface != SurfaceType::Sky && app.surface != SurfaceType::SkyDome)
                {
                    const Vec3 right = normalize(cross(Vec3(0.0f, 0.0f, 1.0f), app.camera.forward));
                    const Vec3 up = normalize(cross(app.camera.forward, right));
                    const float scale = std::max(app.camera.distance, 1.0f) * 0.0016f;
                    app.camera.target = app.camera.target - right * (delta.x * scale) + up * (delta.y * scale);
                }
                else if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                {
                    const bool free_look = app.workflow_enabled && app.scene_result.valid && app.scene_result.map_scene;
                    const Vec3 eye = app.camera.eye;
                    app.camera.yaw_degrees += delta.x * 0.25f;
                    app.camera.pitch_degrees = std::clamp(app.camera.pitch_degrees - delta.y * 0.25f, -89.0f, 89.0f);
                    if (free_look)
                    {
                        app.camera.update();
                        app.camera.target = eye + app.camera.forward * app.camera.distance;
                        app.camera.update();
                    }
                }
                if (delta.x != 0.0f || delta.y != 0.0f)
                {
                    app.mark_state_dirty();
                }
            }
            if (hovered && io.MouseWheel != 0.0f)
            {
                const SurfaceType active_surface = app.workflow_enabled && app.scene_result.valid && !app.scene_result.items.empty()
                    ? app.scene_result.items.front().surface
                    : app.surface;
                if (active_surface == SurfaceType::Sky || active_surface == SurfaceType::SkyDome)
                {
                    app.camera.fov_degrees = std::clamp(app.camera.fov_degrees - io.MouseWheel * 2.0f, 20.0f, 120.0f);
                }
                else
                {
                    app.camera.distance = std::clamp(app.camera.distance * std::pow(0.85f, io.MouseWheel), 0.01f, 100000.0f);
                }
                app.mark_state_dirty();
            }
            if (hovered)
            {
                const float delta_time = std::min(io.DeltaTime, 0.1f);
                Vec3 move;
                const Vec3 forward = normalize(app.camera.forward);
                const Vec3 right = normalize(cross(Vec3(0.0f, 0.0f, 1.0f), forward));
                const Vec3 up = normalize(cross(forward, right));
                if (ImGui::IsKeyDown(ImGuiKey_W))
                {
                    move += forward;
                }
                if (ImGui::IsKeyDown(ImGuiKey_S))
                {
                    move -= forward;
                }
                if (ImGui::IsKeyDown(ImGuiKey_D))
                {
                    move += right;
                }
                if (ImGui::IsKeyDown(ImGuiKey_A))
                {
                    move -= right;
                }
                if (ImGui::IsKeyDown(ImGuiKey_E))
                {
                    move += up;
                }
                if (ImGui::IsKeyDown(ImGuiKey_Q))
                {
                    move -= up;
                }
                if (length(move) > 0.0001f)
                {
                    const float speed = io.KeyShift ? 2400.0f : 800.0f;
                    app.camera.target += normalize(move) * (speed * delta_time);
                    app.mark_state_dirty();
                }
            }

            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImVec2 overlay(origin.x + offset.x + 10.0f, origin.y + offset.y + 10.0f);
            const ImVec2 overlay_min(overlay.x - 6.0f, overlay.y - 4.0f);
            const ImVec2 overlay_max(
                std::max(overlay_min.x + 8.0f, std::min(overlay.x + display_width - 14.0f, origin.x + region.x - 4.0f)), overlay.y + 22.0f);
            draw->AddRectFilled(overlay_min, overlay_max, IM_COL32(8, 10, 14, 150), 4.0f);
            std::string shown_pixel;
            std::string shown_vertex;
            std::string shown_source = "preview unavailable";
            if (app.workflow_enabled)
            {
                shown_source = app.workflow_preview_material;
                if (app.material_result.valid && !app.material_result.passes.empty())
                {
                    const MaterialPass& first = app.material_result.passes.front();
                    shown_pixel = first.pixel;
                    shown_vertex = first.vertex;
                    const std::size_t pass_count = app.material_result.passes.size();
                    if (pass_count > 1)
                    {
                        shown_source += " (" + std::to_string(pass_count) + " passes)";
                    }
                }
            }
            const SurfaceType overlay_surface = app.workflow_enabled && !app.scene_result.items.empty() ? app.scene_result.items.front().surface
                                                                                                        : app.surface;
            char overlay_text[384]{};
            if (app.workflow_enabled && (app.material_results.size() > 1 || !app.post_results.empty()))
            {
                std::string summary = std::to_string(app.material_results.size()) + " material" + (app.material_results.size() == 1 ? "" : "s");
                if (!app.post_results.empty())
                {
                    summary += " + " + std::to_string(app.post_results.size()) + " post stage" + (app.post_results.size() == 1 ? "" : "s");
                }
                std::snprintf(
                    overlay_text, sizeof(overlay_text), "scene  |  %s  |  %s  |  %dx%d  |  %.0f fps", summary.c_str(), surface_name(overlay_surface),
                    app.scene_width, app.scene_height, app.fps);
            }
            else
            {
                std::snprintf(
                    overlay_text, sizeof(overlay_text), "%s  |  %s  |  %s  |  %s  |  %dx%d  |  %.0f fps",
                    shown_pixel.empty() ? "(no pixel)" : shown_pixel.c_str(), shown_vertex.empty() ? "(no vertex)" : shown_vertex.c_str(),
                    shown_source.c_str(), surface_name(overlay_surface), app.scene_width, app.scene_height, app.fps);
            }
            draw->PushClipRect(overlay_min, overlay_max, true);
            draw->AddText(overlay, IM_COL32(210, 225, 245, 255), overlay_text);
            draw->PopClipRect();

            const float gizmo_radius = std::clamp(std::min(display_width, display_height) * 0.055f, 14.0f, 30.0f);
            const float gizmo_inset = gizmo_radius + 27.0f;
            if (display_width > gizmo_inset * 2.0f && display_height > gizmo_inset * 2.0f)
            {
                const ImVec2 image_min(origin.x + offset.x, origin.y + offset.y);
                const ImVec2 image_max(image_min.x + display_width, image_min.y + display_height);
                draw->PushClipRect(image_min, image_max, true);
                draw_view_axis_gizmo(draw, ImVec2(image_max.x - gizmo_inset, image_max.y - gizmo_inset), gizmo_radius, app.camera);
                draw->PopClipRect();
            }

            const std::string compile_note = problem_summary(errors, warnings, "compile errors");
            const std::string preview_note = problem_summary(errors, warnings, "a preview problem");
            if (!app.compile_error.empty())
            {
                const ImVec2 alert(origin.x + offset.x + 10.0f, origin.y + offset.y + display_height - 34.0f);
                const ImVec2 alert_min(alert.x - 6.0f, alert.y - 4.0f);
                const ImVec2 alert_max(
                    std::max(alert_min.x + 8.0f, std::min(alert.x + display_width - 14.0f, origin.x + region.x - 4.0f)), alert.y + 26.0f);
                draw->AddRectFilled(alert_min, alert_max, IM_COL32(110, 25, 20, 210), 4.0f);
                draw->PushClipRect(alert_min, alert_max, true);
                const std::string alert_text = "you have " + compile_note + ", see Compiler tab on the left";
                const ImVec2 text_size = ImGui::CalcTextSize(alert_text.c_str());
                const ImVec2 text_pos(alert.x, alert_min.y + (alert_max.y - alert_min.y - text_size.y) * 0.5f);
                draw->AddText(text_pos, IM_COL32(255, 220, 210, 255), alert_text.c_str());
                draw->PopClipRect();
            }
            else if (app.workflow_enabled && !app.workflow_error.empty())
            {
                const ImVec2 alert(origin.x + offset.x + 10.0f, origin.y + offset.y + display_height - 34.0f);
                const ImVec2 alert_min(alert.x - 6.0f, alert.y - 4.0f);
                const ImVec2 alert_max(
                    std::max(alert_min.x + 8.0f, std::min(alert.x + display_width - 14.0f, origin.x + region.x - 4.0f)), alert.y + 26.0f);
                draw->AddRectFilled(alert_min, alert_max, IM_COL32(110, 25, 20, 210), 4.0f);
                draw->PushClipRect(alert_min, alert_max, true);
                const std::string alert_text = "you have " + preview_note + ", see Compiler tab on the left";
                const ImVec2 text_size = ImGui::CalcTextSize(alert_text.c_str());
                const ImVec2 text_pos(alert.x, alert_min.y + (alert_max.y - alert_min.y - text_size.y) * 0.5f);
                draw->AddText(text_pos, IM_COL32(255, 220, 210, 255), alert_text.c_str());
                draw->PopClipRect();
            }
        }
    } // namespace

    void draw_viewport_panel(PanelContext& context)
    {
        draw_viewport_panel_impl(context.app, context.errors, context.warnings);
    }
} // namespace psl