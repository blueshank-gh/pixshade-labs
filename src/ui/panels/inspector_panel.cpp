#include "imgui.h"
#include "panels.h"
#include "ui/ui_common.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace psl
{
    namespace
    {
        std::map<int, std::string> register_labels(const ShaderEntry* entry)
        {
            std::map<int, std::string> labels;
            if (!entry)
            {
                return labels;
            }
            for (const ConstantInfo& constant : entry->constants)
            {
                if (!constant.is_float4)
                {
                    continue;
                }
                for (int row = 0; row < std::max(constant.register_count, 1); ++row)
                {
                    int index = constant.register_index + row;
                    std::string label = constant.name;
                    if (constant.register_count > 1)
                    {
                        label += "[" + std::to_string(row) + "]";
                    }
                    labels[index] = label;
                }
            }
            return labels;
        }

        std::set<int> used_registers(const ShaderEntry* entry)
        {
            std::set<int> used;
            if (!entry)
            {
                return used;
            }
            for (const ConstantInfo& constant : entry->constants)
            {
                if (!constant.is_float4)
                {
                    continue;
                }
                for (int row = 0; row < std::max(constant.register_count, 1); ++row)
                {
                    used.insert(constant.register_index + row);
                }
            }
            return used;
        }

        bool is_auto_vertex_register(int index)
        {
            if (index >= 48 && index <= 57)
            {
                return false;
            }
            return index <= 216;
        }

        void mark_if(bool changed, App& app)
        {
            if (changed)
            {
                app.mark_mesh_dirty();
            }
        }

        void mark_state_if(bool changed, App& app)
        {
            if (changed)
            {
                app.mark_state_dirty();
            }
        }

        std::string float_text(float value)
        {
            char buffer[64]{};
            std::snprintf(buffer, sizeof(buffer), "%.4g", value);
            return buffer;
        }

        std::map<int, std::string> constant_labels(const ShaderEntry* entry, int register_set)
        {
            std::map<int, std::string> labels;
            if (!entry)
            {
                return labels;
            }
            for (const ConstantInfo& constant : entry->constants)
            {
                if (constant.register_set != register_set)
                {
                    continue;
                }
                for (int row = 0; row < std::max(constant.register_count, 1); ++row)
                {
                    int index = constant.register_index + row;
                    if (index < 0 || index >= 16)
                    {
                        continue;
                    }
                    std::string label = constant.name;
                    if (constant.register_count > 1)
                    {
                        label += "[" + std::to_string(row) + "]";
                    }
                    labels[index] = label;
                }
            }
            return labels;
        }

        bool draw_sampler_state_controls(SamplerState& state)
        {
            bool changed = false;
            static const char* filters[] = { "point", "linear", "anisotropic" };
            int filter = static_cast<int>(state.filter);
            if (ImGui::Combo("Filter", &filter, filters, static_cast<int>(std::size(filters))))
            {
                state.filter = static_cast<TextureFilter>(filter);
                changed = true;
            }

            auto address_combo = [&](const char* label, TextureAddress& address) {
                static const char* addresses[] = { "wrap", "clamp", "mirror", "border" };
                int value = static_cast<int>(address);
                if (ImGui::Combo(label, &value, addresses, static_cast<int>(std::size(addresses))))
                {
                    address = static_cast<TextureAddress>(value);
                    changed = true;
                }
            };
            address_combo("Address U", state.address_u);
            address_combo("Address V", state.address_v);
            address_combo("Address W", state.address_w);

            changed |= ImGui::DragFloat("Min LOD", &state.min_lod, 0.05f, 0.0f, 15.0f, "%.2f");
            ImGui::BeginDisabled();
            ImGui::DragFloat("Max LOD", &state.max_lod, 0.0f, 0.0f, 15.0f, "%.2f");
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextDisabled("D3D9 has no coarsest-LOD clamp");
            changed |= ImGui::DragFloat("LOD bias", &state.lod_bias, 0.02f, -16.0f, 16.0f, "%.2f");
            changed |= ImGui::SliderInt("Max anisotropy", &state.max_anisotropy, 1, 16);
            changed |= ImGui::Checkbox("sRGB", &state.srgb);
            changed |= ImGui::ColorEdit4("Border color", state.border_color.data());
            return changed;
        }

        void draw_int_bool_register_panel(App& app, bool vertex_stage)
        {
            ShaderEntry* entry = vertex_stage ? app.active_vertex() : app.active_pixel();
            const std::string& name = vertex_stage ? app.vs_name : app.ps_name;
            if (!entry || name.empty())
            {
                ImGui::TextUnformatted(vertex_stage ? "No vertex shader selected." : "No pixel shader selected.");
                return;
            }

            ImGui::TextWrapped(
                "D3D9 high-level HLSL cannot bind i# or b# registers. Use float c registers for HLSL values. These controls are assembly-level and "
                "are retained for advanced data exchange.");
            ImGui::Separator();

            std::map<int, std::string> int_labels = constant_labels(entry, 1);
            std::map<int, std::string> bool_labels = constant_labels(entry, 0);
            if (int_labels.empty() && bool_labels.empty())
            {
                ImGui::TextDisabled("No assembly-level integer or boolean constants are reflected for this shader.");
                return;
            }

            auto& int_map = vertex_stage ? app.vs_int_registers[name] : app.ps_int_registers[name];
            auto& bool_map = vertex_stage ? app.vs_bool_registers[name] : app.ps_bool_registers[name];

            if (!int_labels.empty())
            {
                if (ImGui::TreeNodeEx("Assembly integer constants (i#)", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    for (const auto& [index, label] : int_labels)
                    {
                        ImGui::PushID(1000 + index);
                        std::array<int, 4>& values = int_map[index];
                        ImGui::Text("%s (i%d)", label.c_str(), index);
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        if (ImGui::DragInt4("##values", values.data()))
                        {
                            app.mark_state_dirty();
                        }
                        ImGui::PopID();
                    }
                    ImGui::TreePop();
                }
            }

            if (!bool_labels.empty())
            {
                static const char* const components[] = { "x", "y", "z", "w" };
                if (ImGui::TreeNodeEx("Assembly boolean constants (b#)", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    for (const auto& [index, label] : bool_labels)
                    {
                        ImGui::PushID(2000 + index);
                        std::array<int, 4>& values = bool_map[index];
                        ImGui::Text("%s (b%d)", label.c_str(), index);
                        for (int component = 0; component < 4; ++component)
                        {
                            bool flag = values[component] != 0;
                            ImGui::PushID(component);
                            if (ImGui::Checkbox(components[component], &flag))
                            {
                                values[component] = flag ? 1 : 0;
                                app.mark_state_dirty();
                            }
                            ImGui::PopID();
                            if (component < 3)
                            {
                                ImGui::SameLine();
                            }
                        }
                        ImGui::PopID();
                    }
                    ImGui::TreePop();
                }
            }
        }

        void draw_vertex_sampler_panel(App& app)
        {
            ImGui::TextUnformatted("Vertex samplers");
            ImGui::TextDisabled("Vertex texture fetch for vs_3_0. Sampler slots 0-3.");
            for (int index = 0; index < 4; ++index)
            {
                ImGui::PushID(3000 + index);
                auto choice = app.vertex_sampler_choices.find(index);
                std::string current = choice != app.vertex_sampler_choices.end() ? choice->second : std::string();
                if (current.empty())
                {
                    current = "white";
                }

                ImGui::Text("v%d", index);
                ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - 90.0f));
                if (ImGui::BeginCombo("##vertex_texture", app.textures.label_for(current).c_str()))
                {
                    for (const TextureInfo& item : app.textures.items())
                    {
                        bool selected = item.id == current;
                        std::string label = item.label + " (" + std::to_string(item.width) + "x" + std::to_string(item.height) + ")";
                        if (ImGui::Selectable(label.c_str(), selected))
                        {
                            app.vertex_sampler_choices[index] = item.id;
                            app.mark_state_dirty();
                        }
                        if (selected)
                        {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("Default"))
                {
                    app.vertex_sampler_choices[index] = "white";
                    app.mark_state_dirty();
                }

                SamplerState& state = app.vertex_sampler_states[index];
                if (ImGui::TreeNodeEx("State", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    if (draw_sampler_state_controls(state))
                    {
                        app.mark_state_dirty();
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
        }

        void draw_register_table(App& app, bool vertex_stage)
        {
            ShaderEntry* entry = vertex_stage ? app.active_vertex() : app.active_pixel();
            if (!entry)
            {
                ImGui::TextUnformatted(vertex_stage ? "No vertex shader selected." : "No pixel shader selected.");
                return;
            }

            auto& edit = vertex_stage ? app.vs_edit() : app.ps_edit();
            std::map<int, std::string> labels = register_labels(entry);
            std::set<int> used = used_registers(entry);
            int limit = vertex_stage ? 256 : 224;

            ImGui::Checkbox("Used only", &app.show_used_only);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(160.0f);
            char filter[128]{};
            std::snprintf(filter, sizeof(filter), "%s", app.register_filter.c_str());
            if (ImGui::InputTextWithHint("##filter", "filter name or index", filter, sizeof(filter)))
            {
                app.register_filter = filter;
            }
            ImGui::SameLine();
            if (ImGui::Button("Reset stage"))
            {
                edit.base = {};
                edit.overrides.clear();
                app.mark_state_dirty();
            }

            if (ImGui::BeginTable(
                    "##registers", 4,
                    ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp))
            {
                ImGui::TableSetupColumn("Register", ImGuiTableColumnFlags_WidthFixed, 140.0f);
                ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthFixed, 80.0f);
                ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 70.0f);
                ImGui::TableHeadersRow();

                std::string filter_text = lowercase(app.register_filter);

                for (int index = 0; index < limit; ++index)
                {
                    bool is_used = used.find(index) != used.end();
                    if (app.show_used_only && !is_used)
                    {
                        continue;
                    }

                    auto label_it = labels.find(index);
                    std::string label = label_it == labels.end() ? ("c" + std::to_string(index)) : label_it->second;
                    std::string haystack = lowercase(label + " c" + std::to_string(index));
                    if (!filter_text.empty() && haystack.find(filter_text) == std::string::npos)
                    {
                        continue;
                    }

                    ImGui::TableNextRow();
                    ImGui::PushID(index);
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Text("%s", label.c_str());
                    if (is_used)
                    {
                        ImGui::SameLine();
                        ImGui::TextDisabled("*");
                    }

                    bool auto_register = vertex_stage && is_auto_vertex_register(index);
                    auto override_it = edit.overrides.find(index);
                    bool overridden = override_it != edit.overrides.end();

                    ImGui::TableSetColumnIndex(1);
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (auto_register)
                    {
                        if (overridden)
                        {
                            mark_state_if(ImGui::DragFloat4("##value", &override_it->second.x, 0.002f, -FLT_MAX, FLT_MAX, "%.5g"), app);
                        }
                        else
                        {
                            Vec4 value = vertex_stage ? app.vs_registers[index] : app.ps_registers[index];
                            ImGui::TextDisabled(
                                "%s %s %s %s", float_text(value.x).c_str(), float_text(value.y).c_str(), float_text(value.z).c_str(),
                                float_text(value.w).c_str());
                        }
                    }
                    else
                    {
                        mark_state_if(ImGui::DragFloat4("##value", &edit.base[index].x, 0.002f, -FLT_MAX, FLT_MAX, "%.5g"), app);
                    }

                    ImGui::TableSetColumnIndex(2);
                    if (auto_register)
                    {
                        ImGui::TextUnformatted(overridden ? "override" : "auto");
                    }
                    else
                    {
                        ImGui::TextDisabled("user");
                    }

                    ImGui::TableSetColumnIndex(3);
                    if (auto_register)
                    {
                        if (overridden)
                        {
                            if (ImGui::SmallButton("reset"))
                            {
                                edit.overrides.erase(index);
                                app.mark_state_dirty();
                            }
                        }
                        else
                        {
                            if (ImGui::SmallButton("override"))
                            {
                                edit.overrides[index] = app.vs_registers[index];
                                app.mark_state_dirty();
                            }
                        }
                    }
                    else
                    {
                        if (ImGui::SmallButton("zero"))
                        {
                            edit.base[index] = Vec4();
                            app.mark_state_dirty();
                        }
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }

        void draw_sampler_panel(App& app)
        {
            ShaderEntry* entry = app.active_pixel();
            if (!entry)
            {
                ImGui::TextUnformatted("No pixel shader selected.");
                return;
            }
            if (entry->samplers.empty())
            {
                ImGui::TextUnformatted("This pixel shader declares no samplers.");
                return;
            }

            auto& choices = app.sampler_choices[app.ps_name];
            auto& states = app.sampler_states[app.ps_name];
            for (const SamplerInfo& sampler : entry->samplers)
            {
                ImGui::PushID(sampler.index);
                std::string current = choices.count(sampler.index) ? choices[sampler.index] : std::string();
                if (current.empty())
                {
                    current = app.textures.default_for_sampler(app.ps_name, sampler.index, sampler.name);
                    choices[sampler.index] = current;
                }

                ImGui::Text("s%d %s", sampler.index, sampler.name.c_str());
                ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - 150.0f));
                if (ImGui::BeginCombo("##texture", app.textures.label_for(current).c_str()))
                {
                    for (const TextureInfo& item : app.textures.items())
                    {
                        bool selected = item.id == current;
                        std::string label = item.label + " (" + std::to_string(item.width) + "x" + std::to_string(item.height) + ", "
                            + (item.builtin ? "procedural" : "imported") + ")";
                        if (ImGui::Selectable(label.c_str(), selected))
                        {
                            choices[sampler.index] = item.id;
                            app.mark_state_dirty();
                        }
                        if (selected)
                        {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    ImGui::EndCombo();
                }

                ImGui::SameLine();
                if (ImGui::SmallButton("Load..."))
                {
                    app.open_texture_dialog(sampler.index);
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("Default"))
                {
                    choices[sampler.index] = app.textures.default_for_sampler(app.ps_name, sampler.index, sampler.name);
                    app.mark_state_dirty();
                }

                const TextureInfo* info = app.textures.find(current);
                IDirect3DTexture9* texture = app.textures.get(current);
                if (texture && info)
                {
                    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2.0f, 2.0f));
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.10f, 0.11f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.20f, 0.22f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.26f, 0.26f, 0.29f, 1.0f));
                    if (ImGui::ImageButton("##texture_preview", static_cast<ImTextureID>(reinterpret_cast<intptr_t>(texture)), ImVec2(72.0f, 72.0f)))
                    {
                        app.texture_preview_id = current;
                        app.texture_preview_open = true;
                    }
                    ImGui::PopStyleColor(3);
                    ImGui::PopStyleVar();
                    if (ImGui::IsItemHovered())
                    {
                        ImGui::SetTooltip("Click to preview");
                    }
                    ImGui::SameLine();
                    ImGui::BeginGroup();
                    ImGui::TextUnformatted(info->label.c_str());
                    ImGui::TextDisabled("%d x %d  |  %s", info->width, info->height, info->builtin ? "procedural" : "imported");
                    if (!info->description.empty())
                    {
                        ImGui::TextWrapped("%s", info->description.c_str());
                    }
                    if (info->id == "cloud_noise")
                    {
                        ImGui::TextDisabled("R detail  |  G base  |  B warp");
                    }
                    ImGui::EndGroup();
                }

                SamplerState& state = states[sampler.index];
                if (ImGui::TreeNodeEx("State", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    if (draw_sampler_state_controls(state))
                    {
                        app.mark_state_dirty();
                    }
                    ImGui::TreePop();
                }

                ImGui::PopID();
                ImGui::Separator();
            }
        }

        void draw_surface_tab(App& app)
        {
            ImGui::PushID("surface");
            int surface_index = 0;
            for (int i = 0; i < static_cast<int>(std::size(kSurfaces)); ++i)
            {
                if (kSurfaces[i] == app.surface)
                {
                    surface_index = i;
                }
            }

            if (ImGui::Combo("Surface type", &surface_index, kSurfaceLabels, static_cast<int>(std::size(kSurfaces))))
            {
                app.set_surface(kSurfaces[surface_index]);
            }

            SurfaceParams& params = app.surface_params;
            if (app.surface == SurfaceType::Terrain)
            {
                mark_if(ImGui::DragFloat("Size", &params.size, 4.0f, 64.0f, 8192.0f, "%.0f"), app);
                mark_if(ImGui::SliderInt("Grid", &params.grid, 8, 512), app);
                mark_if(ImGui::DragFloat("Height amplitude", &params.height_amplitude, 0.2f, 0.0f, 200.0f, "%.1f"), app);
                mark_if(ImGui::DragFloat("Height frequency", &params.height_frequency, 0.0002f, 0.0002f, 0.2f, "%.4f"), app);
                mark_if(ImGui::SliderInt("Height seed", &params.height_seed, 0, 999), app);
                mark_if(ImGui::SliderFloat("Amount", &params.amount, 0.0f, 1.0f, "%.2f"), app);
                mark_if(ImGui::SliderFloat("Amount variation", &params.amount_variation, 0.0f, 1.0f, "%.2f"), app);
                mark_if(ImGui::SliderFloat("Cover", &params.cover, 0.0f, 1.0f, "%.2f"), app);
                mark_if(ImGui::DragFloat("Depth", &params.depth, 0.1f, 0.0f, 64.0f, "%.1f"), app);
                mark_if(ImGui::Checkbox("Bake vertex light", &params.vertex_light), app);
            }
            else if (app.surface == SurfaceType::Sky || app.surface == SurfaceType::SkyDome)
            {
                mark_if(ImGui::DragFloat("Radius", &params.sky_radius, 4.0f, 1.0f, 100000.0f, "%.0f"), app);
                mark_if(ImGui::DragFloat("Height", &params.sky_height, 1.0f, -10000.0f, 100000.0f, "%.0f"), app);
                mark_if(ImGui::DragFloat("Tile", &params.sky_tile, 2.0f, 1.0f, 100000.0f, "%.0f"), app);
                mark_if(ImGui::DragFloat("Scroll U", &params.sky_scroll_u, 0.002f, -100.0f, 100.0f, "%.4f"), app);
                mark_if(ImGui::DragFloat("Scroll V", &params.sky_scroll_v, 0.002f, -100.0f, 100.0f, "%.4f"), app);
                mark_state_if(ImGui::Checkbox("Sync radius from C3.w", &app.sync_sky_radius), app);
                ImGui::SameLine();
                if (ImGui::Button("Fit to C3.w"))
                {
                    app.fit_sky_radius_to_register();
                }
                if (app.surface == SurfaceType::SkyDome)
                {
                    mark_if(ImGui::SliderInt("Segments", &params.sky_segments, 8, 256), app);
                    mark_if(ImGui::SliderInt("Rings", &params.sky_rings, 4, 128), app);
                    mark_if(ImGui::Checkbox("Limit elevation", &params.sky_elevation_limit), app);
                }
            }
            else if (app.surface == SurfaceType::Object)
            {
                mark_if(ImGui::DragFloat3("Box size", &params.box_size.x, 1.0f, 1.0f, 10000.0f, "%.0f"), app);
                mark_if(ImGui::SliderInt("Subdivisions", &params.box_subdivisions, 1, 16), app);
            }
            else
            {
                ImGui::TextWrapped(
                    "Screen surface ignores the selected vertex shader and draws the pixel shader "
                    "across the full render target.");
            }

            ImGui::Separator();
            bool auto_model = params.auto_model_translation;
            if (ImGui::Checkbox("Auto model matrix data", &auto_model))
            {
                params.auto_model_translation = auto_model;
                app.mark_mesh_dirty();
            }
            ImGui::TextWrapped(
                "Terrain uses (cover, 0, depth). Sky uses the eye position. The active vertex shader "
                "reads this surface data from cModel[0][3].");
            if (!params.auto_model_translation)
            {
                if (ImGui::DragFloat3("Model translation", &params.model_translation.x, 0.1f, -100000.0f, 100000.0f, "%.2f"))
                {
                    app.mark_state_dirty();
                }
            }
            Vec3 applied = params.model_translation;
            if (params.auto_model_translation)
            {
                if (app.surface == SurfaceType::Terrain)
                {
                    applied = { params.cover, 0.0f, params.depth };
                }
                else if (app.surface == SurfaceType::Sky || app.surface == SurfaceType::SkyDome)
                {
                    applied = app.camera.eye;
                }
                else
                {
                    applied = { 0.0f, 0.0f, 0.0f };
                }
            }
            ImGui::Text("cModel translation: %.3f %.3f %.3f", applied.x, applied.y, applied.z);
            ImGui::Text("Mesh: %zu vertices, %zu triangles", app.mesh.vertices.size(), app.mesh.indices.size() / 3);
            ImGui::PopID();
        }

        void draw_material_tab(App& app)
        {
            int blend_index = static_cast<int>(app.render_state.blend);
            const char* blends[] = { "opaque", "alpha", "additive", "premultiplied" };
            if (ImGui::Combo("Blend", &blend_index, blends, static_cast<int>(std::size(blends))))
            {
                app.render_state.blend = static_cast<BlendMode>(blend_index);
                app.mark_state_dirty();
            }

            int cull_index = static_cast<int>(app.render_state.cull);
            const char* culls[] = { "none", "back", "front" };
            if (ImGui::Combo("Cull", &cull_index, culls, static_cast<int>(std::size(culls))))
            {
                app.render_state.cull = static_cast<CullMode>(cull_index);
                app.mark_state_dirty();
            }

            mark_state_if(ImGui::Checkbox("Animate preset registers", &app.animate), app);
            mark_state_if(ImGui::Checkbox("Depth test", &app.render_state.depth_test), app);
            mark_state_if(ImGui::Checkbox("Depth write", &app.render_state.depth_write), app);
            mark_state_if(ImGui::Checkbox("Wireframe", &app.render_state.wireframe), app);
            mark_state_if(ImGui::ColorEdit3("Horizon color", &app.render_state.clear_color.x), app);
            mark_state_if(ImGui::Checkbox("Gradient background", &app.gradient_background), app);

            ImGui::Separator();
            ImGui::SetNextItemWidth(160.0f);
            int width = app.pending_scene_width;
            int height = app.pending_scene_height;
            bool size_changed = false;
            size_changed |= ImGui::DragInt("Width", &width, 1.0f, 16, 8192);
            size_changed |= ImGui::DragInt("Height", &height, 1.0f, 16, 8192);
            if (size_changed)
            {
                app.pending_scene_width = width;
                app.pending_scene_height = height;
                app.mark_state_dirty();
            }
            ImGui::Text("Render target: %dx%d", app.scene_width, app.scene_height);

            if (ImGui::Button("Save state"))
            {
                std::string error;
                if (app.save_state(&error))
                {
                    app.status = "state saved";
                    app.project_error.clear();
                }
                else
                {
                    app.status = error;
                    app.project_error = error;
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Capture PNG"))
            {
                std::string error;
                std::string path = app.default_capture_path();
                if (!app.capture_now(path, error))
                {
                    app.status = error;
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Reload shaders"))
            {
                app.reload_shaders();
            }
        }

        void draw_camera_tab(App& app)
        {
            ImGui::PushID("camera");
            Camera& camera = app.camera;
            mark_state_if(ImGui::DragFloat3("Target", &camera.target.x, 0.5f, -100000.0f, 100000.0f, "%.1f"), app);
            mark_state_if(ImGui::DragFloat("Yaw", &camera.yaw_degrees, 0.25f, -360.0f, 360.0f, "%.1f"), app);
            mark_state_if(ImGui::DragFloat("Pitch", &camera.pitch_degrees, 0.25f, -89.0f, 89.0f, "%.1f"), app);
            mark_state_if(ImGui::DragFloat("Distance", &camera.distance, 0.5f, 0.001f, 100000.0f, "%.2f"), app);
            mark_state_if(ImGui::DragFloat("Field of view", &camera.fov_degrees, 0.25f, 10.0f, 140.0f, "%.1f"), app);
            mark_state_if(ImGui::DragFloat("Near", &camera.near_plane, 0.01f, 0.001f, 1000.0f, "%.3f"), app);
            mark_state_if(ImGui::DragFloat("Far", &camera.far_plane, 10.0f, 1.0f, 200000.0f, "%.0f"), app);

            ImGui::Text("Eye: %.2f %.2f %.2f", camera.eye.x, camera.eye.y, camera.eye.z);
            ImGui::Text("Forward: %.2f %.2f %.2f", camera.forward.x, camera.forward.y, camera.forward.z);
            ImGui::TextWrapped(
                "Left drag orbits. Middle drag or shift+left drag pans. Wheel zooms; on sky surfaces the "
                "wheel changes the field of view.");
            if (ImGui::Button("Reset to preset"))
            {
                app.reset_camera_to_preset();
                app.mark_state_dirty();
            }
            ImGui::SameLine();
            if (ImGui::Button("Look at origin"))
            {
                camera.target = { 0.0f, 0.0f, 0.0f };
                camera.update();
                app.mark_state_dirty();
            }
            ImGui::PopID();
        }

        void draw_light_tab(App& app)
        {
            ImGui::PushID("light");
            SurfaceParams& params = app.surface_params;
            float azimuth = degrees(std::atan2(params.sun_direction.y, params.sun_direction.x));
            float elevation = degrees(std::asin(std::clamp(params.sun_direction.z, -1.0f, 1.0f)));
            bool changed = false;
            if (ImGui::SliderFloat("Sun azimuth", &azimuth, -180.0f, 180.0f, "%.1f"))
            {
                params.sun_direction = spherical_direction(azimuth, elevation);
                changed = true;
            }
            if (ImGui::SliderFloat("Sun elevation", &elevation, -10.0f, 90.0f, "%.1f"))
            {
                params.sun_direction = spherical_direction(azimuth, elevation);
                changed = true;
            }
            changed |= ImGui::ColorEdit3("Sun color", &params.sun_color.x);
            changed |= ImGui::SliderFloat("Sun intensity", &params.sun_intensity, 0.0f, 8.0f, "%.2f");
            changed |= ImGui::ColorEdit3("Ambient", &params.ambient_color.x);
            changed |= ImGui::Checkbox("Bake vertex light", &params.vertex_light);
            mark_if(changed, app);

            auto& edit = app.ps_edit();
            ImGui::Separator();
            ImGui::TextUnformatted("Pixel shader registers c0-c2");
            ImGui::TextDisabled("Generic pixel constants. Examples use these for tint and glow.");
            mark_state_if(ImGui::DragFloat3("c0.xyz", &edit.base[0].x, 1.0f, -100000.0f, 100000.0f, "%.1f"), app);
            mark_state_if(ImGui::DragFloat("c0.w", &edit.base[0].w, 1.0f, 1.0f, 100000.0f, "%.1f"), app);
            mark_state_if(ImGui::ColorEdit3("c1.rgb", &edit.base[1].x), app);
            mark_state_if(ImGui::DragFloat("c1.w", &edit.base[1].w, 0.01f, -2.0f, 1.0f, "%.3f"), app);
            mark_state_if(ImGui::DragFloat3("c2.xyz", &edit.base[2].x, 0.01f, -1.0f, 1.0f, "%.3f"), app);
            mark_state_if(ImGui::DragFloat("c2.w", &edit.base[2].w, 0.01f, -2.0f, 1.0f, "%.3f"), app);
            ImGui::PopID();
        }

        void draw_inspector_panel_impl(App& app)
        {
            if (!ImGui::BeginTabBar("##tabs", ImGuiTabBarFlags_FittingPolicyScroll))
            {
                return;
            }
            ImGuiTabItemFlags node_flags = 0;
            if (app.focus_node_inspector)
            {
                node_flags |= ImGuiTabItemFlags_SetSelected;
                app.focus_node_inspector = false;
            }
            if (ImGui::BeginTabItem("Node", nullptr, node_flags))
            {
                app.draw_node_inspector();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Scene"))
            {
                draw_surface_tab(app);
                ImGui::Separator();
                draw_camera_tab(app);
                ImGui::Separator();
                draw_light_tab(app);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Material"))
            {
                draw_material_tab(app);
                ImGui::Separator();
                int stage = app.register_stage;
                if (ImGui::RadioButton("Pixel", &stage, 0))
                {
                    app.register_stage = stage;
                }
                ImGui::SameLine();
                if (ImGui::RadioButton("Vertex", &stage, 1))
                {
                    app.register_stage = stage;
                }
                ImGui::BeginChild("##register_child", ImVec2(0.0f, 260.0f), ImGuiChildFlags_None);
                draw_register_table(app, app.register_stage == 1);
                ImGui::EndChild();
                ImGui::Separator();
                draw_int_bool_register_panel(app, app.register_stage == 1);
                ImGui::Separator();
                draw_sampler_panel(app);
                ImGui::Separator();
                draw_vertex_sampler_panel(app);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    } // namespace

    void draw_inspector_panel(PanelContext& context)
    {
        draw_inspector_panel_impl(context.app);
    }
} // namespace psl