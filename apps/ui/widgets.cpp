#include "theme.hpp"

namespace pad2link::ui {

void page_title(const PageContext& c, const char* title) {
    ImGui::PushFont(c.title_font, 22.0f);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
}

void chip(ImDrawList* list, ImVec2 at, ImVec2 size, const char* label, bool lit, float scale) {
    const float r = 6.0f * scale;
    const ImVec2 end(at.x + size.x, at.y + size.y);
    if (lit) {
        list->AddRectFilled(at, end, kLit, r);
    }
    list->AddRect(at, end, kLine, r, 0, 1.5f * scale);
    const ImVec2 text = ImGui::CalcTextSize(label);
    list->AddText(ImVec2(at.x + (size.x - text.x) / 2, at.y + (size.y - text.y) / 2), lit ? kTextLit : kTextDim, label);
}

bool button(const char* label, bool enabled, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(kTrack));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4(kHover));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::ColorConvertU32ToFloat4(kLit));
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ImGui::Button(label, size);
    ImGui::EndDisabled();
    ImGui::PopStyleColor(3);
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
    list->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), faded(on ? kLit : kTrack), r);
    const float knob_x = on ? at.x + size.x - r : at.x + r;
    list->AddCircleFilled(ImVec2(knob_x, at.y + r), r - 3 * scale, faded(kTextLit));
    return clicked;
}

void help_text(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(kTextDim));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

}  // namespace pad2link::ui
