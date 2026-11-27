// pad2link-daemon: background process with an icon in the notification area. It owns the
// controller session (Bluetooth -> virtual USB controller with its headset and microphone),
// reconnects after a disconnection, shows the battery and warns when it runs low, and starts
// with Windows when asked. Logs: %LOCALAPPDATA%\Pad2Link\logs\daemon.log.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "autostart.hpp"
#include "pad2link/protocol/report.hpp"
#include "pad2link/session_win/ble_session.hpp"
#include "pad2link/version.hpp"
#include "strings.hpp"
#include "tray_ids.hpp"

namespace {

namespace fs = std::filesystem;
namespace proto = pad2link::protocol;
using pad2link::session_win::BleSession;
using pad2link::session_win::BleSessionStatus;
using namespace pad2link::daemon;

constexpr UINT kTrayMessage = WM_APP + 1;    // the icon's mouse events
constexpr UINT kStatusMessage = WM_APP + 2;  // the session's status changed
constexpr UINT kMenuAutostart = 1, kMenuLogs = 2, kMenuQuit = 3;
constexpr int kLowBattery = 15, kBatteryRearm = 25;  // percent
constexpr std::uintmax_t kMaxLogSize = 5 * 1024 * 1024;

// A line-per-event log file, rotated at start-up beyond kMaxLogSize (one old copy kept).
class LogFile {
public:
    void open(const fs::path& directory) {
        std::error_code ec;
        fs::create_directories(directory, ec);
        const auto path = directory / "daemon.log";
        if (fs::exists(path, ec) && fs::file_size(path, ec) > kMaxLogSize) {
            fs::rename(path, directory / "daemon.1.log", ec);
        }
        std::lock_guard lock(mutex_);
        out_.open(path, std::ios::app);
    }
    void write(const std::string& line) {
        const auto now = std::chrono::system_clock::now();
        const auto t = std::chrono::system_clock::to_time_t(now);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
        std::tm local{};
        localtime_s(&local, &t);
        char stamp[32];
        std::snprintf(stamp, sizeof(stamp), "%04d-%02d-%02d %02d:%02d:%02d.%03lld", local.tm_year + 1900, local.tm_mon + 1,
                      local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec, static_cast<long long>(ms));
        std::lock_guard lock(mutex_);
        if (out_) {
            out_ << stamp << "  " << line << '\n';
            out_.flush();
        }
    }

private:
    std::mutex mutex_;
    std::ofstream out_;
};

struct App {
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    UINT taskbar_created = 0;
    const Strings* text = &kEnglish;
    fs::path log_directory;
    LogFile log;

    std::mutex mutex;  // status
    BleSessionStatus status;
    bool low_battery_warned = false;  // UI thread only

    std::atomic<bool> stopping{false};
    std::thread session_thread;
};

App app;

bool light_taskbar() {
    DWORD value = 0, size = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                        L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS &&
           value != 0;
}

HICON load_icon(int dark_id, int light_id) {
    const int id = light_taskbar() ? light_id : dark_id;
    return static_cast<HICON>(LoadImageW(app.instance, MAKEINTRESOURCEW(id), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                         GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
}

std::optional<int> battery_percent(const BleSessionStatus& s) {
    if (s.bridge.power) {
        return proto::battery_percent_from_level(s.bridge.power->battery_level);
    }
    if (s.bridge.battery_mv) {
        return proto::battery_percent_from_mv(*s.bridge.battery_mv);
    }
    return std::nullopt;
}

bool charging(const BleSessionStatus& s) { return s.bridge.power && s.bridge.power->charging; }

// "Pad2Link 0.1.0"
std::wstring product_line() {
    const std::string version = pad2link::kVersion;
    return std::wstring(app.text->app) + L" " + std::wstring(version.begin(), version.end());
}

std::wstring status_text(const BleSessionStatus& s) {
    const auto& t = *app.text;
    switch (s.state) {
        case BleSessionStatus::State::Starting:
            return t.starting;
        case BleSessionStatus::State::Scanning:
            return t.scanning;
        case BleSessionStatus::State::Stopped:
            return t.stopped;
        case BleSessionStatus::State::Connected:
            break;
    }
    std::wstring text = t.connected;
    if (const auto percent = battery_percent(s)) {
        text += L"\n" + std::wstring(t.battery) + std::to_wstring(*percent) + L" %" + (charging(s) ? t.charging : L"");
    }
    if (!s.attached) {
        text += L"\n" + std::wstring(t.not_attached);
    }
    if (s.bridge.headset) {
        text += L"\n" + std::wstring(t.headset_playing);
    }
    if (s.bridge.microphone) {
        text += L"\n" + std::wstring(t.microphone_on);
    }
    return text;
}

void update_tray(bool add) {
    BleSessionStatus s;
    {
        std::lock_guard lock(app.mutex);
        s = app.status;
    }
    const auto percent = battery_percent(s);
    const bool low = s.state == BleSessionStatus::State::Connected && percent && *percent <= kLowBattery && !charging(s);
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = app.window;
    data.uID = 1;
    data.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_SHOWTIP;
    data.uCallbackMessage = kTrayMessage;
    data.hIcon = s.state != BleSessionStatus::State::Connected
                     ? load_icon(IDI_TRAY_DISCONNECTED_DARK, IDI_TRAY_DISCONNECTED_LIGHT)
                 : low ? load_icon(IDI_TRAY_BATTERY_LOW_DARK, IDI_TRAY_BATTERY_LOW_LIGHT)
                       : load_icon(IDI_TRAY_BLUETOOTH_DARK, IDI_TRAY_BLUETOOTH_LIGHT);
    wcsncpy_s(data.szTip, (product_line() + L"\n" + status_text(s)).c_str(), _TRUNCATE);

    // Low battery: one balloon per discharge, rearmed above kBatteryRearm or while charging.
    if (low && !app.low_battery_warned) {
        app.low_battery_warned = true;
        data.uFlags |= NIF_INFO;
        data.dwInfoFlags = NIIF_WARNING;
        wcsncpy_s(data.szInfoTitle, app.text->low_battery_title, _TRUNCATE);
        wcsncpy_s(data.szInfo, (std::wstring(app.text->low_battery_text) + std::to_wstring(*percent) + L" %").c_str(),
                  _TRUNCATE);
        app.log.write("battery low: " + std::to_string(*percent) + " %");
    } else if (percent && (*percent >= kBatteryRearm || charging(s))) {
        app.low_battery_warned = false;
    }

    Shell_NotifyIconW(add ? NIM_ADD : NIM_MODIFY, &data);
    if (add) {
        data.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &data);
    }
    DestroyIcon(data.hIcon);
}

void show_menu(int x, int y) {
    BleSessionStatus s;
    {
        std::lock_guard lock(app.mutex);
        s = app.status;
    }
    HMENU menu = CreatePopupMenu();
    auto first_line = status_text(s);
    first_line = first_line.substr(0, first_line.find(L'\n'));
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, product_line().c_str());
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, first_line.c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (autostart_enabled() ? MF_CHECKED : MF_UNCHECKED), kMenuAutostart, app.text->menu_autostart);
    AppendMenuW(menu, MF_STRING, kMenuLogs, app.text->menu_logs);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuQuit, app.text->menu_quit);
    SetForegroundWindow(app.window);  // so that the menu closes when clicking elsewhere
    TrackPopupMenuEx(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, x, y, app.window, nullptr);
    PostMessageW(app.window, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

void stop_session() {
    app.stopping = true;
    if (app.session_thread.joinable()) {
        app.session_thread.join();
    }
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == app.taskbar_created && app.taskbar_created != 0) {  // Explorer restarted
        update_tray(true);
        return 0;
    }
    switch (message) {
        case kTrayMessage:
            switch (LOWORD(lparam)) {
                case WM_CONTEXTMENU:
                case NIN_SELECT:
                case NIN_KEYSELECT:
                    show_menu(GET_X_LPARAM(wparam), GET_Y_LPARAM(wparam));
                    break;
                default:
                    break;
            }
            return 0;
        case kStatusMessage:
            update_tray(false);
            return 0;
        case WM_SETTINGCHANGE:
            if (lparam && std::wstring(reinterpret_cast<const wchar_t*>(lparam)) == L"ImmersiveColorSet") {
                update_tray(false);  // the taskbar went light or dark
            }
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wparam)) {
                case kMenuAutostart: {
                    const bool enable = !autostart_enabled();
                    set_autostart(enable);
                    app.log.write(enable ? "start with Windows: on" : "start with Windows: off");
                    break;
                }
                case kMenuLogs:
                    ShellExecuteW(nullptr, L"open", app.log_directory.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    break;
                case kMenuQuit:
                    DestroyWindow(window);
                    break;
                default:
                    break;
            }
            return 0;
        case WM_ENDSESSION:
            if (wparam) {  // logging off or shutting down: release the controller cleanly
                app.log.write("Windows session ending");
                stop_session();
            }
            return 0;
        case WM_DESTROY: {
            NOTIFYICONDATAW data{};
            data.cbSize = sizeof(data);
            data.hWnd = window;
            data.uID = 1;
            Shell_NotifyIconW(NIM_DELETE, &data);
            PostQuitMessage(0);
            return 0;
        }
        default:
            return DefWindowProcW(window, message, wparam, lparam);
    }
}

fs::path local_app_data() {
    PWSTR path = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path))) {
        out = path;
    }
    CoTaskMemFree(path);
    return out;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    app.instance = instance;
    app.text = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH ? &kFrench : &kEnglish;

    // Single instance: the daemon owns the controller and the virtual device. The mutex lives as
    // long as the process.
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\Pad2Link.Daemon");
    if (single == nullptr || GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr, app.text->already_running, app.text->app, MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    app.log_directory = local_app_data() / "Pad2Link" / "logs";
    app.log.open(app.log_directory);
    app.log.write(std::string("Pad2Link daemon ") + pad2link::kVersion + " started");

    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.lpszClassName = L"Pad2Link.Daemon";
    RegisterClassExW(&window_class);
    // A hidden top-level window (not message-only: it must receive broadcasts such as
    // TaskbarCreated and WM_SETTINGCHANGE).
    app.window = CreateWindowExW(0, window_class.lpszClassName, L"Pad2Link", 0, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    app.taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    update_tray(true);

    app.session_thread = std::thread([] {
        pad2link::session_win::BleSessionOptions options;  // scan until found, reconnect, fast link if bonded
        BleSession session(options);
        session.on_log([](const std::string& line) { app.log.write(line); });
        session.on_status([](const BleSessionStatus& s) {
            {
                std::lock_guard lock(app.mutex);
                app.status = s;
            }
            PostMessageW(app.window, kStatusMessage, 0, 0);
        });
        if (!session.run([] { return app.stopping.load(); })) {
            app.log.write("session ended: " + session.last_error());
        }
    });

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    stop_session();
    app.log.write("Pad2Link daemon stopped");
    ReleaseMutex(single);
    CloseHandle(single);
    return 0;
}
