// Preferences: the daemon's settings, each with a sentence on what it does and what it costs, and
// its details behind "Learn more" (docs/OPTIONS.md). Changed through the daemon's pipe.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <string>
#include <vector>

#include "daemon_link.hpp"
#include "pad2link/ui_host/window.hpp"
#include "pages.hpp"
#include "strings.hpp"

namespace pad2link::ui {

void open_log_folder() {
    PWSTR base = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) {
        const std::wstring folder = std::wstring(base) + L"\\Pad2Link\\logs";
        ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    CoTaskMemFree(base);
}

namespace {

struct Option {
    const char* key;  // the daemon's settings key
    const char* title;
    const char* text;
    const char* details;  // or nullptr
};

constexpr const char* kPlayerValues[8] = {"1", "2", "3", "4", "5", "6", "7", "8"};

struct Choice {
    const char* value;  // the daemon's value
    std::string label;
};

// A setting with a few values (the language, the theme): its title, its sentence and a list.
void draw_choice(PageContext& c, const char* key, const char* title, const char* text, const std::string& value,
                 const std::vector<Choice>& choices, bool enabled) {
    const float s = c.scale;
    ImGui::TextUnformatted(title);
    help_text(text);
    ImGui::Dummy(ImVec2(0, 2 * s));
    const char* current = choices.front().label.c_str();
    for (const auto& choice : choices) {
        if (value == choice.value) {
            current = choice.label.c_str();
        }
    }
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::ColorConvertU32ToFloat4(palette().track));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImGui::ColorConvertU32ToFloat4(palette().hover));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImGui::ColorConvertU32ToFloat4(palette().panel));
    ImGui::PushStyleColor(ImGuiCol_Header, ImGui::ColorConvertU32ToFloat4(palette().lit));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImGui::ColorConvertU32ToFloat4(palette().hover));
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(palette().track));  // the combo's arrow
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4(palette().hover));
    ImGui::BeginDisabled(!enabled);
    ImGui::SetNextItemWidth(300 * s);
    if (ImGui::BeginCombo((std::string("##") + key).c_str(), current)) {
        for (const auto& choice : choices) {
            if (ImGui::Selectable(choice.label.c_str(), value == choice.value)) {
                c.link.set_setting(key, std::string(choice.value));
            }
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    ImGui::PopStyleColor(7);
}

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

    // The four choices, two per row when the page is wide enough (one under the other otherwise).
    const float avail = ImGui::GetContentRegionAvail().x;
    const int columns = avail >= 700 * s ? 2 : 1;
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(14 * s, 0));
    if (ImGui::BeginTable("##choices", columns, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX,
                          ImVec2(std::min(avail, 920 * s), 0))) {
        // Language: each one named in itself, "Windows language" with the one it means. Screenshots:
        // Windows' language is the one asked for the screenshot.
        ImGui::TableNextColumn();
        const bool windows_french = c.screenshot ? c.french : PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH;
        draw_choice(c, "language", t.language_title, t.language_text, settings.language,
                    {{"auto", std::string(t.language_auto) + (windows_french ? " (Français)" : " (English)")},
                     {"fr", "Français"},
                     {"en", "English"}},
                    enabled);
        ImGui::Dummy(ImVec2(0, 16 * s));

        // Theme: "Windows theme" with the one it means (screenshots: the screenshot's own theme,
        // shown as Windows').
        ImGui::TableNextColumn();
        const bool windows_light = c.screenshot ? palette().light : ui_host::windows_light_theme();
        const std::string theme = c.screenshot || settings.theme.empty() ? "auto" : settings.theme;
        draw_choice(c, "theme", t.theme_title, t.theme_text, theme,
                    {{"auto", std::string(t.theme_auto) + " (" + (windows_light ? t.theme_light : t.theme_dark) + ")"},
                     {"dark", t.theme_dark},
                     {"light", t.theme_light}},
                    enabled);
        ImGui::Dummy(ImVec2(0, 16 * s));

        // The player number the controller's LEDs show.
        ImGui::TableNextColumn();
        std::vector<Choice> players;
        for (int n = 1; n <= 8; ++n) {
            players.push_back({kPlayerValues[n - 1], std::string(t.player_label) + std::to_string(n)});
        }
        draw_choice(c, "player", t.player_title, t.player_text, std::to_string(settings.player), players, enabled);
        ImGui::Dummy(ImVec2(0, 16 * s));

        // The automatic power-off.
        ImGui::TableNextColumn();
        draw_choice(c, "auto_off", t.auto_off_title, t.auto_off_text, std::to_string(settings.auto_off),
                    {{"5", std::string(t.auto_off_after) + "5 min"},
                     {"10", std::string(t.auto_off_after) + "10 min"},
                     {"15", std::string(t.auto_off_after) + "15 min"},
                     {"30", std::string(t.auto_off_after) + "30 min"},
                     {"60", std::string(t.auto_off_after) + "1 h"},
                     {"0", t.auto_off_never}},
                    enabled);
        ImGui::Dummy(ImVec2(0, 16 * s));
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0, 6 * s));
    static bool open[5] = {};
    const Option options[] = {
        {"auto_audio_switch", t.audio_title, t.audio_text, t.audio_details},
        {"keep_headset_ready", t.ready_title, t.ready_text, t.ready_details},
        {"start_with_windows", t.autostart_title, t.autostart_text, nullptr},
        {"check_updates", t.check_updates_title, t.check_updates_text, nullptr},
        {"auto_update", t.auto_update_title, t.auto_update_text, nullptr},
    };
    const bool values[] = {settings.auto_audio_switch, settings.keep_headset_ready, settings.start_with_windows,
                           settings.check_updates, settings.auto_update};
    for (int i = 0; i < 5; ++i) {
        const auto& option = options[i];
        // Installing on its own needs the checks.
        const bool option_enabled = enabled && !(std::string(option.key) == "auto_update" && !settings.check_updates);
        ImGui::PushID(option.key);
        const float row = ImGui::GetCursorPosY();
        if (toggle("##switch", values[i], option_enabled, s)) {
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
            ImGui::PushStyleColor(ImGuiCol_TextLink, ImGui::ColorConvertU32ToFloat4(palette().lit));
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
    if (button(t.logs_button)) {
        open_log_folder();
    }
    ImGui::Dummy(ImVec2(0, 24 * s));
    help_text(t.settings_file);
}

}  // namespace pad2link::ui
