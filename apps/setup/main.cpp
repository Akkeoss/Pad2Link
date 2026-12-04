// pad2link-setup: Pad2Link's installer, in the style of its window (ui_host). One window, three
// screens: Install (the logo, a button, the start with Windows), the steps while it works, and the
// uninstallation (`--uninstall`, from Windows' installed apps). `--update` (the daemon, with a newer
// release's setup) goes straight to the steps and leaves the start with Windows as it is.
// Everything for the current user (installer.hpp); the work runs on its own thread, the window only
// shows its steps.
// clang-format off
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
// clang-format on

#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "imgui.h"
#include "installer.hpp"
#include "pad2link/ui_host/widgets.hpp"
#include "pad2link/ui_host/window.hpp"
#include "pad2link/version.hpp"
#include "strings.hpp"

namespace {

namespace fs = std::filesystem;
namespace ui = pad2link::ui;
namespace st = pad2link::setup;

enum class StepState { Pending, Active, Done, Skipped, Failed };

struct Step {
    std::string label;
    StepState state = StepState::Pending;
};

// What the worker thread shares with the window.
struct Work {
    std::mutex mutex;
    std::vector<Step> steps;
    std::string error;    // why it stopped, when it did
    std::string note;     // shown at the end (a restart to do, something left)
    bool finished = false;
    bool succeeded = false;
    std::chrono::steady_clock::time_point finished_at{};

    void set(std::size_t i, StepState state, const char* label = nullptr) {
        std::lock_guard lock(mutex);
        steps[i].state = state;
        if (label != nullptr) {
            steps[i].label = label;
        }
    }
    void finish(bool ok, std::string why = {}) {
        std::lock_guard lock(mutex);
        finished = true;
        succeeded = ok;
        error = std::move(why);
        finished_at = std::chrono::steady_clock::now();
    }
};

enum class Screen { Welcome, Working, ConfirmUninstall };

// The steps' icons: a tick, a turning arc, an empty circle, a cross.
void step_icon(ImDrawList* list, ImVec2 centre, float r, StepState state) {
    switch (state) {
        case StepState::Done: {
            const ImVec2 points[] = {ImVec2(centre.x - r * 0.7f, centre.y + r * 0.05f),
                                     ImVec2(centre.x - r * 0.2f, centre.y + r * 0.55f),
                                     ImVec2(centre.x + r * 0.75f, centre.y - r * 0.5f)};
            list->AddPolyline(points, 3, ui::palette().good, ImDrawFlags_None, r * 0.26f);
            break;
        }
        case StepState::Active: {
            const float start = static_cast<float>(ImGui::GetTime()) * 5.0f;
            list->PathArcTo(centre, r * 0.8f, start, start + 4.7f, 24);
            list->PathStroke(ui::palette().lit, ImDrawFlags_None, r * 0.24f);
            break;
        }
        case StepState::Failed:
            list->AddLine(ImVec2(centre.x - r * 0.6f, centre.y - r * 0.6f), ImVec2(centre.x + r * 0.6f, centre.y + r * 0.6f),
                          IM_COL32(0xE0, 0x6C, 0x5F, 0xFF), r * 0.24f);
            list->AddLine(ImVec2(centre.x + r * 0.6f, centre.y - r * 0.6f), ImVec2(centre.x - r * 0.6f, centre.y + r * 0.6f),
                          IM_COL32(0xE0, 0x6C, 0x5F, 0xFF), r * 0.24f);
            break;
        case StepState::Pending:
        case StepState::Skipped:
            list->AddCircle(centre, r * 0.7f, ui::palette().line, 0, r * 0.16f);
            break;
    }
}

// Text centred on the window's width at the current height.
void centred_text(const char* text, ImU32 colour) {
    const float width = ImGui::CalcTextSize(text).x;
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - width) / 2);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(colour));
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

// The bottom bar: a line above, a dim sentence on the left, the licence link and the version on the
// right (the welcome screen), or buttons on the right.
float footer_top(float s) { return ImGui::GetWindowHeight() - 52 * s; }

void footer_line(float s) {
    const ImVec2 origin = ImGui::GetWindowPos();
    const float y = origin.y + footer_top(s);
    ImGui::GetWindowDrawList()->AddLine(ImVec2(origin.x, y), ImVec2(origin.x + ImGui::GetWindowWidth(), y), ui::palette().hover,
                                        1.0f);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    // PAD2LINK_SCREENSHOT=[setup][:fr|:en[:dark|:light]] (tools/screenshots/capture.ps1): the welcome
    // screen as on a PC without Pad2Link nor usbip-win2, in that language and theme.
    char shot_value[32] = {};
    const bool shot = GetEnvironmentVariableA("PAD2LINK_SCREENSHOT", shot_value, sizeof(shot_value)) > 0;
    const std::string shot_text = shot_value;
    const auto colon = shot_text.find(':');
    const std::string shot_rest = colon == std::string::npos ? "" : shot_text.substr(colon + 1);
    const auto second = shot_rest.find(':');
    const std::string shot_language = shot_rest.substr(0, second);
    const std::string shot_theme = second == std::string::npos ? "" : shot_rest.substr(second + 1);
    // Windows' app theme, or the screenshot's.
    pad2link::ui_host::set_theme(shot_theme == "dark"    ? pad2link::ui_host::Theme::Dark
                                 : shot_theme == "light" ? pad2link::ui_host::Theme::Light
                                                         : pad2link::ui_host::Theme::Auto);
    const bool french = shot_language.empty() ? PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH : shot_language == "fr";
    const st::Text& t = french ? st::kFrench : st::kEnglish;
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const bool updating = argc >= 2 && std::wstring(argv[1]) == L"--update";
    // The installed copy (without Pad2Link's programs) can only uninstall, however it is started.
    const bool uninstalling =
        (argc >= 2 && std::wstring(argv[1]) == L"--uninstall") || (!updating && !st::payload_embedded());
    LocalFree(argv);
    const fs::path dir = st::install_dir();

    wchar_t self_buffer[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, self_buffer, MAX_PATH);
    const fs::path self = self_buffer;
    if (uninstalling) {
        // From the installed copy: a temporary copy does the work, so that the folder can go.
        std::error_code ec;
        if (fs::equivalent(self.parent_path(), dir, ec)) {
            wchar_t temp[MAX_PATH] = {};
            GetTempPathW(MAX_PATH, temp);
            const fs::path copy = fs::path(temp) / (L"pad2link-uninstall-" + std::to_wstring(GetCurrentProcessId()) + L".exe");
            fs::copy_file(self, copy, fs::copy_options::overwrite_existing, ec);
            if (!ec) {
                ShellExecuteW(nullptr, L"open", copy.c_str(), L"--uninstall", nullptr, SW_SHOWNORMAL);
                return 0;
            }
        }
    }

    // One setup at a time.
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\Pad2Link.Setup");
    if (single == nullptr || GetLastError() == ERROR_ALREADY_EXISTS || (shot && (uninstalling || updating))) {
        return 0;
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    const auto installed = shot ? std::optional<std::string>{} : st::installed_version();
    bool autostart = installed ? st::autostart_enabled(dir) : true;
    bool remove_data = false;
    const bool usbip_ready = !shot && st::usbip_installed();
    bool remove_usbip = usbip_ready && st::usbip_installed_by_pad2link();  // offered checked when it came with Pad2Link
    Screen screen = uninstalling ? Screen::ConfirmUninstall : Screen::Welcome;
    Work work;
    std::thread worker;
    std::string licence;

    const auto start_install = [&] {
        work.steps = {{t.step_files}, {t.step_shortcut}, {usbip_ready ? t.step_usbip_present : t.step_usbip}, {t.step_launch}};
        screen = Screen::Working;
        worker = std::thread([&work, &t, dir, start_with_windows = autostart, usbip_ready] {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            std::string error;
            work.set(0, StepState::Active);
            st::stop_pad2link();
            if (!st::extract_payload(dir, error)) {
                work.set(0, StepState::Failed);
                work.finish(false, error);
                return;
            }
            work.set(0, StepState::Done);
            work.set(1, StepState::Active);
            if (!st::create_shortcut(dir, error) || !st::register_uninstall(dir, error)) {
                work.set(1, StepState::Failed);
                work.finish(false, error);
                return;
            }
            st::set_autostart(dir, start_with_windows);
            work.set(1, StepState::Done);
            work.set(2, StepState::Active);
            if (usbip_ready) {
                work.set(2, StepState::Done);
            } else if (st::usbip_embedded() && st::run_usbip_installer(error)) {
                work.set(2, StepState::Done);
                std::lock_guard lock(work.mutex);
                work.note = t.restart_usbip;
            } else {
                work.set(2, StepState::Skipped, t.step_usbip_missing);
            }
            work.set(3, StepState::Active);
            if (!st::launch_pad2link(dir, false)) {  // the window when the setup closes: not over its note
                work.set(3, StepState::Failed);
                work.finish(false, "Pad2Link did not start");
                return;
            }
            work.set(3, StepState::Done);
            work.finish(true);
            CoUninitialize();
        });
    };

    const auto start_update = [&] {
        work.steps = {{t.step_stop}, {t.step_update_files}, {t.step_launch}};
        screen = Screen::Working;
        worker = std::thread([&work, dir] {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            std::string error;
            work.set(0, StepState::Active);
            const bool window = st::window_open();
            st::stop_pad2link();
            work.set(0, StepState::Done);
            work.set(1, StepState::Active);
            if (!st::extract_payload(dir, error) || !st::create_shortcut(dir, error) || !st::register_uninstall(dir, error)) {
                work.set(1, StepState::Failed);
                work.finish(false, error);
                return;
            }
            work.set(1, StepState::Done);
            work.set(2, StepState::Active);
            if (!st::launch_pad2link(dir, window)) {
                work.set(2, StepState::Failed);
                work.finish(false, "Pad2Link did not start");
                return;
            }
            work.set(2, StepState::Done);
            work.finish(true);
            CoUninitialize();
        });
    };
    if (updating) {
        start_update();
    }

    const auto start_uninstall = [&] {
        const bool fast_links = st::fast_links_written();
        work.steps = {{t.step_stop}};
        if (fast_links) {
            work.steps.push_back({t.step_fast_link});
        }
        work.steps.push_back({t.step_entries});
        work.steps.push_back({t.step_remove});
        if (remove_data) {
            work.steps.push_back({t.step_data});
        }
        const bool usbip = usbip_ready && remove_usbip;
        if (usbip) {
            work.steps.push_back({t.step_remove_usbip});
        }
        screen = Screen::Working;
        worker = std::thread([&work, &t, dir, fast_links, remove_settings = remove_data, usbip] {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            std::size_t i = 0;
            work.set(i, StepState::Active);
            st::stop_pad2link();
            work.set(i++, StepState::Done);
            if (fast_links) {  // before the files: pad2link-fastlink does it
                std::string error;
                bool restart = false;
                work.set(i, StepState::Active);
                if (st::remove_fast_links(dir, restart, error)) {
                    work.set(i, StepState::Done);
                    if (restart) {
                        std::lock_guard lock(work.mutex);
                        work.note = t.restart;
                    }
                } else {
                    work.set(i, StepState::Skipped);
                    std::lock_guard lock(work.mutex);
                    work.note = t.fast_link_kept;
                }
                ++i;
            }
            work.set(i, StepState::Active);
            st::remove_shortcut();
            st::set_autostart(dir, false);
            st::unregister_uninstall();
            work.set(i++, StepState::Done);
            work.set(i, StepState::Active);
            st::remove_files(dir);
            work.set(i++, StepState::Done);
            if (remove_settings) {
                work.set(i, StepState::Active);
                st::remove_user_data();
                work.set(i++, StepState::Done);
            }
            if (usbip) {  // last: Pad2Link no longer uses it
                std::string error;
                work.set(i, StepState::Active);
                work.set(i, st::run_usbip_uninstaller(error) ? StepState::Done : StepState::Skipped);
            }
            work.finish(true);
            CoUninitialize();
        });
    };

    pad2link::ui_host::WindowOptions options;
    options.class_name = L"Pad2Link.Setup";
    options.title = uninstalling ? t.title_uninstall : updating ? t.title_update : t.title_install;
    options.width = 660;
    options.height = 440;
    options.centred = true;
    const int code = pad2link::ui_host::run(instance, show, options, [&](const pad2link::ui_host::Frame& frame) {
        const float s = frame.scale;
        ImDrawList* list = ImGui::GetWindowDrawList();
        const ImVec2 origin = ImGui::GetWindowPos();
        const float width = ImGui::GetWindowWidth();

        if (screen == Screen::Welcome) {
            // The logo, the name, the sentence, the button, the start with Windows; centred.
            const float logo = 88 * s;
            const float top = (footer_top(s) - 300 * s) / 2;
            ui::draw_logo(list, ImVec2(origin.x + (width - logo) / 2, origin.y + top), logo);
            ImGui::SetCursorPosY(top + logo + 14 * s);
            ImGui::PushFont(frame.title, 32.0f);
            centred_text("Pad2Link", ui::palette().text_lit);
            ImGui::PopFont();
            ImGui::PushFont(nullptr, 16.0f);
            centred_text(t.tagline, ui::palette().text_dim);
            ImGui::PopFont();
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 18 * s);
            const ImVec2 button(300 * s, 48 * s);
            ImGui::SetCursorPosX((width - button.x) / 2);
            const bool same = installed && *installed == pad2link::kVersion;
            ImGui::PushFont(frame.title, 18.0f);
            if (ui::accent_button(!installed ? t.install : same ? t.reinstall : t.update, button)) {
                start_install();
            }
            ImGui::PopFont();
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 10 * s);
            ImGui::PushFont(nullptr, 17.0f);
            const float box = ImGui::GetFontSize() * 1.6f + ImGui::CalcTextSize(t.autostart).x;
            ImGui::SetCursorPosX((width - box) / 2);
            ui::check_box(t.autostart, &autostart);
            ImGui::PopFont();

            footer_line(s);
            ImGui::PushFont(nullptr, 14.0f);
            const char* right = pad2link::kVersion;
            const float right_width = ImGui::CalcTextSize(t.licence).x + ImGui::CalcTextSize(right).x + 14 * s;
            // One line centred in the bar, two from its top.
            const char* sentence = usbip_ready ? t.footer_ready : t.footer;
            const float wrap = width - right_width - 40 * s;
            const float one_line = footer_top(s) + (52 * s - ImGui::GetTextLineHeight()) / 2;
            ImGui::SetCursorPos(ImVec2(20 * s, ImGui::CalcTextSize(sentence).x + 20 * s <= wrap ? one_line : footer_top(s) + 6 * s));
            ImGui::PushTextWrapPos(wrap);
            ui::help_text(sentence);
            ImGui::PopTextWrapPos();
            ImGui::SetCursorPos(ImVec2(width - right_width - 20 * s, one_line));
            ImGui::PushStyleColor(ImGuiCol_TextLink, ImVec4(0.5f, 0.68f, 0.92f, 1.0f));
            if (ImGui::TextLink(t.licence)) {
                licence = st::licence_text();
                ImGui::OpenPopup("##licence");
            }
            ImGui::PopStyleColor();
            ImGui::SameLine(0, 14 * s);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ui::palette().text_dim), "%s", right);
            ImGui::PopFont();
            // The licence, over the window.
            ImGui::SetNextWindowSize(ImVec2(width - 60 * s, ImGui::GetWindowHeight() - 60 * s));
            ImGui::SetNextWindowPos(ImVec2(origin.x + 30 * s, origin.y + 30 * s));
            ImGui::PushStyleColor(ImGuiCol_PopupBg, ImGui::ColorConvertU32ToFloat4(ui::palette().panel));
            if (ImGui::BeginPopupModal("##licence", nullptr, ImGuiWindowFlags_NoDecoration)) {
                ImGui::BeginChild("##text", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() - 6 * s));
                ImGui::PushFont(nullptr, 14.0f);
                ImGui::TextWrapped("%s", licence.c_str());
                ImGui::PopFont();
                ImGui::EndChild();
                if (ui::button(t.close)) {
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }
            ImGui::PopStyleColor();
            return true;
        }

        if (screen == Screen::ConfirmUninstall) {
            const float logo = 64 * s;
            ui::draw_logo(list, ImVec2(origin.x + 48 * s, origin.y + 36 * s), logo);
            ImGui::SetCursorPos(ImVec2(48 * s + logo + 18 * s, 48 * s));
            ImGui::PushFont(frame.title, 26.0f);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ui::palette().text_lit), "%s", t.uninstall_question);
            ImGui::PopFont();
            ImGui::SetCursorPos(ImVec2(48 * s, 36 * s + logo + 24 * s));
            ImGui::PushTextWrapPos(width - 48 * s);
            ui::help_text(t.uninstall_text);
            ImGui::PopTextWrapPos();
            ImGui::SetCursorPos(ImVec2(48 * s, ImGui::GetCursorPosY() + 16 * s));
            ui::check_box(t.remove_data, &remove_data);
            if (usbip_ready) {
                ImGui::SetCursorPos(ImVec2(48 * s, ImGui::GetCursorPosY() + 10 * s));
                ui::check_box(t.remove_usbip, &remove_usbip);
                ImGui::SetCursorPos(ImVec2(48 * s + ImGui::GetFontSize() * 1.6f, ImGui::GetCursorPosY() + 2 * s));
                ImGui::PushFont(nullptr, 14.5f);
                ImGui::PushTextWrapPos(width - 48 * s);
                ui::help_text(t.remove_usbip_note);
                ImGui::PopTextWrapPos();
                ImGui::PopFont();
            }
            footer_line(s);
            const ImVec2 button(130 * s, 36 * s);
            ImGui::SetCursorPos(ImVec2(width - 2 * button.x - 30 * s, footer_top(s) + 8 * s));
            if (ui::accent_button(t.uninstall, button)) {
                start_uninstall();
            }
            ImGui::SameLine(0, 10 * s);
            if (ui::button(t.cancel, true, button)) {
                return false;
            }
            return true;
        }

        // The steps.
        std::vector<Step> steps;
        bool finished = false, succeeded = false;
        std::string error, note;
        std::chrono::steady_clock::time_point finished_at;
        {
            std::lock_guard lock(work.mutex);
            steps = work.steps;
            finished = work.finished;
            succeeded = work.succeeded;
            error = work.error;
            note = work.note;
            finished_at = work.finished_at;
        }
        if (finished && succeeded && !uninstalling && note.empty() &&
            std::chrono::steady_clock::now() - finished_at > std::chrono::milliseconds(1200)) {
            return false;  // installed and started: the setup goes away
        }
        if (!finished) {
            pad2link::ui_host::keep_drawing();  // the active step's turning arc
        }
        const float logo = 56 * s;
        ui::draw_logo(list, ImVec2(origin.x + 48 * s, origin.y + 32 * s), logo);
        ImGui::SetCursorPos(ImVec2(48 * s + logo + 18 * s, 34 * s));
        ImGui::BeginGroup();
        ImGui::PushFont(frame.title, 24.0f);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ui::palette().text_lit), "%s",
                           uninstalling ? t.uninstalling : updating ? t.updating : t.installing);
        ImGui::PopFont();
        ImGui::PushFont(nullptr, 15.5f);
        ui::help_text(uninstalling || updating ? "" : usbip_ready ? t.installing_sub_ready : t.installing_sub);
        ImGui::PopFont();
        ImGui::EndGroup();

        // The bar.
        float done = 0;
        for (const auto& step : steps) {
            done += step.state == StepState::Done || step.state == StepState::Skipped ? 1.0f
                    : step.state == StepState::Active                                  ? 0.5f
                                                                                      : 0.0f;
        }
        const float fraction = steps.empty() ? 0 : done / static_cast<float>(steps.size());
        const ImVec2 bar_at(origin.x + 48 * s, origin.y + 32 * s + logo + 26 * s);
        const float bar_width = width - 96 * s;
        list->AddRectFilled(bar_at, ImVec2(bar_at.x + bar_width, bar_at.y + 8 * s), ui::palette().track, 4 * s);
        list->AddRectFilled(bar_at, ImVec2(bar_at.x + bar_width * fraction, bar_at.y + 8 * s), ui::palette().lit, 4 * s);
        char percent[16];
        std::snprintf(percent, sizeof(percent), "%d %%", static_cast<int>(std::lround(fraction * 100)));
        ImGui::PushFont(nullptr, 13.5f);
        list->AddText(ImVec2(bar_at.x + bar_width - ImGui::CalcTextSize(percent).x, bar_at.y + 14 * s), ui::palette().text_dim, percent);
        ImGui::PopFont();

        // The steps' list.
        float y = bar_at.y + 44 * s;
        ImGui::PushFont(nullptr, 16.0f);
        for (const auto& step : steps) {
            const float line = ImGui::GetTextLineHeight();
            step_icon(list, ImVec2(bar_at.x + 10 * s, y + line / 2), 10 * s, step.state);
            const ImU32 colour = step.state == StepState::Active                                         ? ui::palette().text_lit
                                 : step.state == StepState::Pending || step.state == StepState::Skipped ? ui::palette().text_dim
                                                                                                        : ui::palette().text;
            list->AddText(ImVec2(bar_at.x + 34 * s, y), colour, step.label.c_str());
            y += line + 13 * s;
        }
        ImGui::PopFont();
        if (finished && (!succeeded || !note.empty() || uninstalling)) {
            ImGui::SetCursorScreenPos(ImVec2(bar_at.x, y + 4 * s));
            ImGui::BeginGroup();  // every line from the steps' left edge, not the window's
            ImGui::PushTextWrapPos(width - 48 * s);
            if (!succeeded) {
                ImGui::TextColored(ImVec4(0.88f, 0.42f, 0.37f, 1.0f), "%s%s", t.failed, error.c_str());
            } else if (uninstalling) {
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ui::palette().text_lit), "%s", t.uninstalled);
            }
            if (!note.empty()) {
                ui::help_text(note.c_str());
            }
            ImGui::PopTextWrapPos();
            ImGui::EndGroup();
        }

        footer_line(s);
        const ImVec2 button(120 * s, 36 * s);
        ImGui::SetCursorPos(ImVec2(width - button.x - 20 * s, footer_top(s) + 8 * s));
        if (ui::button(finished ? t.close : t.cancel, finished, button)) {
            return false;
        }
        return true;
    });

    if (worker.joinable()) {
        worker.join();
    }
    if (!uninstalling && !updating && work.finished && work.succeeded) {
        st::open_window(dir);  // installed: Pad2Link's window, where the setup was
    }
    if (uninstalling) {
        // The temporary copy that did the uninstallation deletes itself once closed.
        wchar_t temp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, temp);
        std::error_code ec;
        if (fs::equivalent(self.parent_path(), fs::path(temp), ec)) {
            std::wstring command = L"cmd.exe /c ping 127.0.0.1 -n 3 > nul & del \"" + self.wstring() + L"\"";
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION process{};
            if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup,
                               &process)) {
                CloseHandle(process.hThread);
                CloseHandle(process.hProcess);
            }
        }
    }
    CoUninitialize();
    ReleaseMutex(single);
    CloseHandle(single);
    return code;
}
