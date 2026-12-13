#include "app/app.h"
#include "imgui.h"
#include "imgui_node_editor.h"

#include <algorithm>
#include <cmath>
#include <commdlg.h>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace psl
{
    namespace
    {
        namespace ed = ax::NodeEditor;

        constexpr std::uint64_t kPinNodeShift = 24;
        constexpr std::uint64_t kPinInputBit = 1ull << 23;
        constexpr std::uint64_t kPinPortMask = (1ull << 23) - 1;

        ed::EditorContext* g_editor = nullptr;
        bool g_style_initialized = false;
        Graph* g_positioned_graph = nullptr;
        std::string g_positioned_path;
        std::set<NodeId> g_positioned_nodes;
        ImVec2 g_create_position;
        char g_create_filter[128]{};

        PinId encode_pin(NodeId node, bool input, int port)
        {
            return (node << kPinNodeShift) | (input ? kPinInputBit : 0ull) | (static_cast<std::uint64_t>(port) & kPinPortMask);
        }

        NodeId pin_node(PinId pin)
        {
            return pin >> kPinNodeShift;
        }

        bool pin_is_input(PinId pin)
        {
            return (pin & kPinInputBit) != 0;
        }

        int pin_port(PinId pin)
        {
            return static_cast<int>(pin & kPinPortMask);
        }

        ImVec4 category_color(const std::string& category)
        {
            if (category == "Output")
            {
                return ImVec4(0.30f, 0.20f, 0.12f, 1.0f);
            }
            if (category == "Geometry")
            {
                return ImVec4(0.12f, 0.22f, 0.34f, 1.0f);
            }
            if (category == "Bindings")
            {
                return ImVec4(0.24f, 0.16f, 0.30f, 1.0f);
            }
            if (category == "Math")
            {
                return ImVec4(0.13f, 0.25f, 0.17f, 1.0f);
            }
            if (category == "Inputs")
            {
                return ImVec4(0.12f, 0.25f, 0.28f, 1.0f);
            }
            if (category == "Script")
            {
                return ImVec4(0.28f, 0.24f, 0.12f, 1.0f);
            }
            if (category == "Camera")
            {
                return ImVec4(0.20f, 0.18f, 0.32f, 1.0f);
            }
            if (category == "Lighting")
            {
                return ImVec4(0.30f, 0.24f, 0.10f, 1.0f);
            }
            return ImVec4(0.18f, 0.18f, 0.20f, 1.0f);
        }

        void initialize_editor()
        {
            if (g_editor)
            {
                return;
            }
            ed::Config config;
            config.SettingsFile = nullptr;
            g_editor = ed::CreateEditor(&config);
        }

        void initialize_editor_style()
        {
            if (g_style_initialized)
            {
                return;
            }
            ed::Style& style = ed::GetStyle();
            style.Colors[ed::StyleColor_Bg] = ImVec4(0.07f, 0.07f, 0.08f, 1.00f);
            style.Colors[ed::StyleColor_Grid] = ImVec4(0.28f, 0.29f, 0.32f, 0.38f);
            style.Colors[ed::StyleColor_NodeBg] = ImVec4(0.14f, 0.14f, 0.15f, 1.00f);
            style.Colors[ed::StyleColor_NodeBorder] = ImVec4(0.03f, 0.03f, 0.03f, 1.00f);
            style.Colors[ed::StyleColor_HovNodeBorder] = ImVec4(1.00f, 0.66f, 0.20f, 1.00f);
            style.Colors[ed::StyleColor_SelNodeBorder] = ImVec4(1.00f, 0.72f, 0.25f, 1.00f);
            style.Colors[ed::StyleColor_HovLinkBorder] = ImVec4(1.00f, 0.66f, 0.20f, 1.00f);
            style.Colors[ed::StyleColor_SelLinkBorder] = ImVec4(1.00f, 0.72f, 0.25f, 1.00f);
            style.Colors[ed::StyleColor_HighlightLinkBorder] = ImVec4(1.00f, 0.55f, 0.15f, 1.00f);
            style.Colors[ed::StyleColor_PinRect] = ImVec4(0.78f, 0.78f, 0.82f, 1.00f);
            style.Colors[ed::StyleColor_PinRectBorder] = ImVec4(0.05f, 0.05f, 0.05f, 1.00f);
            style.Colors[ed::StyleColor_GroupBg] = ImVec4(0.18f, 0.18f, 0.20f, 0.35f);
            style.Colors[ed::StyleColor_GroupBorder] = ImVec4(0.35f, 0.35f, 0.38f, 0.60f);
            style.NodePadding = ImVec4(8.0f, 8.0f, 8.0f, 8.0f);
            style.NodeBorderWidth = 1.5f;
            style.PinRounding = 4.0f;
            style.PinBorderWidth = 1.5f;
            style.LinkStrength = 120.0f;
            g_style_initialized = true;
        }

        GraphDocument* workflow_document(App& app)
        {
            if (app.workflow_kind == GraphKind::Scene)
            {
                return app.scene_graph.loaded ? &app.scene_graph : nullptr;
            }
            return app.active_shader_document();
        }

        void touch_graph(App& app, GraphDocument& document)
        {
            app.push_graph_undo(document);
            document.dirty = true;
            document.last_values.clear();
            if (document.graph.kind == GraphKind::Scene)
            {
                app.workflow_scene_dirty = true;
            }
            app.workflow_error.clear();
        }

        std::string value_preview(const Value& value)
        {
            char buffer[160]{};
            switch (value.type)
            {
                case PortType::Float:
                    std::snprintf(buffer, sizeof(buffer), "%.4g", value.number);
                    return buffer;
                case PortType::Int:
                    std::snprintf(buffer, sizeof(buffer), "%d", value.integer);
                    return buffer;
                case PortType::Bool:
                    return value.boolean ? "true" : "false";
                case PortType::Vec2:
                    std::snprintf(buffer, sizeof(buffer), "(%.3g, %.3g)", value.vec2.x, value.vec2.y);
                    return buffer;
                case PortType::Vec3:
                    std::snprintf(buffer, sizeof(buffer), "(%.3g, %.3g, %.3g)", value.vec3.x, value.vec3.y, value.vec3.z);
                    return buffer;
                case PortType::Vec4:
                case PortType::Color:
                    std::snprintf(buffer, sizeof(buffer), "(%.3g, %.3g, %.3g, %.3g)", value.vec4.x, value.vec4.y, value.vec4.z, value.vec4.w);
                    return buffer;
                case PortType::Matrix:
                    return "mat4";
                case PortType::Texture:
                    return value.text.empty() ? "(none)" : value.text;
                case PortType::Mesh:
                    if (!value.mesh)
                    {
                        return "(no mesh)";
                    }
                    std::snprintf(buffer, sizeof(buffer), "mesh %zu v / %zu tris", value.mesh->vertices.size(), value.mesh->indices.size() / 3);
                    return buffer;
                case PortType::String:
                    return value.text.empty() ? "(empty)" : value.text;
                case PortType::Pass:
                    if (!value.pass)
                    {
                        return "(no pass)";
                    }
                    std::snprintf(buffer, sizeof(buffer), "%zu pass%s", value.pass->passes.size(), value.pass->passes.size() == 1 ? "" : "es");
                    return buffer;
                case PortType::Lighting:
                    if (!value.lighting)
                    {
                        return "(no lighting)";
                    }
                    if (value.lighting->has_sun && value.lighting->has_ambient)
                    {
                        return "sun + ambient";
                    }
                    return value.lighting->has_sun ? "sun" : "ambient";
                case PortType::Object:
                    if (!value.object || !value.object->mesh)
                    {
                        return "(no object)";
                    }
                    std::snprintf(
                        buffer, sizeof(buffer), "%s / %zu tris", value.object->material.empty() ? "(no material)" : value.object->material.c_str(),
                        value.object->mesh->indices.size() / 3);
                    return buffer;
                case PortType::Scene:
                    if (!value.scene)
                    {
                        return "(no scene)";
                    }
                    std::snprintf(buffer, sizeof(buffer), "%zu object%s", value.scene->size(), value.scene->size() == 1 ? "" : "s");
                    return buffer;
                case PortType::Post:
                    if (!value.post)
                    {
                        return "(no post)";
                    }
                    std::snprintf(buffer, sizeof(buffer), "%zu stage%s", value.post->size(), value.post->size() == 1 ? "" : "s");
                    return buffer;
            }
            return {};
        }

        void draw_matrix_value(const Mat4& matrix)
        {
            if (ImGui::BeginTable(
                    "##matrix", 4,
                    ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_BordersInnerV
                        | ImGuiTableFlags_BordersInnerH))
            {
                for (int column = 0; column < 4; ++column)
                {
                    ImGui::TableSetupColumn(nullptr, ImGuiTableColumnFlags_WidthStretch);
                }
                for (int row = 0; row < 4; ++row)
                {
                    ImGui::TableNextRow();
                    for (int column = 0; column < 4; ++column)
                    {
                        ImGui::TableNextColumn();
                        ImGui::Text("%.3g", matrix.m[row][column]);
                    }
                }
                ImGui::EndTable();
            }
        }

        void draw_pin_values(const char* table_id, const std::vector<PortDef>& ports, const std::vector<Value>* values)
        {
            if (ports.empty())
            {
                ImGui::TextDisabled("(none)");
                return;
            }
            if (!values)
            {
                ImGui::TextDisabled("(not evaluated)");
                return;
            }
            ImGui::PushID(table_id);
            ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(2.0f, 2.0f));
            if (ImGui::BeginTable("##pin_values", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings))
            {
                ImGui::TableSetupColumn("pin", ImGuiTableColumnFlags_WidthStretch, 0.75f);
                ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 1.25f);
                for (int index = 0; index < static_cast<int>(ports.size()); ++index)
                {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(ports[index].name.c_str());
                    ImGui::TableNextColumn();
                    if (index < static_cast<int>(values->size()))
                    {
                        const Value& value = (*values)[index];
                        if (value.type == PortType::Matrix)
                        {
                            ImGui::PushID(index);
                            draw_matrix_value(value.matrix);
                            ImGui::PopID();
                        }
                        else
                        {
                            ImGui::TextColored(ImVec4(0.70f, 0.86f, 0.72f, 1.0f), "%s", value_preview(value).c_str());
                        }
                    }
                    else
                    {
                        ImGui::TextDisabled("-");
                    }
                }
                ImGui::EndTable();
            }
            ImGui::PopStyleVar();
            ImGui::PopID();
        }

        std::string parameter_preview(const Node& node)
        {
            if (node.type == "shader.program")
            {
                return node.params.get_string("name", "Main") + ": " + node.params.get_string("pixel") + " / " + node.params.get_string("vertex");
            }
            if (node.type == "shader.pass")
            {
                return "Pass chain";
            }
            if (node.type == "shader.register")
            {
                return "c" + std::to_string(node.params.get_int("index", 0)) + "." + node.params.get_string("component", "all");
            }
            if (node.type == "shader.sampler")
            {
                return "s" + std::to_string(node.params.get_int("index", 0)) + " " + node.params.get_string("texture");
            }
            if (node.type == "shader.float")
            {
                return std::to_string(node.params.get_number("value", 0.0));
            }
            if (node.type == "shader.vector")
            {
                return "(" + std::to_string(node.params.get_number("x", 0.0)) + ", " + std::to_string(node.params.get_number("y", 0.0)) + ", "
                    + std::to_string(node.params.get_number("z", 0.0)) + ", " + std::to_string(node.params.get_number("w", 1.0)) + ")";
            }
            if (node.type == "scene.object")
            {
                return node.params.get_string("material") + " / " + node.params.get_string("surface");
            }
            if (node.type == "scene.output")
            {
                return "final";
            }
            if (node.type == "scene.terrain")
            {
                return "grid " + std::to_string(node.params.get_int("grid", 224));
            }
            if (node.type == "scene.primitive")
            {
                return node.params.get_string("surface");
            }
            if (node.type == "scene.bsp")
            {
                return file_name(node.params.get_string("path"));
            }
            if (node.type == "shader.lua")
            {
                return node.params.get_string("script");
            }
            return {};
        }

        void draw_pin(const PortDef& port, NodeId node, bool input, int index)
        {
            ed::BeginPin(ed::PinId(encode_pin(node, input, index)), input ? ed::PinKind::Input : ed::PinKind::Output);
            ed::PinPivotAlignment(input ? ImVec2(0.0f, 0.5f) : ImVec2(1.0f, 0.5f));
            ImGui::TextUnformatted(port.name.c_str());
            ed::EndPin();
        }

        void draw_node(App& app, GraphDocument& document, Node& node, const NodeDef& definition)
        {
            if (g_positioned_graph != &document.graph)
            {
                g_positioned_graph = &document.graph;
                g_positioned_nodes.clear();
            }
            if (g_positioned_nodes.insert(node.id).second)
            {
                ed::SetNodePosition(ed::NodeId(node.id), ImVec2(node.position.x, node.position.y));
            }

            ed::PushStyleColor(ed::StyleColor_NodeBg, category_color(definition.category));
            ed::BeginNode(ed::NodeId(node.id));
            ImGui::TextUnformatted(definition.label.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%s", definition.category.c_str());
            ImGui::Spacing();

            std::string preview = parameter_preview(node);
            const ImGuiStyle& style = ImGui::GetStyle();
            const float title_width = ImGui::CalcTextSize(definition.label.c_str()).x + style.ItemSpacing.x
                + ImGui::CalcTextSize(definition.category.c_str()).x;
            const float preview_width = preview.empty() ? 0.0f : ImGui::CalcTextSize(preview.c_str()).x;
            float max_input_width = 0.0f;
            for (const PortDef& input : definition.inputs)
            {
                max_input_width = std::max(max_input_width, ImGui::CalcTextSize(input.name.c_str()).x);
            }
            float max_output_width = 0.0f;
            for (const PortDef& output : definition.outputs)
            {
                max_output_width = std::max(max_output_width, ImGui::CalcTextSize(output.name.c_str()).x);
            }
            float ports_width = max_input_width + max_output_width;
            if (max_input_width > 0.0f && max_output_width > 0.0f)
            {
                ports_width += style.ItemSpacing.x * 2.0f;
            }
            const float content_width = std::max({ title_width, preview_width, ports_width, 140.0f });

            const int rows = static_cast<int>(std::max(definition.inputs.size(), definition.outputs.size()));
            for (int row = 0; row < rows; ++row)
            {
                const bool has_input = row < static_cast<int>(definition.inputs.size());
                const bool has_output = row < static_cast<int>(definition.outputs.size());
                if (!has_input && has_output)
                {
                    ImGui::Dummy(ImVec2(0.0f, ImGui::GetTextLineHeight()));
                }
                if (has_input)
                {
                    draw_pin(definition.inputs[row], node.id, true, row);
                }
                if (has_output)
                {
                    const float output_width = ImGui::CalcTextSize(definition.outputs[row].name.c_str()).x;
                    ImGui::SameLine(std::max(content_width - output_width, 0.0f));
                    draw_pin(definition.outputs[row], node.id, false, row);
                }
            }

            if (!preview.empty())
            {
                ImGui::TextDisabled("%s", preview.c_str());
            }
            if (ed::IsNodeSelected(ed::NodeId(node.id)))
            {
                app.selected_node = node.id;
                app.selected_annotation = 0;
            }
            ed::EndNode();
            ed::PopStyleColor();

            ImVec2 position = ed::GetNodePosition(ed::NodeId(node.id));
            if (position.x != node.position.x || position.y != node.position.y)
            {
                app.push_graph_undo(document);
                node.position = { position.x, position.y };
                document.dirty = true;
            }
        }

        void ensure_annotation_positioned(Graph& graph, Annotation& annotation)
        {
            if (g_positioned_graph != &graph)
            {
                g_positioned_graph = &graph;
                g_positioned_nodes.clear();
            }
            ed::SetNodeZPosition(ed::NodeId(annotation.id), static_cast<float>(annotation.z));
            if (g_positioned_nodes.insert(annotation.id).second)
            {
                ed::SetNodePosition(ed::NodeId(annotation.id), ImVec2(annotation.position.x, annotation.position.y));
                if (annotation.kind == AnnotationKind::Group)
                {
                    ed::SetGroupSize(ed::NodeId(annotation.id), ImVec2(annotation.size.x, annotation.size.y));
                }
            }
        }

        void draw_wrapped_text(const char* text, float wrap_width)
        {
            const char* cursor = text;
            const char* end = text + std::strlen(text);
            const float font_scale = ImGui::GetFontSize() / std::max(ImGui::GetFont()->FontSize, 1.0f);
            while (cursor < end)
            {
                if (*cursor == '\n')
                {
                    ImGui::NewLine();
                    ++cursor;
                    continue;
                }

                const char* line_end = ImGui::GetFont()->CalcWordWrapPositionA(font_scale, cursor, end, wrap_width);
                const char* newline = static_cast<const char*>(std::memchr(cursor, '\n', static_cast<std::size_t>(line_end - cursor)));
                if (newline != nullptr)
                {
                    line_end = newline;
                }
                if (line_end == cursor)
                {
                    line_end = cursor + 1;
                }
                ImGui::TextUnformatted(cursor, line_end);
                cursor = line_end;
                if (newline != nullptr)
                {
                    ++cursor;
                    continue;
                }
                while (cursor < end && (*cursor == ' ' || *cursor == '\t'))
                {
                    ++cursor;
                }
            }
        }

        void draw_annotation(App& app, GraphDocument& document, Annotation& annotation)
        {
            ensure_annotation_positioned(document.graph, annotation);
            if (annotation.kind == AnnotationKind::Group)
            {
                ed::PushStyleColor(
                    ed::StyleColor_GroupBg,
                    ImVec4(annotation.color.x * 0.55f, annotation.color.y * 0.55f, annotation.color.z * 0.55f, 0.22f * annotation.color.w));
                ed::PushStyleColor(
                    ed::StyleColor_GroupBorder, ImVec4(annotation.color.x, annotation.color.y, annotation.color.z, 0.75f * annotation.color.w));
                ed::BeginNode(ed::NodeId(annotation.id));
                ed::Group(ImVec2(annotation.size.x, annotation.size.y));
                ed::EndNode();
                ed::PopStyleColor(2);

                ImVec2 node_size = ed::GetNodeSize(ed::NodeId(annotation.id));
                ImVec4 padding = ed::GetStyle().NodePadding;
                float width = node_size.x - (padding.x + padding.z);
                float height = node_size.y - (padding.y + padding.w);
                if (width > 0.0f && height > 0.0f)
                {
                    width = std::clamp(width, 64.0f, 20000.0f);
                    height = std::clamp(height, 64.0f, 20000.0f);
                }
                if (width > 0.0f && height > 0.0f && (width != annotation.size.x || height != annotation.size.y))
                {
                    annotation.size = { width, height };
                    document.dirty = true;
                }

                ImVec2 position = ed::GetNodePosition(ed::NodeId(annotation.id));
                if (position.x != annotation.position.x || position.y != annotation.position.y)
                {
                    app.push_graph_undo(document);
                    annotation.position = { position.x, position.y };
                    document.dirty = true;
                }

                if (ImDrawList* draw_list = ed::GetNodeBackgroundDrawList(ed::NodeId(annotation.id)))
                {
                    float zoom = ed::GetCurrentZoom();
                    if (!(zoom > 0.001f))
                    {
                        zoom = 1.0f;
                    }
                    ImVec2 group_min(position.x + padding.x, position.y + padding.y);
                    float header_height = std::min(18.0f / zoom, annotation.size.y);
                    ImVec2 header_min = group_min;
                    ImVec2 header_max(group_min.x + annotation.size.x, group_min.y + header_height);
                    ImU32 header_color = ImGui::ColorConvertFloat4ToU32(
                        ImVec4(annotation.color.x * 0.55f, annotation.color.y * 0.55f, annotation.color.z * 0.55f, 0.65f));
                    ImU32 text_color = ImGui::ColorConvertFloat4ToU32(ImVec4(
                        std::min(1.0f, annotation.color.x + 0.35f), std::min(1.0f, annotation.color.y + 0.35f),
                        std::min(1.0f, annotation.color.z + 0.35f), 1.0f));
                    draw_list->AddRectFilled(header_min, header_max, header_color);
                    float font_size = ImGui::GetFontSize() / zoom;
                    draw_list->PushClipRect(header_min, header_max, true);
                    draw_list->AddText(
                        ImGui::GetFont(), font_size, ImVec2(group_min.x + 8.0f / zoom, group_min.y + 2.0f / zoom), text_color,
                        annotation.text.c_str());
                    draw_list->PopClipRect();
                }

                if (ed::IsNodeSelected(ed::NodeId(annotation.id)))
                {
                    app.selected_node = annotation.id;
                    app.selected_annotation = annotation.id;
                }
            }
            else
            {
                ed::PushStyleColor(
                    ed::StyleColor_NodeBg, ImVec4(annotation.color.x * 0.30f, annotation.color.y * 0.30f, annotation.color.z * 0.30f, 1.0f));
                ed::BeginNode(ed::NodeId(annotation.id));
                ImGui::TextColored(ImVec4(annotation.color.x, annotation.color.y, annotation.color.z, 1.0f), "Comment");
                ImGui::Spacing();
                const float wrap = annotation.size.x < 60.0f ? 60.0f : annotation.size.x;
                draw_wrapped_text(annotation.text.empty() ? "(empty comment)" : annotation.text.c_str(), wrap);
                if (ed::IsNodeSelected(ed::NodeId(annotation.id)))
                {
                    app.selected_node = annotation.id;
                    app.selected_annotation = annotation.id;
                }
                ed::EndNode();
                ed::PopStyleColor();

                ImVec2 position = ed::GetNodePosition(ed::NodeId(annotation.id));
                if (position.x != annotation.position.x || position.y != annotation.position.y)
                {
                    app.push_graph_undo(document);
                    annotation.position = { position.x, position.y };
                    document.dirty = true;
                }
            }
        }

        std::vector<NodeId> selected_node_ids();
        void fit_group_to_nodes(App& app, GraphDocument& document, Annotation& group);
        void group_selected_nodes(App& app, GraphDocument& document, NodeId extra);

        void show_create_node_popup(App& app, GraphDocument& document)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
            ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.09f, 0.09f, 0.11f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.30f, 0.30f, 0.36f, 1.0f));
            ImGui::SetNextWindowSize(ImVec2(360.0f, 440.0f), ImGuiCond_Appearing);
            if (!ImGui::BeginPopup("##create_node"))
            {
                ImGui::PopStyleColor(2);
                ImGui::PopStyleVar(2);
                return;
            }
            ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.30f, 1.0f), "Add Node");
            ImGui::TextDisabled("%s workflow", document.graph.kind == GraphKind::Scene ? "Scene" : "Shader");
            ImGui::Spacing();
            const float annotation_gap = ImGui::GetStyle().ItemSpacing.x;
            const float annotation_available = std::max(ImGui::GetContentRegionAvail().x - 1.0f, 1.0f);
            const float annotation_left_width = std::floor(std::max((annotation_available - annotation_gap) * 0.5f, 1.0f));
            const float annotation_right_width = std::max(annotation_available - annotation_gap - annotation_left_width, 1.0f);
            if (ImGui::Button("Add Comment", ImVec2(annotation_left_width, 0.0f)))
            {
                Annotation annotation;
                annotation.kind = AnnotationKind::Comment;
                annotation.position = { g_create_position.x, g_create_position.y };
                annotation.text = "Comment";
                NodeId id = document.graph.add_annotation(annotation);
                g_positioned_nodes.erase(id);
                app.selected_node = id;
                app.selected_annotation = id;
                touch_graph(app, document);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Add Group", ImVec2(annotation_right_width, 0.0f)))
            {
                Annotation annotation;
                annotation.kind = AnnotationKind::Group;
                annotation.position = { g_create_position.x, g_create_position.y };
                annotation.text = "Group";
                annotation.z = -1;
                NodeId id = document.graph.add_annotation(annotation);
                g_positioned_nodes.erase(id);
                app.selected_node = id;
                app.selected_annotation = id;
                touch_graph(app, document);
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::Button("Group Selected", ImVec2(-1.0f, 0.0f)))
            {
                group_selected_nodes(app, document, 0);
                ImGui::CloseCurrentPopup();
            }
            ImGui::Separator();
            ImGui::TextDisabled("Search");
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputTextWithHint("##node_filter", "filter nodes", g_create_filter, sizeof(g_create_filter));
            ImGui::Separator();
            if (ImGui::BeginChild("##node_list", ImVec2(0.0f, 0.0f)))
            {
                std::string filter_text = lowercase(g_create_filter);
                std::map<std::string, std::vector<const NodeDef*>> groups;
                for (const NodeDef* definition : app.node_registry.for_kind(document.graph.kind))
                {
                    std::string search = lowercase(definition->label + " " + definition->category + " " + definition->type);
                    if (!filter_text.empty() && search.find(filter_text) == std::string::npos)
                    {
                        continue;
                    }
                    groups[definition->category].push_back(definition);
                }
                for (auto& [category, definitions] : groups)
                {
                    std::sort(definitions.begin(), definitions.end(), [](const NodeDef* a, const NodeDef* b) { return a->label < b->label; });
                    if (!filter_text.empty())
                    {
                        ImGui::SetNextItemOpen(true, ImGuiCond_Always);
                    }
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.62f, 0.65f, 0.70f, 1.0f));
                    bool open = ImGui::TreeNodeEx(category.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen);
                    ImGui::PopStyleColor();
                    if (!open)
                    {
                        continue;
                    }
                    for (const NodeDef* definition : definitions)
                    {
                        ImGui::PushID(definition->type.c_str());
                        if (ImGui::Selectable(definition->label.c_str()))
                        {
                            NodeId id = document.graph.add_node(*definition, { g_create_position.x, g_create_position.y });
                            app.selected_node = id;
                            app.selected_annotation = 0;
                            touch_graph(app, document);
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::PopID();
                    }
                    ImGui::TreePop();
                }
                if (groups.empty())
                {
                    ImGui::TextDisabled("No matching nodes.");
                }
            }
            ImGui::EndChild();
            ImGui::EndPopup();
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(2);
        }

        void show_node_menu(App& app, GraphDocument& document, NodeId node_id)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
            ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.09f, 0.09f, 0.11f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.30f, 0.30f, 0.36f, 1.0f));
            if (!ImGui::BeginPopup("##node_menu"))
            {
                ImGui::PopStyleColor(2);
                ImGui::PopStyleVar(2);
                return;
            }
            Annotation* annotation = document.graph.find_annotation(node_id);
            if (annotation)
            {
                NodeId annotation_id = annotation->id;
                bool annotation_is_group = annotation->kind == AnnotationKind::Group;
                ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.30f, 1.0f), "%s", annotation_is_group ? "Group" : "Comment");
                ImGui::TextDisabled("annotation %llu", static_cast<unsigned long long>(annotation_id));
                ImGui::Separator();
                if (ImGui::MenuItem("Fit Group to Contents"))
                {
                    fit_group_to_nodes(app, document, *annotation);
                    ImGui::CloseCurrentPopup();
                }
                if (ImGui::MenuItem("Group Selected"))
                {
                    group_selected_nodes(app, document, 0);
                    ImGui::CloseCurrentPopup();
                }
                ImGui::Separator();
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.40f, 0.34f, 1.0f));
                if (ImGui::MenuItem(annotation_is_group ? "Delete Group" : "Delete Comment"))
                {
                    NodeId id = annotation_id;
                    document.graph.annotations.erase(
                        std::remove_if(
                            document.graph.annotations.begin(), document.graph.annotations.end(),
                            [id](const Annotation& entry) { return entry.id == id; }),
                        document.graph.annotations.end());
                    g_positioned_nodes.erase(id);
                    if (app.selected_node == id)
                    {
                        app.selected_node = 0;
                    }
                    app.selected_annotation = 0;
                    touch_graph(app, document);
                    ImGui::CloseCurrentPopup();
                }
                ImGui::PopStyleColor();
            }
            else
            {
                const Node* node = document.graph.find_node(node_id);
                if (node)
                {
                    const NodeDef* definition = app.node_registry.find(node->type);
                    ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.30f, 1.0f), "%s", definition ? definition->label.c_str() : node->type.c_str());
                    ImGui::TextDisabled("%s", node->type.c_str());
                    ImGui::Separator();
                    if (node->type == "shader.lua")
                    {
                        if (ImGui::MenuItem("Edit Lua script"))
                        {
                            app.open_lua_editor(node->params.get_string("script"));
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::Separator();
                    }
                    if (ImGui::MenuItem("Group Selected"))
                    {
                        group_selected_nodes(app, document, node_id);
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::Separator();
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.40f, 0.34f, 1.0f));
                    if (ImGui::MenuItem("Delete Node"))
                    {
                        document.graph.remove_node(node_id);
                        g_positioned_nodes.erase(node_id);
                        if (app.selected_node == node_id)
                        {
                            app.selected_node = 0;
                        }
                        app.selected_annotation = 0;
                        touch_graph(app, document);
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::PopStyleColor();
                }
            }
            ImGui::EndPopup();
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(2);
        }

        std::vector<NodeId> selected_node_ids()
        {
            int count = ed::GetSelectedNodes(nullptr, 0);
            std::vector<ed::NodeId> selected(count);
            if (count > 0)
            {
                ed::GetSelectedNodes(selected.data(), count);
            }
            std::vector<NodeId> ids;
            ids.reserve(selected.size());
            for (const ed::NodeId& id : selected)
            {
                ids.push_back(static_cast<NodeId>(id.Get()));
            }
            return ids;
        }

        void fit_group_to_nodes(App& app, GraphDocument& document, Annotation& group)
        {
            if (group.kind != AnnotationKind::Group)
            {
                return;
            }

            ImVec4 padding = ed::GetStyle().NodePadding;
            ImVec2 group_min(group.position.x + padding.x, group.position.y + padding.y);
            ImVec2 group_max(group_min.x + group.size.x, group_min.y + group.size.y);

            bool has_nodes = false;
            ImVec2 minimum = group_min;
            ImVec2 maximum = group_max;
            for (const Node& node : document.graph.nodes)
            {
                ImVec2 node_position = ed::GetNodePosition(ed::NodeId(node.id));
                ImVec2 node_size = ed::GetNodeSize(ed::NodeId(node.id));
                if (!(node_size.x > 0.0f) || !(node_size.y > 0.0f))
                {
                    continue;
                }
                ImVec2 center(node_position.x + node_size.x * 0.5f, node_position.y + node_size.y * 0.5f);
                if (center.x < group_min.x || center.x > group_max.x || center.y < group_min.y || center.y > group_max.y)
                {
                    continue;
                }
                if (!has_nodes)
                {
                    minimum = node_position;
                    maximum = { node_position.x + node_size.x, node_position.y + node_size.y };
                    has_nodes = true;
                }
                else
                {
                    minimum.x = std::min(minimum.x, node_position.x);
                    minimum.y = std::min(minimum.y, node_position.y);
                    maximum.x = std::max(maximum.x, node_position.x + node_size.x);
                    maximum.y = std::max(maximum.y, node_position.y + node_size.y);
                }
            }

            if (!has_nodes)
            {
                app.status = "group has no nodes to fit";
                return;
            }

            const float margin = 28.0f;
            const float header = 34.0f;
            ImVec2 visual_min(minimum.x - margin, minimum.y - header);
            ImVec2 visual_max(maximum.x + margin, maximum.y + margin);
            group.position = { visual_min.x - padding.x, visual_min.y - padding.y };
            group.size = { visual_max.x - visual_min.x, visual_max.y - visual_min.y };
            group.size.x = std::clamp(group.size.x, 64.0f, 20000.0f);
            group.size.y = std::clamp(group.size.y, 64.0f, 20000.0f);
            ed::SetNodePosition(ed::NodeId(group.id), ImVec2(group.position.x, group.position.y));
            ed::SetGroupSize(ed::NodeId(group.id), ImVec2(group.size.x, group.size.y));
            document.dirty = true;
            app.status = "fitted group to its nodes";
        }

        void group_selected_nodes(App& app, GraphDocument& document, NodeId extra)
        {
            std::vector<NodeId> ids = selected_node_ids();
            if (extra != 0 && std::find(ids.begin(), ids.end(), extra) == ids.end())
            {
                ids.push_back(extra);
            }
            if (ids.empty() && app.selected_node != 0)
            {
                ids.push_back(app.selected_node);
            }
            bool has_bounds = false;
            Vec2 minimum;
            Vec2 maximum;
            int grouped = 0;
            for (NodeId id : ids)
            {
                if (document.graph.find_annotation(id) != nullptr || document.graph.find_node(id) == nullptr)
                {
                    continue;
                }
                ImVec2 position = ed::GetNodePosition(ed::NodeId(id));
                ImVec2 size = ed::GetNodeSize(ed::NodeId(id));
                if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(size.x) || !std::isfinite(size.y))
                {
                    continue;
                }
                if (!has_bounds)
                {
                    minimum = { position.x, position.y };
                    maximum = { position.x + size.x, position.y + size.y };
                    has_bounds = true;
                }
                else
                {
                    minimum.x = std::min(minimum.x, position.x);
                    minimum.y = std::min(minimum.y, position.y);
                    maximum.x = std::max(maximum.x, position.x + size.x);
                    maximum.y = std::max(maximum.y, position.y + size.y);
                }
                ++grouped;
            }
            if (!has_bounds)
            {
                app.status = "select functional nodes to group";
                return;
            }

            const float padding = 36.0f;
            Annotation annotation;
            annotation.kind = AnnotationKind::Group;
            annotation.position = { minimum.x - padding, minimum.y - padding };
            annotation.size = { maximum.x - minimum.x + padding * 2.0f, maximum.y - minimum.y + padding * 2.0f };
            annotation.size.x = std::clamp(annotation.size.x, 64.0f, 20000.0f);
            annotation.size.y = std::clamp(annotation.size.y, 64.0f, 20000.0f);
            annotation.text = "Group";
            annotation.z = -1;
            NodeId id = document.graph.add_annotation(annotation);
            g_positioned_nodes.erase(id);
            app.selected_node = id;
            app.selected_annotation = id;
            touch_graph(app, document);
            app.status = "grouped " + std::to_string(grouped) + " node" + (grouped == 1 ? "" : "s");
        }

        void copy_selected_nodes(App& app, GraphDocument& document, const std::vector<NodeId>& ids)
        {
            App::GraphClipboard clipboard;
            clipboard.kind = document.graph.kind;
            std::map<NodeId, int> indexes;
            for (NodeId id : ids)
            {
                if (const Node* node = document.graph.find_node(id))
                {
                    indexes[id] = static_cast<int>(clipboard.nodes.size());
                    App::GraphClipboardNode entry;
                    entry.type = node->type;
                    entry.position = node->position;
                    entry.params = node->params;
                    clipboard.nodes.push_back(std::move(entry));
                    continue;
                }
                if (const Annotation* annotation = document.graph.find_annotation(id))
                {
                    App::GraphClipboardAnnotation entry;
                    entry.kind = annotation->kind;
                    entry.position = annotation->position;
                    entry.size = annotation->size;
                    entry.color = annotation->color;
                    entry.text = annotation->text;
                    entry.z = annotation->z;
                    entry.index = static_cast<int>(annotation - document.graph.annotations.data());
                    clipboard.annotations.push_back(std::move(entry));
                }
            }
            for (const Link& link : document.graph.links)
            {
                auto from = indexes.find(link.from_node);
                auto to = indexes.find(link.to_node);
                if (from == indexes.end() || to == indexes.end())
                {
                    continue;
                }
                App::GraphClipboardLink entry;
                entry.from = from->second;
                entry.from_port = link.from_port;
                entry.to = to->second;
                entry.to_port = link.to_port;
                clipboard.links.push_back(entry);
            }
            std::size_t total = clipboard.nodes.size() + clipboard.annotations.size();
            if (total == 0)
            {
                app.status = "no nodes selected";
                return;
            }
            clipboard.valid = true;
            app.graph_clipboard = std::move(clipboard);
            app.status = "copied " + std::to_string(total) + (total == 1 ? " item" : " items");
        }

        void paste_graph_clipboard(App& app, GraphDocument& document, const ImVec2& anchor)
        {
            if (!app.graph_clipboard.valid)
            {
                app.status = "the graph clipboard is empty";
                return;
            }
            if (app.graph_clipboard.kind != document.graph.kind)
            {
                app.workflow_error = "the clipboard contains nodes from the other graph type";
                return;
            }
            bool has_bounds = false;
            Vec2 min_position;
            Vec2 max_position;
            auto include_position = [&](const Vec2& position) {
                if (!has_bounds)
                {
                    min_position = position;
                    max_position = position;
                    has_bounds = true;
                }
                else
                {
                    min_position.x = std::min(min_position.x, position.x);
                    min_position.y = std::min(min_position.y, position.y);
                    max_position.x = std::max(max_position.x, position.x);
                    max_position.y = std::max(max_position.y, position.y);
                }
            };
            for (const App::GraphClipboardNode& entry : app.graph_clipboard.nodes)
            {
                include_position(entry.position);
            }
            for (const App::GraphClipboardAnnotation& entry : app.graph_clipboard.annotations)
            {
                include_position(entry.position);
            }
            if (!has_bounds)
            {
                app.status = "the graph clipboard is empty";
                return;
            }
            Vec2 anchor_position = {
                anchor.x - (max_position.x - min_position.x) * 0.5f,
                anchor.y - (max_position.y - min_position.y) * 0.5f,
            };
            std::map<int, NodeId> pasted;
            int skipped = 0;
            for (int index = 0; index < static_cast<int>(app.graph_clipboard.nodes.size()); ++index)
            {
                const App::GraphClipboardNode& entry = app.graph_clipboard.nodes[index];
                const NodeDef* definition = app.node_registry.find(entry.type);
                if (!definition || definition->kind != document.graph.kind)
                {
                    ++skipped;
                    continue;
                }
                Vec2 position = {
                    anchor_position.x + (entry.position.x - min_position.x),
                    anchor_position.y + (entry.position.y - min_position.y),
                };
                NodeId id = document.graph.add_node(*definition, position);
                if (Node* node = document.graph.find_node(id))
                {
                    node->params = entry.params;
                }
                pasted[index] = id;
            }
            std::map<int, NodeId> pasted_annotations;
            for (const App::GraphClipboardAnnotation& entry : app.graph_clipboard.annotations)
            {
                Annotation annotation;
                annotation.kind = entry.kind;
                annotation.position = {
                    anchor_position.x + (entry.position.x - min_position.x),
                    anchor_position.y + (entry.position.y - min_position.y),
                };
                annotation.size = entry.size;
                annotation.color = entry.color;
                annotation.text = entry.text;
                annotation.z = entry.z;
                NodeId id = document.graph.add_annotation(annotation);
                g_positioned_nodes.erase(id);
                if (Annotation* added = document.graph.find_annotation(id))
                {
                    ed::SetNodePosition(ed::NodeId(id), ImVec2(added->position.x, added->position.y));
                    if (added->kind == AnnotationKind::Group)
                    {
                        ed::SetGroupSize(ed::NodeId(id), ImVec2(added->size.x, added->size.y));
                    }
                }
                pasted_annotations[entry.index] = id;
            }
            if (pasted.empty() && pasted_annotations.empty())
            {
                app.workflow_error = "none of the copied nodes could be pasted";
                return;
            }
            int skipped_links = 0;
            for (const App::GraphClipboardLink& entry : app.graph_clipboard.links)
            {
                auto from = pasted.find(entry.from);
                auto to = pasted.find(entry.to);
                if (from == pasted.end() || to == pasted.end())
                {
                    ++skipped_links;
                    continue;
                }
                std::string error;
                if (!document.graph.connect(from->second, entry.from_port, to->second, entry.to_port, app.node_registry, error))
                {
                    ++skipped_links;
                }
            }
            touch_graph(app, document);
            ed::ClearSelection();
            NodeId first = 0;
            for (const auto& [index, id] : pasted)
            {
                ed::SelectNode(ed::NodeId(id), true);
                if (first == 0)
                {
                    first = id;
                }
            }
            for (const auto& [index, id] : pasted_annotations)
            {
                ed::SelectNode(ed::NodeId(id), true);
                if (first == 0)
                {
                    first = id;
                }
            }
            app.selected_node = first;
            app.selected_annotation = (first != 0 && document.graph.find_annotation(first) != nullptr) ? first : 0;
            std::size_t total = pasted.size() + pasted_annotations.size();
            app.status = "pasted " + std::to_string(total) + (total == 1 ? " item" : " items");
            if (skipped > 0 || skipped_links > 0)
            {
                app.status += ", skipped " + std::to_string(skipped + skipped_links);
            }
        }

        bool draw_workflow_canvas(App& app, GraphDocument& document)
        {
            initialize_editor();
            ed::SetCurrentEditor(g_editor);
            initialize_editor_style();
            ImVec2 canvas_origin = ImGui::GetCursorScreenPos();
            ImVec2 canvas_size = ImGui::GetContentRegionAvail();
            if (app.graph_undo_requested)
            {
                app.graph_undo_requested = false;
                app.undo_graph(document);
            }
            if (app.graph_redo_requested)
            {
                app.graph_redo_requested = false;
                app.redo_graph(document);
            }
            if ((!app.graph_edit_snapshot_valid || app.graph_edit_path != document.path) && !ImGui::IsAnyItemActive()
                && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
            {
                app.graph_edit_snapshot = document.graph.to_json();
                app.graph_edit_path = document.path;
                app.graph_edit_snapshot_valid = true;
            }
            app.workflow_canvas_min = { canvas_origin.x, canvas_origin.y };
            app.workflow_canvas_max = { canvas_origin.x + canvas_size.x, canvas_origin.y + canvas_size.y };
            ed::Begin("PSL Workflow", canvas_size);

            ImGuiIO& io = ImGui::GetIO();
            ImVec2 mouse = ImGui::GetMousePos();
            app.workflow_canvas_hovered = mouse.x >= app.workflow_canvas_min.x && mouse.x <= app.workflow_canvas_max.x
                && mouse.y >= app.workflow_canvas_min.y && mouse.y <= app.workflow_canvas_max.y;
            if (app.workflow_canvas_hovered && !io.WantTextInput)
            {
                if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C))
                {
                    app.graph_copy_requested = true;
                }
                if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V))
                {
                    app.graph_paste_requested = true;
                }
                if (ImGui::IsKeyPressed(ImGuiKey_F))
                {
                    app.graph_frame_requested = true;
                }
                if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z))
                {
                    app.graph_undo_requested = true;
                }
                if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z))
                {
                    app.graph_redo_requested = true;
                }
            }
            if (app.graph_copy_requested)
            {
                app.graph_copy_requested = false;
                std::vector<NodeId> ids = selected_node_ids();
                if (ids.empty() && app.selected_node != 0)
                {
                    ids.push_back(app.selected_node);
                }
                copy_selected_nodes(app, document, ids);
            }
            if (app.graph_paste_requested)
            {
                app.graph_paste_requested = false;
                ImVec2 anchor_screen = mouse;
                if (!app.workflow_canvas_hovered)
                {
                    anchor_screen = ImVec2(
                        (app.workflow_canvas_min.x + app.workflow_canvas_max.x) * 0.5f,
                        (app.workflow_canvas_min.y + app.workflow_canvas_max.y) * 0.5f);
                }
                paste_graph_clipboard(app, document, ed::ScreenToCanvas(anchor_screen));
            }

            Graph& graph = document.graph;
            if (g_positioned_path != document.path || g_positioned_graph != &graph)
            {
                g_positioned_path = document.path;
                g_positioned_graph = &graph;
                g_positioned_nodes.clear();
            }
            for (Annotation& annotation : graph.annotations)
            {
                if (annotation.kind == AnnotationKind::Group)
                {
                    draw_annotation(app, document, annotation);
                }
            }
            for (Annotation& annotation : graph.annotations)
            {
                if (annotation.kind == AnnotationKind::Comment)
                {
                    draw_annotation(app, document, annotation);
                }
            }
            for (Node& node : graph.nodes)
            {
                const NodeDef* definition = app.node_registry.find(node.type);
                if (!definition)
                {
                    continue;
                }
                draw_node(app, document, node, *definition);
            }

            for (std::size_t index = 0; index < graph.links.size(); ++index)
            {
                const Link& link = graph.links[index];
                LinkId id = link.id ? link.id : static_cast<LinkId>(index + 1);
                ed::Link(
                    ed::LinkId(id), ed::PinId(encode_pin(link.from_node, false, link.from_port)),
                    ed::PinId(encode_pin(link.to_node, true, link.to_port)), ImVec4(0.95f, 0.72f, 0.30f, 1.0f), 2.0f);
            }

            if (ed::BeginCreate())
            {
                ed::PinId start;
                ed::PinId end;
                if (ed::QueryNewLink(&start, &end))
                {
                    PinId a = start.Get();
                    PinId b = end.Get();
                    if (a && b && pin_is_input(a) != pin_is_input(b))
                    {
                        PinId from = pin_is_input(a) ? b : a;
                        PinId to = pin_is_input(a) ? a : b;
                        if (ed::AcceptNewItem())
                        {
                            std::string error;
                            if (!graph.connect(pin_node(from), pin_port(from), pin_node(to), pin_port(to), app.node_registry, error))
                            {
                                app.workflow_error = error;
                            }
                            else
                            {
                                touch_graph(app, document);
                            }
                        }
                    }
                    else
                    {
                        ed::RejectNewItem(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), 2.0f);
                    }
                }
            }
            ed::EndCreate();

            if (ed::BeginDelete())
            {
                ed::LinkId deleted_link;
                while (ed::QueryDeletedLink(&deleted_link))
                {
                    if (!ed::AcceptDeletedItem())
                    {
                        continue;
                    }
                    LinkId id = static_cast<LinkId>(deleted_link.Get());
                    graph.links.erase(
                        std::remove_if(graph.links.begin(), graph.links.end(), [&](const Link& link) { return link.id == id; }), graph.links.end());
                    touch_graph(app, document);
                }
                ed::NodeId deleted_node;
                while (ed::QueryDeletedNode(&deleted_node))
                {
                    if (ed::AcceptDeletedItem())
                    {
                        NodeId id = static_cast<NodeId>(deleted_node.Get());
                        if (graph.find_annotation(id) != nullptr)
                        {
                            graph.annotations.erase(
                                std::remove_if(
                                    graph.annotations.begin(), graph.annotations.end(),
                                    [id](const Annotation& annotation) { return annotation.id == id; }),
                                graph.annotations.end());
                        }
                        else
                        {
                            graph.remove_node(id);
                        }
                        if (app.selected_node == id)
                        {
                            app.selected_node = 0;
                        }
                        if (app.selected_annotation == id)
                        {
                            app.selected_annotation = 0;
                        }
                        g_positioned_nodes.erase(id);
                        touch_graph(app, document);
                    }
                }
            }
            ed::EndDelete();

            if (ed::HasSelectionChanged())
            {
                std::vector<NodeId> ids = selected_node_ids();
                app.selected_node = ids.empty() ? 0 : ids.front();
                app.selected_annotation = (app.selected_node != 0 && graph.find_annotation(app.selected_node) != nullptr) ? app.selected_node : 0;
                if (app.selected_node != 0)
                {
                    app.focus_node_inspector = true;
                }
            }

            if (app.graph_frame_requested)
            {
                ed::NavigateToContent();
                app.graph_frame_requested = false;
            }

            ed::Suspend();

            if (ed::ShowBackgroundContextMenu())
            {
                g_create_position = ed::ScreenToCanvas(ImGui::GetMousePos());
                g_create_filter[0] = 0;
                ImGui::OpenPopup("##create_node");
            }
            ed::NodeId context_node;
            if (ed::ShowNodeContextMenu(&context_node))
            {
                NodeId context_id = static_cast<NodeId>(context_node.Get());
                app.selected_node = context_id;
                app.selected_annotation = graph.find_annotation(context_id) != nullptr ? context_id : 0;
                ImGui::OpenPopup("##node_menu");
            }
            show_create_node_popup(app, document);
            show_node_menu(app, document, app.selected_node);

            ed::Resume();
            ed::End();
            ed::SetCurrentEditor(nullptr);
            return true;
        }

        void param_float(App& app, GraphDocument& document, Node& node, const ParamDef& param)
        {
            float value = static_cast<float>(node.params.get_number(param.name, param.default_value.as_number()));
            ImGui::TextDisabled("%s", param.label.c_str());
            ImGui::SetNextItemWidth(-1.0f);
            std::string id = "##" + param.name;
            if (ImGui::DragFloat(
                    id.c_str(), &value, static_cast<float>(param.step > 0.0 ? param.step : 0.01), static_cast<float>(param.minimum),
                    static_cast<float>(param.maximum), "%.4g"))
            {
                node.params.set(param.name, Json(static_cast<double>(value)));
                touch_graph(app, document);
            }
        }

        void param_int(App& app, GraphDocument& document, Node& node, const ParamDef& param)
        {
            int value = node.params.get_int(param.name, param.default_value.as_int());
            ImGui::TextDisabled("%s", param.label.c_str());
            ImGui::SetNextItemWidth(-1.0f);
            std::string id = "##" + param.name;
            if (ImGui::DragInt(
                    id.c_str(), &value, static_cast<float>(param.step > 0.0 ? param.step : 1.0), static_cast<int>(param.minimum),
                    static_cast<int>(param.maximum)))
            {
                node.params.set(param.name, Json(value));
                touch_graph(app, document);
            }
        }

        void param_bool(App& app, GraphDocument& document, Node& node, const ParamDef& param)
        {
            bool value = node.params.get_bool(param.name, param.default_value.as_bool());
            if (ImGui::Checkbox(param.label.c_str(), &value))
            {
                node.params.set(param.name, Json(value));
                touch_graph(app, document);
            }
        }

        bool browse_file_path(App& app, std::string& path, const wchar_t* filter)
        {
            wchar_t selected_file[MAX_PATH * 4]{};
            OPENFILENAMEW dialog{};
            dialog.lStructSize = sizeof(dialog);
            dialog.hwndOwner = app.window;
            dialog.lpstrFilter = filter;
            dialog.lpstrFile = selected_file;
            dialog.nMaxFile = static_cast<DWORD>(sizeof(selected_file) / sizeof(selected_file[0]));
            dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (!GetOpenFileNameW(&dialog))
            {
                return false;
            }
            path = widen_to_utf8(selected_file);
            return !path.empty();
        }

        bool graph_is_post_material(const GraphDocument& document)
        {
            for (const Node& node : document.graph.nodes)
            {
                if (node.type == "shader.program")
                {
                    return node.params.get_string("vertex").empty() && !node.params.get_string("pixel").empty();
                }
            }
            return false;
        }

        void param_text(App& app, GraphDocument& document, Node& node, const ParamDef& param)
        {
            std::vector<std::string> choices;
            if (node.type == "shader.program" && (param.name == "pixel" || param.name == "vertex"))
            {
                choices = param.name == "pixel" ? app.library.pixel_shaders() : app.library.vertex_shaders();
            }
            else if (node.type == "shader.sampler" && param.name == "texture")
            {
                choices = app.textures.ids();
                choices.push_back("scene");
                choices.push_back("depth");
            }
            else if (node.type == "post.stage" && param.name == "shader")
            {
                for (const GraphDocument& graph : app.shader_graphs)
                {
                    if (graph_is_post_material(graph))
                    {
                        choices.push_back(graph.graph.name);
                    }
                }
            }
            else if (node.type == "scene.object" && param.name == "material")
            {
                for (const GraphDocument& graph : app.shader_graphs)
                {
                    choices.push_back(graph.graph.name);
                }
            }

            const bool allow_none = (node.type == "scene.object" && param.name == "material") || (node.type == "post.stage" && param.name == "shader")
                || (node.type == "shader.program" && param.name == "vertex");
            if (!choices.empty() || allow_none)
            {
                const bool texture_choice = node.type == "shader.sampler" && param.name == "texture";
                std::string current = node.params.get_string(param.name, param.default_value.as_string());
                ImGui::TextDisabled("%s", param.label.c_str());
                ImGui::SetNextItemWidth(texture_choice ? -88.0f : -1.0f);
                std::string id = "##" + param.name;
                if (ImGui::BeginCombo(id.c_str(), current.empty() ? "(none)" : current.c_str()))
                {
                    if (allow_none)
                    {
                        const bool selected = current.empty();
                        if (ImGui::Selectable("(none)", selected))
                        {
                            node.params.set(param.name, Json(""));
                            touch_graph(app, document);
                        }
                        if (selected)
                        {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    for (const std::string& choice : choices)
                    {
                        bool selected = choice == current;
                        if (ImGui::Selectable(choice.c_str(), selected))
                        {
                            node.params.set(param.name, Json(choice));
                            touch_graph(app, document);
                        }
                        if (selected)
                        {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    ImGui::EndCombo();
                }
                if (texture_choice)
                {
                    ImGui::SameLine();
                    if (ImGui::Button("Load..."))
                    {
                        std::string path;
                        if (browse_file_path(
                                app, path,
                                L"Images (*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff)\0*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff\0All files\0*.*\0"))
                        {
                            std::string error;
                            if (app.textures.load_image(app.renderer.device(), path, error))
                            {
                                node.params.set(param.name, Json("file:" + normalized_path(path)));
                                touch_graph(app, document);
                            }
                            else
                            {
                                app.status = error;
                            }
                        }
                    }
                }
                return;
            }

            const bool mesh_path = (node.type == "scene.mesh" || node.type == "scene.bsp") && param.name == "path";
            const bool script_path = node.type == "shader.lua" && param.name == "script";
            if (mesh_path || script_path)
            {
                char buffer[512]{};
                std::string text = node.params.get_string(param.name, param.default_value.as_string());
                std::snprintf(buffer, sizeof(buffer), "%s", text.c_str());
                ImGui::TextDisabled("%s", param.label.c_str());
                ImGui::SetNextItemWidth(-88.0f);
                std::string id = "##" + param.name;
                if (ImGui::InputText(id.c_str(), buffer, sizeof(buffer)))
                {
                    node.params.set(param.name, Json(std::string(buffer)));
                    touch_graph(app, document);
                }
                ImGui::SameLine();
                if (ImGui::Button("Browse..."))
                {
                    std::string selected;
                    const wchar_t* filter = script_path ? L"Lua scripts (*.lua)\0*.lua\0All files\0*.*\0"
                                                        : (node.type == "scene.bsp" ? L"Source BSP (*.bsp)\0*.bsp\0All files\0*.*\0"
                                                                                    : L"Wavefront OBJ (*.obj)\0*.obj\0All files\0*.*\0");
                    if (browse_file_path(app, selected, filter))
                    {
                        node.params.set(param.name, Json(project_relative_path(app.project.root(), selected)));
                        touch_graph(app, document);
                    }
                }
                return;
            }

            char buffer[512]{};
            std::string text = node.params.get_string(param.name, param.default_value.as_string());
            std::snprintf(buffer, sizeof(buffer), "%s", text.c_str());
            ImGui::TextDisabled("%s", param.label.c_str());
            ImGui::SetNextItemWidth(-1.0f);
            std::string id = "##" + param.name;
            if (ImGui::InputText(id.c_str(), buffer, sizeof(buffer)))
            {
                node.params.set(param.name, Json(std::string(buffer)));
                touch_graph(app, document);
            }
        }

        void param_enum(App& app, GraphDocument& document, Node& node, const ParamDef& param)
        {
            std::string current = node.params.get_string(param.name, param.default_value.as_string());
            int current_index = 0;
            for (int index = 0; index < static_cast<int>(param.options.size()); ++index)
            {
                if (param.options[index] == current)
                {
                    current_index = index;
                    break;
                }
            }
            ImGui::TextDisabled("%s", param.label.c_str());
            ImGui::SetNextItemWidth(-1.0f);
            std::string id = "##" + param.name;
            if (ImGui::BeginCombo(id.c_str(), param.options.empty() ? current.c_str() : param.options[current_index].c_str()))
            {
                for (int index = 0; index < static_cast<int>(param.options.size()); ++index)
                {
                    bool selected = index == current_index;
                    if (ImGui::Selectable(param.options[index].c_str(), selected))
                    {
                        node.params.set(param.name, Json(param.options[index]));
                        touch_graph(app, document);
                    }
                    if (selected)
                    {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
        }

        void param_vector(App& app, GraphDocument& document, Node& node, const ParamDef& param, bool color)
        {
            const Json* value = node.params.find(param.name);
            float components[4] = {
                static_cast<float>(param.default_value.at(0).as_number(0.0)),
                static_cast<float>(param.default_value.at(1).as_number(0.0)),
                static_cast<float>(param.default_value.at(2).as_number(0.0)),
                static_cast<float>(param.default_value.at(3).as_number(1.0)),
            };
            if (value && value->is_array() && value->size() >= 4)
            {
                for (int index = 0; index < 4; ++index)
                {
                    components[index] = static_cast<float>(value->at(index).as_number(components[index]));
                }
            }
            ImGui::TextDisabled("%s", param.label.c_str());
            ImGui::SetNextItemWidth(-1.0f);
            std::string id = "##" + param.name;
            bool changed = false;
            if (color)
            {
                changed = ImGui::ColorEdit4(id.c_str(), components);
            }
            else if (param.kind == ParamKind::Vec3)
            {
                changed = ImGui::DragFloat3(id.c_str(), components, 0.01f);
            }
            else
            {
                changed = ImGui::DragFloat4(id.c_str(), components, 0.01f);
            }
            if (changed)
            {
                Json array = Json(Json::Array{});
                array.push(static_cast<double>(components[0]));
                array.push(static_cast<double>(components[1]));
                array.push(static_cast<double>(components[2]));
                array.push(static_cast<double>(components[3]));
                node.params.set(param.name, array);
                touch_graph(app, document);
            }
        }

        void set_editor_node_position(NodeId id, const Vec2& position)
        {
            if (!g_editor)
            {
                return;
            }
            ed::EditorContext* previous = ed::GetCurrentEditor();
            ed::SetCurrentEditor(g_editor);
            ed::SetNodePosition(ed::NodeId(id), ImVec2(position.x, position.y));
            ed::SetCurrentEditor(previous);
        }

        void set_editor_group_size(NodeId id, const Vec2& size)
        {
            if (!g_editor)
            {
                return;
            }
            ed::EditorContext* previous = ed::GetCurrentEditor();
            ed::SetCurrentEditor(g_editor);
            ed::SetGroupSize(ed::NodeId(id), ImVec2(size.x, size.y));
            ed::SetCurrentEditor(previous);
        }

        void draw_annotation_inspector(App& app, GraphDocument& document, Annotation& annotation)
        {
            ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.30f, 1.0f), "%s", annotation.kind == AnnotationKind::Group ? "Group" : "Comment");
            ImGui::TextDisabled("annotation %llu", static_cast<unsigned long long>(annotation.id));
            ImGui::Separator();

            std::vector<char> buffer(16385, 0);
            std::snprintf(buffer.data(), buffer.size(), "%s", annotation.text.c_str());
            ImGui::TextDisabled("Text");
            if (ImGui::InputTextMultiline("##annotation_text", buffer.data(), buffer.size(), ImVec2(-1.0f, 140.0f)))
            {
                annotation.text.assign(buffer.data());
                if (annotation.text.size() > 16384)
                {
                    annotation.text.resize(16384);
                }
                touch_graph(app, document);
            }

            float color[4] = { annotation.color.x, annotation.color.y, annotation.color.z, annotation.color.w };
            ImGui::TextDisabled("Color");
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::ColorEdit4("##annotation_color", color))
            {
                annotation.color = {
                    std::clamp(color[0], 0.0f, 1.0f),
                    std::clamp(color[1], 0.0f, 1.0f),
                    std::clamp(color[2], 0.0f, 1.0f),
                    std::clamp(color[3], 0.0f, 1.0f),
                };
                touch_graph(app, document);
            }

            if (annotation.kind == AnnotationKind::Group)
            {
                if (ImGui::Button("Fit to contents", ImVec2(-1.0f, 0.0f)))
                {
                    fit_group_to_nodes(app, document, annotation);
                }
                ImGui::Spacing();

                float position[2] = { annotation.position.x, annotation.position.y };
                ImGui::TextDisabled("Position");
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::DragFloat2("##annotation_position", position, 1.0f, -200000.0f, 200000.0f, "%.1f"))
                {
                    annotation.position = { position[0], position[1] };
                    set_editor_node_position(annotation.id, annotation.position);
                    touch_graph(app, document);
                }

                float size[2] = { annotation.size.x, annotation.size.y };
                ImGui::TextDisabled("Size");
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::DragFloat2("##annotation_size", size, 1.0f, 64.0f, 20000.0f, "%.1f"))
                {
                    annotation.size = { std::clamp(size[0], 64.0f, 20000.0f), std::clamp(size[1], 64.0f, 20000.0f) };
                    set_editor_group_size(annotation.id, annotation.size);
                    touch_graph(app, document);
                }
            }
            else
            {
                float width = annotation.size.x;
                ImGui::TextDisabled("Wrap width");
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::DragFloat("##annotation_width", &width, 1.0f, 60.0f, 20000.0f, "%.1f"))
                {
                    annotation.size.x = std::clamp(width, 60.0f, 20000.0f);
                    touch_graph(app, document);
                }
            }

            ImGui::Separator();
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.40f, 0.34f, 1.0f));
            if (ImGui::Button(annotation.kind == AnnotationKind::Group ? "Delete group" : "Delete comment"))
            {
                NodeId id = annotation.id;
                document.graph.annotations.erase(
                    std::remove_if(
                        document.graph.annotations.begin(), document.graph.annotations.end(),
                        [id](const Annotation& entry) { return entry.id == id; }),
                    document.graph.annotations.end());
                g_positioned_nodes.erase(id);
                app.selected_node = 0;
                app.selected_annotation = 0;
                touch_graph(app, document);
            }
            ImGui::PopStyleColor();
        }
    } // namespace

    void reset_graph_ui()
    {
        g_positioned_graph = nullptr;
        g_positioned_path.clear();
        g_positioned_nodes.clear();
    }

    void App::draw_workflow_panel()
    {
        ImGui::TextUnformatted("Workflow");
        ImGui::SameLine();
        bool scene_tab = workflow_kind == GraphKind::Scene;
        if (ImGui::RadioButton("Scene", scene_tab))
        {
            workflow_kind = GraphKind::Scene;
            selected_node = 0;
            selected_annotation = 0;
            graph_frame_requested = true;
            mark_state_dirty();
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("Shader", !scene_tab))
        {
            workflow_kind = GraphKind::Shader;
            selected_node = 0;
            selected_annotation = 0;
            if (!active_shader_document())
            {
                sync_material_graph();
            }
            if (!active_shader_document() && !shader_graphs.empty())
            {
                active_shader_graph = 0;
            }
            graph_frame_requested = true;
            mark_state_dirty();
        }
        std::string scene_material;
        for (const Node& node : scene_graph.graph.nodes)
        {
            if (node.type == "scene.object")
            {
                scene_material = node.params.get_string("material");
                break;
            }
        }
        if (workflow_kind == GraphKind::Shader)
        {
            ImGui::SameLine();
            GraphDocument* active = active_shader_document();
            std::string shader_label = active ? active->graph.name : "(none)";
            if (active && active->dirty)
            {
                shader_label += " *";
            }
            ImGui::SetNextItemWidth(180.0f);
            if (ImGui::BeginCombo("##shader_graph", shader_label.c_str()))
            {
                for (int index = 0; index < static_cast<int>(shader_graphs.size()); ++index)
                {
                    bool selected = index == active_shader_graph;
                    if (ImGui::Selectable(shader_graphs[index].graph.name.c_str(), selected))
                    {
                        active_shader_graph = index;
                        selected_node = 0;
                        selected_annotation = 0;
                        graph_frame_requested = true;
                        mark_state_dirty();
                    }
                }
                ImGui::EndCombo();
            }
            if (active && ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", active->path.c_str());
            }
        }
        else
        {
            ImGui::SameLine();
            std::string scene_label = scene_graph.loaded ? scene_graph.graph.name : "(none)";
            if (scene_graph.loaded && scene_graph.dirty)
            {
                scene_label += " *";
            }
            ImGui::SetNextItemWidth(180.0f);
            if (ImGui::BeginCombo("##scene_graph", scene_label.c_str()))
            {
                std::vector<std::string> paths = scene_graph_paths();
                for (const std::string& path : paths)
                {
                    Json document;
                    std::string load_error;
                    std::string label = file_stem(path);
                    if (Json::load_file(path, document, load_error))
                    {
                        std::string named = document.get_string("name");
                        if (!named.empty())
                        {
                            label = named;
                        }
                    }
                    bool selected = scene_graph.loaded && normalized_path(path) == normalized_path(scene_graph.path);
                    if (ImGui::Selectable(label.c_str(), selected))
                    {
                        std::string error;
                        if (!open_scene_graph(path, error))
                        {
                            workflow_error = error;
                        }
                        else
                        {
                            mark_state_dirty();
                        }
                    }
                    if (ImGui::IsItemHovered())
                    {
                        ImGui::SetTooltip("%s", path.c_str());
                    }
                    if (selected)
                    {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                if (paths.empty())
                {
                    ImGui::TextDisabled("No scene graphs found.");
                }
                ImGui::EndCombo();
            }
            if (scene_graph.loaded && ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", scene_graph.path.c_str());
            }
        }
        if (workflow_enabled)
        {
            if (workflow_kind == GraphKind::Shader)
            {
                if (GraphDocument* active = active_shader_document())
                {
                    workflow_preview_material = active->graph.name;
                }
            }
            else
            {
                workflow_preview_material = scene_material;
            }
        }

        GraphDocument* document = workflow_document(*this);
        ImGui::SameLine();
        if (workflow_enabled && workflow_error.empty())
        {
            std::string preview = "previewing " + workflow_preview_material;
            if (material_results.size() > 1 || !post_results.empty())
            {
                preview = "previewing " + std::to_string(material_results.size()) + " material" + (material_results.size() == 1 ? "" : "s");
                if (!post_results.empty())
                {
                    preview += " + " + std::to_string(post_results.size()) + " post stage" + (post_results.size() == 1 ? "" : "s");
                }
            }
            ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.55f, 1.0f), "%s", preview.c_str());
        }
        else if (!workflow_error.empty())
        {
            ImGui::TextColored(ImVec4(0.9f, 0.5f, 0.4f, 1.0f), "preview unavailable");
        }

        if (!document || !document->loaded)
        {
            ImGui::TextDisabled("No %s graph is available in this project.", workflow_kind == GraphKind::Scene ? "scene" : "shader");
            if (ImGui::Button("Create Scene Graph..."))
            {
                open_graph_dialog(GraphDialogAction::NewScene);
            }
            ImGui::SameLine();
            if (ImGui::Button("Create Shader Graph..."))
            {
                open_graph_dialog(GraphDialogAction::NewShader);
            }
            return;
        }
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::BeginChild(
            "##graph_canvas", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        draw_workflow_canvas(*this, *document);
        ImGui::EndChild();
        ImGui::PopStyleVar();
    }

    void App::draw_node_inspector()
    {
        GraphDocument* document = workflow_document(*this);
        Graph* graph = document && document->loaded ? &document->graph : nullptr;
        if (!graph)
        {
            ImGui::TextDisabled("No workflow graph is active.");
            return;
        }
        Annotation* annotation = selected_node != 0 ? graph->find_annotation(selected_node) : nullptr;
        if (annotation == nullptr && selected_node != 0 && selected_annotation != 0)
        {
            annotation = graph->find_annotation(selected_annotation);
        }
        if (annotation != nullptr)
        {
            draw_annotation_inspector(*this, *document, *annotation);
            return;
        }
        Node* node = graph->find_node(selected_node);
        if (!node)
        {
            ImGui::TextDisabled("Select a node in the workflow to edit it.");
            return;
        }
        const NodeDef* definition = node_registry.find(node->type);
        if (!definition)
        {
            ImGui::Text("Unknown node type: %s", node->type.c_str());
            return;
        }

        ImGui::TextUnformatted(definition->label.c_str());
        ImGui::TextDisabled("%s", definition->type.c_str());
        ImGui::Separator();

        const NodeEvaluation* evaluation = nullptr;
        auto value_it = document->last_values.find(node->id);
        if (value_it != document->last_values.end())
        {
            evaluation = &value_it->second;
        }
        ImGui::TextDisabled("Inputs");
        draw_pin_values("inputs", definition->inputs, evaluation ? &evaluation->inputs : nullptr);
        ImGui::Spacing();
        ImGui::TextDisabled("Outputs");
        draw_pin_values("outputs", definition->outputs, evaluation ? &evaluation->outputs : nullptr);
        if (!evaluation)
        {
            ImGui::Spacing();
            ImGui::TextDisabled(workflow_enabled ? "No values captured for this graph yet." : "Enable preview to capture values.");
        }
        ImGui::Separator();

        ImGui::PushID(static_cast<int>(node->id));
        for (const ParamDef& param : definition->params)
        {
            switch (param.kind)
            {
                case ParamKind::Float:
                    param_float(*this, *document, *node, param);
                    break;
                case ParamKind::Int:
                    param_int(*this, *document, *node, param);
                    break;
                case ParamKind::Bool:
                    param_bool(*this, *document, *node, param);
                    break;
                case ParamKind::String:
                case ParamKind::Path:
                case ParamKind::Script:
                    param_text(*this, *document, *node, param);
                    break;
                case ParamKind::Enum:
                    param_enum(*this, *document, *node, param);
                    break;
                case ParamKind::Vec3:
                case ParamKind::Vec4:
                    param_vector(*this, *document, *node, param, false);
                    break;
                case ParamKind::Color:
                    param_vector(*this, *document, *node, param, true);
                    break;
            }
        }
        if (!definition->params.empty())
        {
            ImGui::Separator();
        }
        if (node->type == "shader.lua")
        {
            ImGui::TextDisabled("Script inputs are ctx.a, ctx.b, ctx.c, and ctx.d.");
            if (ImGui::Button("Edit Lua script"))
            {
                open_lua_editor(node->params.get_string("script"));
            }
        }
        if (ImGui::Button("Delete node"))
        {
            NodeId id = node->id;
            graph->remove_node(id);
            g_positioned_nodes.erase(id);
            selected_node = 0;
            selected_annotation = 0;
            touch_graph(*this, *document);
        }
        ImGui::PopID();
    }
} // namespace psl

namespace psl
{
    void shutdown_workflow_ui()
    {
        if (g_editor)
        {
            ed::SetCurrentEditor(nullptr);
            ed::DestroyEditor(g_editor);
            g_editor = nullptr;
        }
    }
} // namespace psl
