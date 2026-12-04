#include "pad2link/ui_host/widgets.hpp"

#include <initializer_list>

namespace pad2link::ui {

bool button(const char* label, bool enabled, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(palette().track));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4(palette().hover));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::ColorConvertU32ToFloat4(palette().lit));
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ImGui::Button(label, size);
    ImGui::EndDisabled();
    ImGui::PopStyleColor(3);
    return clicked;
}

bool accent_button(const char* label, ImVec2 size, bool enabled) {
    const ImVec4 lit = ImGui::ColorConvertU32ToFloat4(palette().lit);
    ImGui::PushStyleColor(ImGuiCol_Button, lit);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(lit.x * 1.12f, lit.y * 1.12f, lit.z * 1.08f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(lit.x * 0.88f, lit.y * 0.88f, lit.z * 0.88f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(palette().on_lit));
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ImGui::Button(label, size);
    ImGui::EndDisabled();
    ImGui::PopStyleColor(4);
    return clicked;
}

bool toggle(const char* id, bool on, bool enabled, float scale) {
    const ImVec2 size(42 * scale, 22 * scale);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, size);
    const bool clicked = enabled && ImGui::IsItemClicked();
    if (enabled && ImGui::IsItemHovered()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float alpha = enabled ? 1.0f : 0.4f;
    const auto faded = [alpha](ImU32 colour) {
        return (colour & 0x00FFFFFF) | (static_cast<ImU32>(((colour >> 24) & 0xFF) * alpha) << 24);
    };
    const float r = size.y / 2;
    list->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), faded(on ? palette().lit : palette().track), r);
    const float knob_x = on ? at.x + size.x - r : at.x + r;
    list->AddCircleFilled(ImVec2(knob_x, at.y + r), r - 3 * scale, faded(palette().on_lit));
    return clicked;
}

bool check_box(const char* label, bool* value) {
    const float box = ImGui::GetFontSize() * 1.05f;
    const float gap = ImGui::GetFontSize() * 0.55f;
    const ImVec2 text = ImGui::CalcTextSize(label);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float height = text.y > box ? text.y : box;
    ImGui::PushID(label);
    const bool clicked = ImGui::InvisibleButton("##check", ImVec2(box + gap + text.x, height));
    ImGui::PopID();
    if (clicked) {
        *value = !*value;
    }
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 min(at.x, at.y + (height - box) / 2);
    const ImVec2 max(min.x + box, min.y + box);
    const float r = box * 0.2f;
    if (*value) {
        list->AddRectFilled(min, max, palette().lit, r);
        const float k = box / 18.0f;  // the tick on an 18-unit box
        const ImVec2 points[] = {ImVec2(min.x + 4.5f * k, min.y + 9.5f * k), ImVec2(min.x + 7.8f * k, min.y + 12.8f * k),
                                 ImVec2(min.x + 13.8f * k, min.y + 5.8f * k)};
        list->AddPolyline(points, 3, palette().on_lit, ImDrawFlags_None, 2.0f * k);
    } else {
        list->AddRectFilled(min, max, hovered ? palette().hover : palette().track, r);
        list->AddRect(min, max, palette().line, r, 0, 1.0f);
    }
    list->AddText(ImVec2(max.x + gap, at.y + (height - text.y) / 2), palette().text, label);
    return clicked;
}

void help_text(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(palette().text_dim));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

void draw_logo(ImDrawList* list, ImVec2 at, float size, ImU32 background) {
    // The tile: the sunflower gradient, its corners rounded by painting the background over them.
    const ImVec2 end(at.x + size, at.y + size);
    list->AddRectFilledMultiColor(at, end, IM_COL32(0xFF, 0xCB, 0x45, 0xFF), IM_COL32(0xFF, 0xAA, 0x30, 0xFF),
                                  IM_COL32(0xFF, 0x85, 0x19, 0xFF), IM_COL32(0xFF, 0xAA, 0x30, 0xFF));
    const float k = size / 256.0f;  // assets/branding/pad2link.svg: a 256-unit tile
    const float rounding = 56 * k, mask = rounding;
    list->AddRect(ImVec2(at.x - mask / 2, at.y - mask / 2), ImVec2(end.x + mask / 2, end.y + mask / 2), background,
                  rounding + mask / 2, 0, mask);
    // The pictogram: two bars and four dots, in ink.
    const ImU32 ink = IM_COL32(0x1C, 0x16, 0x33, 0xFF);
    const auto p = [&](float x, float y) { return ImVec2(at.x + x * k, at.y + y * k); };
    list->AddRectFilled(p(75, 110), p(109, 218), ink, 8 * k);
    list->AddRectFilled(p(38, 147), p(146, 181), ink, 8 * k);
    for (const ImVec2 dot : {ImVec2(170, 56), ImVec2(138, 88), ImVec2(202, 88), ImVec2(170, 120)}) {
        list->AddCircleFilled(p(dot.x, dot.y), 18 * k, ink);
    }
}

}  // namespace pad2link::ui
