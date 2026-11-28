#include "theme.hpp"

namespace pad2link::ui {

void page_title(const PageContext& c, const char* title) {
    ImGui::PushFont(c.title_font, 22.0f);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
}

}  // namespace pad2link::ui
