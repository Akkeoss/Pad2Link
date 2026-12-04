// The update dialog (the mock-up "Mise à jour en ligne"): over any page when the daemon found a
// newer release that was not put off. The release, its notes, Update or Later, the automatic
// updates; while it downloads, a bar; then the setup closes Pad2Link and starts it again.
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "daemon_link.hpp"
#include "pad2link/version.hpp"
#include "pages.hpp"
#include "strings.hpp"

namespace pad2link::ui {

namespace {

std::string shown_version(const std::string& tag) {
    return !tag.empty() && (tag[0] == 'v' || tag[0] == 'V') ? tag.substr(1) : tag;
}

void open_link(const std::string& url) {
    const std::wstring wide(url.begin(), url.end());  // ASCII
    ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// A download arrow in a rounded square.
void download_icon(ImDrawList* list, ImVec2 at, float size, float s) {
    list->AddRectFilled(at, ImVec2(at.x + size, at.y + size), palette().hover, 10 * s);
    const float cx = at.x + size / 2, k = size / 44.0f;
    const ImU32 colour = IM_COL32(0x7F, 0xAE, 0xEA, 0xFF);
    list->AddLine(ImVec2(cx, at.y + 12 * k), ImVec2(cx, at.y + 27 * k), colour, 2.2f * k);
    list->AddLine(ImVec2(cx - 6 * k, at.y + 21 * k), ImVec2(cx, at.y + 27 * k), colour, 2.2f * k);
    list->AddLine(ImVec2(cx + 6 * k, at.y + 21 * k), ImVec2(cx, at.y + 27 * k), colour, 2.2f * k);
    list->AddLine(ImVec2(cx - 9 * k, at.y + 32 * k), ImVec2(cx + 9 * k, at.y + 32 * k), colour, 2.2f * k);
}

}  // namespace

void draw_update_dialog(PageContext& c) {
    const Strings& t = c.text;
    const float s = c.scale;
    const auto status = c.link.status();
    static std::string later;  // put off here, before the daemon's status says so
    const bool offered = !status.update_version.empty() && !status.update_dismissed && later != status.update_version &&
                         (status.update == "available" || status.update == "downloading" || status.update == "ready" ||
                          status.update == "failed");
    if (offered && !ImGui::IsPopupOpen("##update")) {
        ImGui::OpenPopup("##update");
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 size(640 * s, 0);
    ImGui::SetNextWindowSize(size);
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x / 2, viewport->WorkPos.y + viewport->WorkSize.y / 2),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImGui::ColorConvertU32ToFloat4(palette().page));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(palette().track));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(40 * s, 32 * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8 * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    if (!ImGui::BeginPopupModal("##update", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                                         ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);
        return;
    }
    if (!offered) {  // installed, put off, or nothing newer any more
        ImGui::CloseCurrentPopup();
    }
    ImDrawList* list = ImGui::GetWindowDrawList();
    const std::string version = shown_version(status.update_version);

    // The release.
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float icon = 52 * s;
    download_icon(list, at, icon, s);
    ImGui::SetCursorScreenPos(ImVec2(at.x + icon + 16 * s, at.y + 1 * s));
    ImGui::BeginGroup();
    ImGui::PushFont(c.title_font, 24.0f);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_lit), "%s%s%s", t.update_title, version.c_str(), t.update_title_end);
    ImGui::PopFont();
    char size_text[32];
    std::snprintf(size_text, sizeof(size_text), "%.1f", static_cast<double>(status.update_size) / (1024.0 * 1024.0));
    std::string megabytes = size_text;
    if (c.french) {
        std::replace(megabytes.begin(), megabytes.end(), '.', ',');
    }
    ImGui::PushFont(nullptr, 15.0f);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s%s · %s%s", t.update_have, kVersion, megabytes.c_str(),
                       t.update_size);
    ImGui::PopFont();
    ImGui::EndGroup();
    ImGui::SetCursorScreenPos(ImVec2(at.x, std::max(ImGui::GetCursorScreenPos().y, at.y + icon) + 18 * s));

    // Its notes.
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::ColorConvertU32ToFloat4(palette().panel));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6 * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16 * s, 14 * s));  // not the dialog's wide margins
    ImGui::BeginChild("##notes", ImVec2(0, 160 * s), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders);
    ImGui::PushFont(nullptr, 13.0f);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s", t.update_news);
    ImGui::PopFont();
    ImGui::PushFont(nullptr, 15.5f);
    ImGui::TextWrapped("%s", status.update_notes.empty() ? "-" : status.update_notes.c_str());
    ImGui::PopFont();
    if (!status.update_page.empty()) {
        ImGui::PushStyleColor(ImGuiCol_TextLink, ImVec4(0.5f, 0.68f, 0.92f, 1.0f));
        if (ImGui::TextLink(t.update_github)) {
            open_link(status.update_page);
        }
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0, 12 * s));

    // The automatic updates.
    bool automatic = c.link.settings().auto_update;
    ImGui::PushFont(nullptr, 16.5f);
    if (check_box(t.update_auto, &automatic)) {
        c.link.set_setting("auto_update", automatic);
    }
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 10 * s));

    // Update or Later; then the download.
    if (status.update == "downloading" || status.update == "ready") {
        const ImVec2 bar = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const float fraction = status.update == "ready" ? 1.0f : static_cast<float>(status.update_progress) / 100.0f;
        list->AddRectFilled(bar, ImVec2(bar.x + width, bar.y + 8 * s), palette().track, 4 * s);
        list->AddRectFilled(bar, ImVec2(bar.x + width * fraction, bar.y + 8 * s), palette().lit, 4 * s);
        ImGui::Dummy(ImVec2(width, 14 * s));
        ImGui::PushFont(nullptr, 15.5f);
        if (status.update == "ready") {
            help_text(t.update_installing);
        } else {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette().text_dim), "%s%d %%", t.update_downloading, status.update_progress);
        }
        ImGui::PopFont();
    } else {
        if (status.update == "failed") {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
            ImGui::TextColored(ImVec4(0.88f, 0.42f, 0.37f, 1.0f), "%s%s", t.update_failed, status.update_error.c_str());
            ImGui::PopTextWrapPos();
            ImGui::Dummy(ImVec2(0, 6 * s));
        }
        ImGui::PushFont(c.title_font, 16.5f);
        const bool install = accent_button(status.update == "failed" ? t.update_retry : t.update_now, ImVec2(170 * s, 46 * s));
        ImGui::PopFont();
        if (install) {
            c.link.send("update_install");
        }
        ImGui::SameLine(0, 12 * s);
        ImGui::PushFont(nullptr, 16.5f);
        const bool later_clicked = button(t.update_later, true, ImVec2(130 * s, 46 * s));
        ImGui::PopFont();
        if (later_clicked) {
            later = status.update_version;
            c.link.send("update_dismiss");
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::Dummy(ImVec2(0, 10 * s));
    ImGui::PushFont(nullptr, 13.5f);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
    help_text(t.update_note);
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    ImGui::EndPopup();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

}  // namespace pad2link::ui
