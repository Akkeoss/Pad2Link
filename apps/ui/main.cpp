// pad2link-ui: the settings and test window (Dear ImGui on Direct3D 11). It talks to the daemon
// over its pipe (src/ipc): status and settings, and the input states it pushes for the test page.
// A navigation column on the left, the page on the right (pages.hpp).
#include <windows.h>

#include <optional>
#include <string>
#include <utility>

#include "audio_check.hpp"
#include "controller_view.hpp"
#include "daemon_link.hpp"
#include "imgui.h"
#include "pad2link/crash_win/crash_dump.hpp"
#include "pad2link/ui_host/window.hpp"
#include "pages.hpp"
#include "strings.hpp"
#include "theme.hpp"

namespace {

namespace ui = pad2link::ui;

enum class Page { Controller, Test, Audio, Diagnostic, Preferences, About };

// The navigation column: one row per page, the current one marked like Steam's lists.
void draw_navigation(Page& page, const ui::Strings& t, float s) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    list->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), ui::palette().panel);
    ImGui::Dummy(ImVec2(0, 6 * s));
    const struct {
        Page page;
        const char* label;
    } rows[] = {{Page::Controller, t.nav_controller},
                {Page::Test, t.nav_test},
                {Page::Audio, t.nav_audio},
                {Page::Diagnostic, t.nav_diagnostic},
                {Page::Preferences, t.nav_preferences},
                {Page::About, t.nav_about}};
    const float height = 38 * s;
    for (const auto& row : rows) {
        const ImVec2 at(origin.x, ImGui::GetCursorScreenPos().y);
        ImGui::PushID(row.label);
        if (ImGui::InvisibleButton("##page", ImVec2(size.x, height))) {
            page = row.page;
        }
        const bool current = page == row.page;
        if (current || ImGui::IsItemHovered()) {
            list->AddRectFilled(at, ImVec2(at.x + size.x, at.y + height), ui::palette().hover);
        }
        if (current) {
            list->AddRectFilled(at, ImVec2(at.x + 3 * s, at.y + height), ui::palette().lit);
        }
        list->AddText(ImVec2(at.x + 22 * s, at.y + (height - ImGui::GetTextLineHeight()) / 2),
                      current ? ui::palette().text : ui::palette().text_dim, row.label);
        ImGui::PopID();
    }
}

// PAD2LINK_SCREENSHOT=<page>[:fr|:en[:dark|:light]] (tools/screenshots/capture.ps1): the window
// opens on that page, in that language and theme, with the controller's address and serial number
// hidden, beside the window that may already be open.
struct Screenshot {
    Page page = Page::Controller;
    std::string language;  // empty: the daemon's
    std::string theme;     // empty: the daemon's
};

std::optional<Screenshot> screenshot_mode() {
    char value[64] = {};
    if (GetEnvironmentVariableA("PAD2LINK_SCREENSHOT", value, sizeof(value)) == 0) {
        return std::nullopt;
    }
    std::string text = value;
    Screenshot shot;
    if (const auto colon = text.find(':'); colon != std::string::npos) {
        shot.language = text.substr(colon + 1);
        text.resize(colon);
        if (const auto second = shot.language.find(':'); second != std::string::npos) {
            shot.theme = shot.language.substr(second + 1);
            shot.language.resize(second);
        }
    }
    const std::pair<const char*, Page> pages[] = {{"controller", Page::Controller}, {"test", Page::Test},
                                                  {"audio", Page::Audio},           {"diagnostic", Page::Diagnostic},
                                                  {"preferences", Page::Preferences}, {"about", Page::About}};
    for (const auto& [name, page] : pages) {
        if (text == name) {
            shot.page = page;
        }
    }
    return shot;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    pad2link::crash_win::install_crash_dumps(L"pad2link-ui");
    const bool windows_french = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH;
    const auto shot = screenshot_mode();
    // One window: a second start (the icon's menu, a shortcut) brings the open one to the front.
    HANDLE single = shot ? nullptr : CreateMutexW(nullptr, TRUE, L"Local\\Pad2Link.Window");
    if (!shot && (single == nullptr || GetLastError() == ERROR_ALREADY_EXISTS)) {
        if (HWND existing = FindWindowW(L"Pad2Link.Window", nullptr)) {
            ShowWindow(existing, IsIconic(existing) ? SW_RESTORE : SW_SHOW);
            SetForegroundWindow(existing);
        }
        return 0;
    }

    ui::ControllerView view;
    std::string error;
    const bool drawing = view.load(error);
    ui::DaemonLink link;
    link.start();
    ui::AudioCheck audio;
    Page page = shot ? shot->page : Page::Controller;

    pad2link::ui_host::WindowOptions options;
    options.class_name = L"Pad2Link.Window";
    options.title = L"Pad2Link";
    options.width = 1164;
    // Screenshots of Preferences: the whole page, taller than the window opens.
    options.height = shot && shot->page == Page::Preferences ? 875.0f : 781.0f;
    options.min_width = 820;
    options.min_height = 600;
    options.zoom = 1.15f;  // text that reads well at 100 % on a large screen
    const int code = pad2link::ui_host::run(instance, show, options, [&](const pad2link::ui_host::Frame& frame) {
        if (!drawing && !error.empty()) {
            MessageBoxA(pad2link::ui_host::window(), error.c_str(), "Pad2Link", MB_OK | MB_ICONERROR);
            error.clear();
        }
        // The language the daemon keeps (Windows' until it answers).
        const std::string theme = shot && !shot->theme.empty() ? shot->theme : link.settings().theme;
        pad2link::ui_host::set_theme(theme == "light"  ? pad2link::ui_host::Theme::Light
                                     : theme == "dark" ? pad2link::ui_host::Theme::Dark
                                                       : pad2link::ui_host::Theme::Auto);  // auto, or not known yet
        const auto language = shot && !shot->language.empty() ? shot->language : link.settings().language;
        const bool french = language == "fr" || (language != "en" && windows_french);
        const ui::Strings& text = french ? ui::kFrench : ui::kEnglish;
        ui::PageContext context{text, french, frame.scale, frame.title, link, shot.has_value()};
        ImGui::BeginChild("##navigation", ImVec2(230 * frame.scale, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
        draw_navigation(page, text, frame.scale);
        ImGui::EndChild();
        ImGui::SameLine(0, 0);
        ImGui::BeginChild("##page", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
        switch (page) {
            case Page::Controller:
                ui::draw_controller_page(context);
                break;
            case Page::Test:
                ui::draw_test_page(context, view);
                break;
            case Page::Audio:
                ui::draw_audio_page(context, audio);
                break;
            case Page::Diagnostic:
                ui::draw_diagnostic_page(context);
                break;
            case Page::Preferences:
                ui::draw_preferences_page(context);
                break;
            case Page::About:
                ui::draw_about_page(context);
                break;
        }
        ImGui::EndChild();
        ui::draw_update_dialog(context);
        return true;
    });

    link.stop();
    if (single != nullptr) {
        ReleaseMutex(single);
        CloseHandle(single);
    }
    return code;
}
