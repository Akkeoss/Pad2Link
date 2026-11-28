// Preferences: the daemon's settings, each with a sentence on what it does and what it costs, and
// its details behind "Learn more" (docs/OPTIONS.md). Changed through the daemon's pipe.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <string>

#include "daemon_link.hpp"
#include "pages.hpp"
#include "strings.hpp"

namespace pad2link::ui {

namespace {

void open_log_folder() {
    PWSTR base = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) {
        const std::wstring folder = std::wstring(base) + L"\\Pad2Link\\logs";
        ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    CoTaskMemFree(base);
}

struct Option {
    const char* key;  // the daemon's settings key
    const char* title;
    const char* text;
    const char* details;  // or nullptr
};

}  // namespace

void draw_preferences_page(PageContext& c) {
    const Strings& t = c.text;
    const float s = c.scale;
    const auto status = c.link.status();
    const auto settings = c.link.settings();
    const bool enabled = status.daemon && settings.known;

    page_title(c, t.preferences);
    if (!status.daemon) {
        help_text(t.no_daemon);
    }
    ImGui::Dummy(ImVec2(0, 12 * s));

    // Lines no longer than a comfortable reading width.
    const float wrap = std::min(ImGui::GetContentRegionAvail().x, 760 * s);
    const float indent = 42 * s + 16 * s;  // the switch and its gap

    // Language: each one named in itself, "Windows language" with the one it means.
    ImGui::TextUnformatted(t.language_title);
    help_text(t.language_text);
    ImGui::Dummy(ImVec2(0, 2 * s));
    const bool windows_french = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH;
    const std::string automatic = std::string(t.language_auto) + (windows_french ? " (Français)" : " (English)");
    const struct {
        const char* value;
        const char* label;
    } languages[] = {{"auto", automatic.c_str()}, {"fr", "Français"}, {"en", "English"}};
    const char* current = automatic.c_str();
    for (const auto& l : languages) {
        if (settings.language == l.value) {
            current = l.label;
        }
    }
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::ColorConvertU32ToFloat4(kTrack));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImGui::ColorConvertU32ToFloat4(kHover));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImGui::ColorConvertU32ToFloat4(kPanel));
    ImGui::PushStyleColor(ImGuiCol_Header, ImGui::ColorConvertU32ToFloat4(kLit));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImGui::ColorConvertU32ToFloat4(kHover));
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(kTrack));  // the combo's arrow
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4(kHover));
    ImGui::BeginDisabled(!enabled);
    ImGui::SetNextItemWidth(300 * s);
    if (ImGui::BeginCombo("##language", current)) {
        for (const auto& l : languages) {
            if (ImGui::Selectable(l.label, settings.language == l.value)) {
                c.link.set_setting("language", std::string(l.value));
            }
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    ImGui::PopStyleColor(7);
    ImGui::Dummy(ImVec2(0, 22 * s));
    static bool open[3] = {};
    const Option options[] = {
        {"auto_audio_switch", t.audio_title, t.audio_text, t.audio_details},
        {"keep_headset_ready", t.ready_title, t.ready_text, t.ready_details},
        {"start_with_windows", t.autostart_title, t.autostart_text, nullptr},
    };
    const bool values[] = {settings.auto_audio_switch, settings.keep_headset_ready, settings.start_with_windows};
    for (int i = 0; i < 3; ++i) {
        const auto& option = options[i];
        ImGui::PushID(option.key);
        const float row = ImGui::GetCursorPosY();
        if (toggle("##switch", values[i], enabled, s)) {
            c.link.set_setting(option.key, !values[i]);
        }
        ImGui::SameLine(0, 16 * s);
        ImGui::SetCursorPosY(row + (22 * s - ImGui::GetTextLineHeight()) / 2);
        ImGui::TextUnformatted(option.title);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + indent);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap - indent);
        help_text(option.text);
        if (option.details != nullptr) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + indent);
            ImGui::PushStyleColor(ImGuiCol_TextLink, ImGui::ColorConvertU32ToFloat4(kLit));
            if (ImGui::TextLink(open[i] ? t.less : t.more)) {
                open[i] = !open[i];
            }
            ImGui::PopStyleColor();
            if (open[i]) {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + indent);
                help_text(option.details);
            }
        }
        ImGui::PopTextWrapPos();
        ImGui::PopID();
        ImGui::Dummy(ImVec2(0, 18 * s));
    }

    // The log folder.
    ImGui::TextUnformatted(t.logs_title);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
    help_text(t.logs_text);
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0, 4 * s));
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(kTrack));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4(kHover));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::ColorConvertU32ToFloat4(kLit));
    if (ImGui::Button(t.logs_button)) {
        open_log_folder();
    }
    ImGui::PopStyleColor(3);
    ImGui::Dummy(ImVec2(0, 24 * s));
    help_text(t.settings_file);
}

}  // namespace pad2link::ui
