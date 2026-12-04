// pad2link-daemon: background process with an icon in the notification area. It owns the
// controller session (Bluetooth -> virtual USB controller with its headset and microphone),
// reconnects after a disconnection, shows the battery and warns when it runs low, and starts
// with Windows when asked. Logs: %LOCALAPPDATA%\Pad2Link\logs\daemon.log. Clients (the UI,
// `pad2link-cli daemon`) read the status and change the settings over a pipe private to the user
// (src/ipc).
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "autostart.hpp"
#include "directinput.hpp"
#include "pad2link/audio_win/default_devices.hpp"
#include "pad2link/crash_win/crash_dump.hpp"
#include "pad2link/ipc/pipe_win.hpp"
#include "pad2link/protocol/motion.hpp"
#include "pad2link/protocol/report.hpp"
#include "pad2link/session_win/ble_session.hpp"
#include "pad2link/session_win/fast_link.hpp"
#include "pad2link/session_win/usb_presence.hpp"
#include "pad2link/session_win/usb_session.hpp"
#include "pad2link/update/version.hpp"
#include "pad2link/version.hpp"
#include "settings.hpp"
#include "strings.hpp"
#include "tray_ids.hpp"
#include "updater.hpp"

namespace {

namespace fs = std::filesystem;
namespace proto = pad2link::protocol;
using pad2link::session_win::BleSession;
using pad2link::session_win::BleSessionStatus;
using pad2link::session_win::UsbSession;
using pad2link::session_win::UsbSessionStatus;
using namespace pad2link::daemon;

constexpr UINT kTrayMessage = WM_APP + 1;    // the icon's mouse events
constexpr UINT kStatusMessage = WM_APP + 2;  // the session's status changed
constexpr UINT kAudioMessage = WM_APP + 3;   // an audio device or a default device changed
constexpr UINT kIpcMessage = WM_APP + 4;     // a client's request, answered on the UI thread
constexpr UINT kUpdateMessage = WM_APP + 5;  // a newer release was found: the balloon
constexpr float kHeadsetVolumeCeiling = 0.70f;  // the controller's headphones when a headset goes in
constexpr UINT kMenuAutostart = 1, kMenuLogs = 2, kMenuQuit = 3, kMenuAudioSwitch = 4, kMenuHeadsetReady = 5, kMenuOpen = 6;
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

    std::mutex mutex;  // status, usb_status
    BleSessionStatus status;
    UsbSessionStatus usb_status;
    bool low_battery_warned = false;  // UI thread only

    fs::path settings_path;
    Settings settings;                          // UI thread only
    pad2link::audio_win::DefaultAudioSwitch audio;  // UI thread only
    bool audio_connected = false;                   // UI thread only: connected at the last update
    std::uint8_t logged_jack = 0xFF;                // UI thread only: jack meaning last logged
    int logged_battery = -1;                        // UI thread only: battery percent last logged
    bool logged_charging = false;
    std::wstring capped_headphones;                 // UI thread only: volume lowered for this plug
    std::atomic<bool> audio_event_pending{false};   // one kAudioMessage in the queue at a time

    std::atomic<bool> stopping{false};
    std::unique_ptr<BleSession> session;
    std::thread session_thread;
    std::unique_ptr<UsbSession> usb_session;
    std::thread usb_thread;
    pad2link::ipc::PipeServer ipc;
    // The test page asks for the motion (command=motion) every second while it shows: over
    // Bluetooth, report 0x05 is listened to until the lease ends (UI thread only).
    std::chrono::steady_clock::time_point motion_until{};
    bool motion_on = false;
    // The fast link's administrator step (pad2link-fastlink), run on its own thread.
    std::atomic<bool> fast_link_busy{false};
    std::atomic<bool> fast_link_written_now{false};  // written by this run: Windows reads it at its next start
    std::atomic<bool> fast_link_removed_now{false};  // removed by this run
    std::mutex fast_link_mutex;
    std::string fast_link_result;  // the helper's last outcome, under fast_link_mutex

    // Online updates (updater.hpp), on their own thread: checked a minute after the start, then
    // every day, or when a client asks; downloaded and installed when asked (or automatically).
    std::mutex update_mutex;
    std::condition_variable update_wake;
    std::optional<pad2link::daemon::Release> update;  // a newer release, under update_mutex
    std::string update_state = "none";  // none, checking, available, downloading, ready, failed
    std::string update_error;
    double update_progress = 0;
    bool update_check_now = false, update_install_now = false;
    std::atomic<bool> auto_update{false};   // the settings, for the update thread
    std::atomic<bool> check_updates{true};
    std::string balloon_version;           // UI thread only: the release already announced
    std::thread update_thread;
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

// The controller as the icon and the audio switch see it, from both sessions: over USB (the
// cable, the USB session's reports) or Bluetooth (the Bluetooth session's bridge).
struct View {
    enum class Link { None, Bluetooth, Usb };
    Link link = Link::None;
    BleSessionStatus::State bluetooth = BleSessionStatus::State::Starting;  // the texts without a link
    bool attached = true;  // the virtual controller is attached (Bluetooth)
    bool headset_stream = false, microphone = false;  // Bluetooth streams
    std::optional<proto::PowerInfo> power;
    std::optional<std::uint16_t> battery_mv;
    // Unknown on purpose while the cable goes in: the USB headset must not become the default
    // before the USB start-up has taken the audio back from Bluetooth (its stream would stay mute).
    std::optional<std::uint8_t> headset_state;
    std::uint64_t address = 0;  // Bluetooth
    double interval_ms = 0, report_hz = 0;  // Bluetooth link
    std::optional<proto::StickCalibration> left_stick, right_stick;
    bool left_stick_user = false, right_stick_user = false;
    std::optional<proto::FirmwareInfo> firmware;
    std::optional<proto::SerialNumber> serial;
};

View current_view() {
    std::lock_guard lock(app.mutex);
    const auto& b = app.status;
    const auto& u = app.usb_status;
    View v;
    v.bluetooth = b.state;
    if (u.ready) {
        v.link = View::Link::Usb;
        v.power = u.power;
        v.battery_mv = u.battery_mv;
        v.headset_state = u.headset_state;
        v.left_stick = u.left_stick;
        v.right_stick = u.right_stick;
        v.left_stick_user = u.left_stick_user;
        v.right_stick_user = u.right_stick_user;
        v.firmware = u.firmware;
        v.serial = u.serial;
    } else if (b.state == BleSessionStatus::State::Connected && (b.usb || u.plugged)) {
        v.link = View::Link::Usb;  // the cable is in, the USB start-up not done yet
        v.power = b.bridge.power;
        v.battery_mv = b.bridge.battery_mv;
    } else if (b.state == BleSessionStatus::State::Connected) {
        v.link = View::Link::Bluetooth;
        v.attached = b.attached;
        v.headset_stream = b.bridge.headset;
        v.microphone = b.bridge.microphone;
        v.power = b.bridge.power;
        v.battery_mv = b.bridge.battery_mv;
        v.headset_state = b.bridge.headset_state;
        v.address = b.address;
        v.interval_ms = b.connection_interval_ms;
        v.report_hz = b.report_hz;
        v.left_stick = b.bridge.left_stick;
        v.right_stick = b.bridge.right_stick;
        v.left_stick_user = b.bridge.left_stick_user;
        v.right_stick_user = b.bridge.right_stick_user;
        v.firmware = b.bridge.firmware;
        v.serial = b.bridge.serial;
    } else if (u.plugged) {
        v.link = View::Link::Usb;  // plugged, its reports not flowing yet
    }
    return v;
}

std::optional<int> battery_percent(const View& v) {
    if (v.power) {
        return proto::battery_percent_from_level(v.power->battery_level);
    }
    if (v.battery_mv) {
        return proto::battery_percent_from_mv(*v.battery_mv);
    }
    return std::nullopt;
}

bool charging(const View& v) { return v.power && v.power->charging; }

// "Pad2Link 1.1.0"
std::wstring product_line() {
    const std::string version = pad2link::kVersion;
    return std::wstring(app.text->app) + L" " + std::wstring(version.begin(), version.end());
}

std::wstring status_text(const View& v) {
    const auto& t = *app.text;
    if (v.link == View::Link::None) {
        switch (v.bluetooth) {
            case BleSessionStatus::State::Starting:
                return t.starting;
            case BleSessionStatus::State::Stopped:
                return t.stopped;
            default:
                return t.scanning;
        }
    }
    std::wstring text = v.link == View::Link::Usb ? t.connected_usb : t.connected;
    if (const auto percent = battery_percent(v)) {
        text += L"\n" + std::wstring(t.battery) + std::to_wstring(*percent) + L" %" + (charging(v) ? t.charging : L"");
    }
    if (v.link == View::Link::Bluetooth && !v.attached) {
        text += L"\n" + std::wstring(t.not_attached);
    }
    if (v.headset_stream) {
        text += L"\n" + std::wstring(t.headset_playing);
    }
    if (v.microphone) {
        text += L"\n" + std::wstring(t.microphone_on);
    }
    return text;
}

void update_tray(bool add) {
    const auto s = current_view();
    const auto percent = battery_percent(s);
    const bool low = s.link != View::Link::None && percent && *percent <= kLowBattery && !charging(s);
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = app.window;
    data.uID = 1;
    data.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_SHOWTIP;
    data.uCallbackMessage = kTrayMessage;
    data.hIcon = s.link == View::Link::None ? load_icon(IDI_TRAY_DISCONNECTED_DARK, IDI_TRAY_DISCONNECTED_LIGHT)
                 : low                       ? load_icon(IDI_TRAY_BATTERY_LOW_DARK, IDI_TRAY_BATTERY_LOW_LIGHT)
                 : s.link == View::Link::Usb ? load_icon(IDI_TRAY_USB_DARK, IDI_TRAY_USB_LIGHT)
                                             : load_icon(IDI_TRAY_BLUETOOTH_DARK, IDI_TRAY_BLUETOOTH_LIGHT);
    wcsncpy_s(data.szTip, (product_line() + L"\n" + status_text(s)).c_str(), _TRUNCATE);

    // Every battery change in the log: the discharge rate, with and without the ready headset
    // output, comes from there.
    if (percent && (*percent != app.logged_battery || charging(s) != app.logged_charging)) {
        app.logged_battery = *percent;
        app.logged_charging = charging(s);
        app.log.write("battery " + std::to_string(*percent) + " %" + (charging(s) ? " (charging)" : "") +
                      (s.link == View::Link::Usb ? ", USB" : ", Bluetooth") +
                      (s.headset_state && proto::headset_connected(*s.headset_state) ? ", headset plugged" : "") +
                      (app.settings.keep_headset_ready ? ", output kept ready" : ""));
    }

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

// Windows' default audio devices follow the controller's jack (option):
//  - headset plugged -> the controller's headphones (and microphone when the headset has one);
//  - no headset -> the user's own devices, even when Windows put the controller back as the
//    default by itself (it does so for the last device chosen when it reappears);
//  - controller gone or the daemon quitting -> the user's own devices.
// The virtual controller's endpoints appear about a second after it connects: retried on each
// status update (every 2 s). The user's devices are remembered across runs (settings).
void remember_audio_devices() {
    if (app.audio.remembered() != app.settings.previous_audio_devices) {
        app.settings.previous_audio_devices = app.audio.remembered();
        save_settings(app.settings_path, app.settings);
    }
}

void follow_jack(const View& s) {
    using pad2link::audio_win::ControllerEndpoints;
    const bool connected = s.link != View::Link::None;
    const bool was_connected = app.audio_connected;
    app.audio_connected = connected;
    if (!connected) {
        if (was_connected && app.audio.switched()) {
            app.audio.leave_controller({});  // gone: Windows fell back on some device, the user's come back
            app.log.write("audio: controller gone, the user's default devices back");
        }
        return;
    }
    const auto endpoints = pad2link::audio_win::find_controller_endpoints();
    if (endpoints.headphones.empty()) {
        return;  // not visible to Windows yet
    }
    if (!s.headset_state) {
        return;  // the jack is not known yet (first report, or the cable just went in)
    }
    const auto state = *s.headset_state;
    const bool plugged = proto::headset_connected(state);
    // Logged when its meaning changes (empty, headphones, headset): the other bits flip during
    // playback.
    const auto meaning = static_cast<std::uint8_t>((plugged ? 1 : 0) | (proto::headset_has_microphone(state) ? 2 : 0));
    if (meaning != app.logged_jack) {
        app.logged_jack = meaning;
        char text[64];
        std::snprintf(text, sizeof(text), "jack state 0x%02X: %s", state,
                      plugged ? (proto::headset_has_microphone(state) ? "headset with microphone" : "headphones") : "empty");
        app.log.write(text);
    }
    // Not too loud for the ears: each time a headset is plugged in (and when the cable or Bluetooth
    // takes over: another Windows device), the controller's headphones at 70 % at most.
    if (plugged && endpoints.headphones != app.capped_headphones) {
        app.capped_headphones = endpoints.headphones;
        if (const auto before = pad2link::audio_win::cap_volume(endpoints.headphones, kHeadsetVolumeCeiling);
            before && *before > kHeadsetVolumeCeiling) {
            char text[96];
            std::snprintf(text, sizeof(text), "audio: headset plugged, its volume lowered from %.0f %% to %.0f %%",
                          static_cast<double>(*before * 100), static_cast<double>(kHeadsetVolumeCeiling * 100));
            app.log.write(text);
        }
    } else if (!plugged) {
        app.capped_headphones.clear();
    }
    if (!app.settings.auto_audio_switch) {
        if (app.audio.switched()) {
            app.audio.leave_controller(endpoints);
            app.log.write("audio: automatic switch turned off, the user's default devices back");
        }
        return;
    }
    // Also when the controller's endpoints changed under the switch: virtual (Bluetooth) <-> real
    // (USB cable).
    if (plugged && (!app.audio.switched() || app.audio.target().headphones != endpoints.headphones)) {
        // Over USB, Windows may already have put these headphones as the default by itself (a new
        // device), with a stream started before the USB start-up took the audio back from
        // Bluetooth, which stays mute: away first, so that the applications open a new stream.
        if (s.link == View::Link::Usb) {
            app.audio.leave_controller(endpoints);
        }
        std::string error;
        const bool microphone = proto::headset_has_microphone(state);
        if (app.audio.switch_to_controller(endpoints, microphone, error)) {
            app.log.write(microphone ? "audio: headset plugged, default devices on the controller (headphones and microphone)"
                                     : "audio: headphones plugged, default output on the controller");
        } else {
            app.log.write("audio: " + error);
        }
    } else if (!plugged) {
        const bool was_switched = app.audio.switched();
        if (app.audio.leave_controller(endpoints) || was_switched) {
            app.log.write(was_switched ? "audio: headset unplugged, the user's default devices back"
                                       : "audio: no headset, the controller was the default: the user's devices back");
        }
        app.audio.observe(endpoints);  // a choice the user makes meanwhile becomes the one to come back to
    }
    remember_audio_devices();
}

// The texts for a language setting ("auto": Windows' display language).
const Strings* strings_for(const std::string& language) {
    if (language == "fr") {
        return &kFrench;
    }
    if (language == "en") {
        return &kEnglish;
    }
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH ? &kFrench : &kEnglish;
}

bool apply_language(const std::string& language) {
    if (!valid_language(language)) {
        return false;
    }
    if (app.settings.language != language) {
        app.settings.language = language;
        save_settings(app.settings_path, app.settings);
        app.text = strings_for(language);
        app.log.write("language: " + language);
        update_tray(false);  // the tooltip in the new language
    }
    return true;
}

// The settings the menu and the clients change. False for an unknown name.
bool apply_setting(std::string_view name, bool on) {
    if (name == "auto_audio_switch") {
        if (app.settings.auto_audio_switch != on) {
            app.settings.auto_audio_switch = on;
            save_settings(app.settings_path, app.settings);
            app.log.write(on ? "automatic audio switch: on" : "automatic audio switch: off");
            PostMessageW(app.window, kStatusMessage, 0, 0);  // apply now (or give the defaults back)
        }
    } else if (name == "keep_headset_ready") {
        if (app.settings.keep_headset_ready != on) {
            app.settings.keep_headset_ready = on;
            save_settings(app.settings_path, app.settings);
            app.session->set_keep_headset_ready(on);
            app.log.write(on ? "keep the headset output ready: on" : "keep the headset output ready: off");
        }
    } else if (name == "auto_update") {
        if (app.settings.auto_update != on) {
            app.settings.auto_update = on;
            app.auto_update = on;
            save_settings(app.settings_path, app.settings);
            app.log.write(on ? "automatic updates: on" : "automatic updates: off");
        }
    } else if (name == "check_updates") {
        if (app.settings.check_updates != on) {
            app.settings.check_updates = on;
            app.check_updates = on;
            save_settings(app.settings_path, app.settings);
            app.log.write(on ? "update checks: on" : "update checks: off (on demand only)");
        }
    } else if (name == "start_with_windows") {
        if (autostart_enabled() != on) {
            set_autostart(on);
            app.log.write(on ? "start with Windows: on" : "start with Windows: off");
        }
    } else {
        return false;
    }
    return true;
}

// Requests from the clients (src/ipc/include/pad2link/ipc/message.hpp lists them), UI thread.
namespace ipc = pad2link::ipc;

ipc::Message settings_reply() {
    return {{"ok", "1"},
            {"auto_audio_switch", app.settings.auto_audio_switch ? "1" : "0"},
            {"keep_headset_ready", app.settings.keep_headset_ready ? "1" : "0"},
            {"start_with_windows", autostart_enabled() ? "1" : "0"},
            {"auto_update", app.settings.auto_update ? "1" : "0"},
            {"check_updates", app.settings.check_updates ? "1" : "0"},
            {"language", app.settings.language},
            {"theme", app.settings.theme},
            {"player", std::to_string(app.settings.player)},
            {"auto_off", std::to_string(app.settings.auto_off_minutes)}};
}

fs::path local_app_data();

fs::path updates_dir() { return local_app_data() / "Pad2Link" / "updates"; }

// The update thread: a check, then waits for the next one (a day), a client's request or the end.
// A newer release becomes "available" (the balloon announces it); installing downloads its setup,
// checks it and runs it with --update, which closes Pad2Link, replaces it and starts it again.
// Automatic: installed only while no controller is connected (the virtual one would vanish).
void update_loop() {
    using namespace std::chrono_literals;
    auto next_check = std::chrono::steady_clock::now() + 1min;
    while (!app.stopping) {
        bool check = false, install = false;
        {
            std::unique_lock lock(app.update_mutex);
            app.update_wake.wait_until(lock, next_check, [] {
                return app.stopping.load() || app.update_check_now || app.update_install_now;
            });
            if (app.stopping) {
                break;
            }
            // The daily check, unless turned off (then looked at again in an hour); asked ones always.
            const bool due = std::chrono::steady_clock::now() >= next_check;
            check = app.update_check_now || (due && app.check_updates);
            if (due && !check) {
                next_check = std::chrono::steady_clock::now() + 1h;
            }
            install = app.update_install_now;
            app.update_check_now = false;
            if (check && app.update_state != "downloading") {
                app.update_state = "checking";
            }
        }
        if (check) {
            next_check = std::chrono::steady_clock::now() + 24h;
            std::string error;
            const auto release = pad2link::daemon::fetch_latest_release(pad2link::kRepositoryUrl, error);
            const bool newer = release && !release->setup_url.empty() &&
                               pad2link::update::is_newer(release->version, pad2link::kVersion);
            {
                std::lock_guard lock(app.update_mutex);
                if (newer) {
                    app.update = release;
                    app.update_state = "available";
                } else {
                    app.update.reset();
                    app.update_state = "none";
                }
                app.update_error = release ? "" : error;
            }
            app.log.write(newer ? "update: " + release->version + " available"
                                : release ? "update: " + release->version + " is the latest, nothing to do"
                                          : error.empty() ? "update: no release published yet"
                                                          : "update: no check (" + error + ")");
            if (newer) {
                PostMessageW(app.window, kUpdateMessage, 0, 0);
                if (app.auto_update) {
                    install = true;
                }
            }
        }
        if (!install) {
            continue;
        }
        if (app.auto_update && !app.update_install_now && current_view().link != View::Link::None) {
            // Automatic, a controller in use: again in a minute.
            next_check = std::min(next_check, std::chrono::steady_clock::now() + 1min);
            std::lock_guard lock(app.update_mutex);
            app.update_check_now = false;
            continue;
        }
        std::optional<pad2link::daemon::Release> release;
        {
            std::lock_guard lock(app.update_mutex);
            app.update_install_now = false;
            release = app.update;
            if (release) {
                app.update_state = "downloading";
                app.update_progress = 0;
            }
        }
        if (!release) {
            continue;
        }
        const fs::path setup = updates_dir() / ("pad2link-setup-" + release->version + ".exe");
        std::string error;
        app.log.write("update: downloading " + release->version);
        const bool ok = pad2link::daemon::download_setup(*release, setup, [](double fraction) {
            std::lock_guard lock(app.update_mutex);
            app.update_progress = fraction;
        }, error);
        {
            std::lock_guard lock(app.update_mutex);
            app.update_state = ok ? "ready" : "failed";
            app.update_error = ok ? "" : error;
        }
        if (!ok) {
            app.log.write("update: " + error);
            continue;
        }
        app.log.write("update: installing " + release->version + " (Pad2Link closes and starts again)");
        ShellExecuteW(nullptr, L"open", setup.c_str(), L"--update", nullptr, SW_SHOWNORMAL);
    }
}

// The update's state for the clients (status).
void add_update(ipc::Message& m) {
    std::lock_guard lock(app.update_mutex);
    m.emplace_back("update", app.update_state);
    if (app.update) {
        m.emplace_back("update_version", app.update->version);
        m.emplace_back("update_notes", app.update->notes);
        m.emplace_back("update_page", app.update->page);
        m.emplace_back("update_size", std::to_string(app.update->setup_size));
        m.emplace_back("update_dismissed", app.settings.dismissed_update == app.update->version ? "1" : "0");
    }
    if (app.update_state == "downloading") {
        m.emplace_back("update_progress", std::to_string(static_cast<int>(app.update_progress * 100)));
    }
    if (!app.update_error.empty()) {
        m.emplace_back("update_error", app.update_error);
    }
}

// The balloon for a newer release, once per version (not for one put off with "Later").
void announce_update() {
    std::string version;
    {
        std::lock_guard lock(app.update_mutex);
        if (!app.update || app.update->version == app.balloon_version || app.update->version == app.settings.dismissed_update) {
            return;
        }
        version = app.update->version;
    }
    app.balloon_version = version;
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = app.window;
    data.uID = 1;
    data.uFlags = NIF_INFO;
    data.dwInfoFlags = NIIF_INFO;
    wcsncpy_s(data.szInfoTitle, app.text->update_title, _TRUNCATE);
    const std::wstring wide(version.begin(), version.end());
    wcsncpy_s(data.szInfo, (std::wstring(app.text->update_text) + wide + app.text->update_text_end).c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

// The connected controller's fast link: active (7.5 ms), restart (written by this run, Windows reads
// it when it starts), outdated (a pairing changed the key since it was written), removed (by this
// run), available; empty without a controller paired with this PC over Bluetooth.
std::string fast_link_state(const BleSessionStatus& b) {
    if (b.state != BleSessionStatus::State::Connected || b.usb || b.host != BleSessionStatus::Host::ThisPc) {
        return "";
    }
    const auto link = app.session->fast_link();
    if (!link) {
        return "";
    }
    if (app.fast_link_busy) {
        return "working";
    }
    const bool written = pad2link::session_win::fast_link_written(link->adapter, link->device);
    const bool fast = b.connection_interval_ms > 0 && b.connection_interval_ms < 9.0;
    if (!written) {
        return app.fast_link_removed_now ? "removed" : "available";
    }
    // Windows holds another key: the controller was paired again since (the mark carries the written
    // key's fingerprint; entries written by hand have none, then only a pairing seen here tells).
    const auto mark = pad2link::session_win::fast_link_mark(link->device);
    const bool other_key = mark && *mark > 1 && *mark != pad2link::session_win::key_fingerprint(link->key);
    if (!app.fast_link_written_now && (other_key || b.repaired)) {
        return "outdated";
    }
    // Fast with the same key as before: active (a rewrite of the same entries changes nothing).
    // Windows holding the pairing but not at 7.5 ms yet: it gets there once the GATT services are
    // set up (the first connection after it created the device). Otherwise Windows takes the
    // entries when it starts.
    if (fast && !b.repaired) {
        return "active";
    }
    return b.windows_paired && !b.repaired && !app.fast_link_written_now ? "applying" : "restart";
}

// Writes (apply) or removes the fast link through the administrator helper, on its own thread:
// Windows' elevation prompt waits for the user. The request (with the key) goes through a file
// in the user's own folder, which the helper deletes once read.
std::string start_fast_link(bool apply) {
    const auto link = app.session->fast_link();
    if (!link) {
        return "no controller paired with this PC is connected";
    }
    wchar_t self[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const fs::path folder = fs::path(self).parent_path();
    fs::path helper;
    for (const auto& candidate :
         {folder / L"pad2link-fastlink.exe", folder.parent_path() / L"fastlink" / L"pad2link-fastlink.exe"}) {
        std::error_code ec;
        if (fs::exists(candidate, ec)) {
            helper = candidate;
            break;
        }
    }
    if (helper.empty()) {
        return "pad2link-fastlink.exe not found next to the daemon";
    }
    if (app.fast_link_busy.exchange(true)) {
        return "already running";
    }
    const fs::path request = local_app_data() / "Pad2Link" / "fast-link.request";
    {
        std::ofstream out(request, std::ios::binary | std::ios::trunc);
        out << pad2link::session_win::encode_fast_link(*link);
    }
    app.log.write(apply ? "fast link: writing, Windows asks for administrator rights"
                        : "fast link: removing, Windows asks for administrator rights");
    std::thread([helper, request, apply] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        const std::wstring parameters = std::wstring(apply ? L"apply \"" : L"remove \"") + request.wstring() + L"\"";
        SHELLEXECUTEINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_NOCLOSEPROCESS;
        info.lpVerb = L"runas";
        info.lpFile = helper.c_str();
        info.lpParameters = parameters.c_str();
        info.nShow = SW_HIDE;
        std::string result;
        if (!ShellExecuteExW(&info) || info.hProcess == nullptr) {
            result = GetLastError() == ERROR_CANCELLED ? "cancelled" : "error: the helper did not start";
        } else {
            WaitForSingleObject(info.hProcess, 120000);
            CloseHandle(info.hProcess);
            const fs::path answer = fs::path(request).concat(L".result");
            std::ifstream in(answer, std::ios::binary);
            std::getline(in, result);
            in.close();
            std::error_code ec;
            fs::remove(answer, ec);
            if (result.empty()) {
                result = "error: no answer from the helper";
            }
        }
        std::error_code ec;
        fs::remove(request, ec);  // a cancelled prompt leaves it
        if (result == "written") {
            app.fast_link_written_now = true;
            app.fast_link_removed_now = false;
        } else if (result == "removed") {  // Windows forgot the pairing at once
            app.fast_link_removed_now = false;
            app.fast_link_written_now = false;
        } else if (result == "removed, restart") {  // Windows keeps it until it restarts
            app.fast_link_removed_now = true;
            app.fast_link_written_now = false;
        }
        {
            std::lock_guard lock(app.fast_link_mutex);
            app.fast_link_result = result;
        }
        app.log.write("fast link: " + result + (result == "written" ? ", restart Windows to apply" : ""));
        app.fast_link_busy = false;
        PostMessageW(app.window, kStatusMessage, 0, 0);
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
    }).detach();
    return "";
}

// A pairing asked from the window and the connected controller's host (Bluetooth session).
void add_pairing(ipc::Message& m) {
    BleSessionStatus b;
    {
        std::lock_guard lock(app.mutex);
        b = app.status;
    }
    using Pairing = BleSessionStatus::Pairing;
    m.emplace_back("pairing", b.pairing == Pairing::Waiting  ? "waiting"
                              : b.pairing == Pairing::Done    ? "done"
                              : b.pairing == Pairing::Failed  ? "failed"
                              : b.pairing == Pairing::Expired ? "expired"
                                                              : "idle");
    using Host = BleSessionStatus::Host;
    if (b.state == BleSessionStatus::State::Connected && b.host != Host::Unknown) {
        m.emplace_back("host", b.host == Host::ThisPc ? "this_pc" : b.host == Host::Other ? "other" : "none");
    }
    if (const auto state = fast_link_state(b); !state.empty()) {
        m.emplace_back("fast_link", state);
    }
    std::lock_guard lock(app.fast_link_mutex);
    if (!app.fast_link_result.empty()) {
        m.emplace_back("fast_link_result", app.fast_link_result);
    }
}

ipc::Message status_reply() {
    const auto v = current_view();
    ipc::Message m = {{"ok", "1"}, {"version", pad2link::kVersion}};
    const auto flag = [&m](const char* key, bool on) { m.emplace_back(key, on ? "1" : "0"); };
    add_pairing(m);
    add_update(m);
    switch (v.link) {
        case View::Link::None:
            m.emplace_back("link", "none");
            m.emplace_back("state", v.bluetooth == BleSessionStatus::State::Starting  ? "starting"
                                    : v.bluetooth == BleSessionStatus::State::Stopped ? "stopped"
                                                                                      : "scanning");
            return m;
        case View::Link::Bluetooth:
            m.emplace_back("link", "bluetooth");
            break;
        case View::Link::Usb:
            m.emplace_back("link", "usb");
            break;
    }
    if (const auto percent = battery_percent(v)) {
        m.emplace_back("battery", std::to_string(*percent));
        flag("charging", charging(v));
    }
    if (v.headset_state) {
        m.emplace_back("jack", !proto::headset_connected(*v.headset_state)       ? "none"
                               : proto::headset_has_microphone(*v.headset_state) ? "headset"
                                                                                 : "headphones");
    }
    flag("audio_switched", app.audio.switched());
    // The controller's identity: firmware, audio DSP, Bluetooth patch, type, serial number.
    const auto version = [](const proto::Version& ver) {
        return std::to_string(ver.major) + "." + std::to_string(ver.minor) + "." + std::to_string(ver.micro);
    };
    if (v.firmware) {
        m.emplace_back("firmware", version(v.firmware->firmware));
        m.emplace_back("bt_patch", version(v.firmware->bluetooth_patch));
        m.emplace_back("controller_type", std::to_string(v.firmware->controller_type));
        if (v.firmware->dsp) {
            m.emplace_back("dsp", version(*v.firmware->dsp));
        }
    }
    if (v.serial && (*v.serial)[0] != '\0') {
        m.emplace_back("serial", v.serial->data());
    }
    if (v.left_stick) {
        m.emplace_back("stick_l_source", v.left_stick_user ? "user" : "factory");
    }
    if (v.right_stick) {
        m.emplace_back("stick_r_source", v.right_stick_user ? "user" : "factory");
    }
    // The sticks' calibration: x neutral, max, min, then y (ranges relative to neutral).
    for (const auto& [key, stick] : {std::pair{"stick_l", v.left_stick}, std::pair{"stick_r", v.right_stick}}) {
        if (stick) {
            char text[64];
            std::snprintf(text, sizeof(text), "%u,%u,%u,%u,%u,%u", stick->x.neutral, stick->x.max, stick->x.min,
                          stick->y.neutral, stick->y.max, stick->y.min);
            m.emplace_back(key, text);
        }
    }
    if (v.link == View::Link::Bluetooth) {
        m.emplace_back("address", pad2link::session_win::format_address(v.address));
        flag("attached", v.attached);
        flag("headset_stream", v.headset_stream);
        flag("microphone", v.microphone);
        char number[32];
        std::snprintf(number, sizeof(number), "%.2f", v.interval_ms);
        m.emplace_back("connection_interval_ms", number);
        std::snprintf(number, sizeof(number), "%.0f", v.report_hz);
        m.emplace_back("report_hz", number);
    }
    return m;
}

// Input states for the clients that watch (the UI's test page): one every 8 ms at most, the
// latest wins. On the transport threads (Bluetooth bridge, USB HID reader).
std::atomic<long long> last_input_ms{0};

// The controller's last use, for the automatic power-off: a button, a stick moved noticeably (on
// the session thread), or the headset or microphone used by Windows (from the status).
struct Activity {
    std::mutex mutex;
    pad2link::transport::Clock::time_point last = pad2link::transport::Clock::now();
    std::uint32_t buttons = 0;
    std::array<int, 4> sticks{};  // 12-bit positions at the last use
} activity;

constexpr int kStickMove = 120;  // of 4096: a hand on the stick, not its noise

void note_input(const pad2link::transport::InputReport& report) {
    const auto state = proto::parse_usb_report(report.bytes);
    if (!state) {
        return;
    }
    const std::array<int, 4> sticks = {state->left.x, state->left.y, state->right.x, state->right.y};
    std::lock_guard lock(activity.mutex);
    bool used = state->buttons != activity.buttons;
    for (std::size_t i = 0; i < sticks.size(); ++i) {
        used = used || std::abs(sticks[i] - activity.sticks[i]) > kStickMove;
    }
    if (used) {
        activity.last = report.received;
        activity.buttons = state->buttons;
        activity.sticks = sticks;
    }
}

void note_use() {
    std::lock_guard lock(activity.mutex);
    activity.last = pad2link::transport::Clock::now();
}

// The automatic power-off (Bluetooth): 06/02 once the controller was not used for the chosen time.
// Each status (about every 2 s while connected), on the UI thread.
void check_auto_off() {
    const View v = current_view();
    static bool was_connected = false;
    const bool connected = v.link == View::Link::Bluetooth;
    if (connected && !was_connected) {
        note_use();  // a connection is a use: counted from now
    }
    was_connected = connected;
    if (!connected || app.settings.auto_off_minutes <= 0) {
        return;
    }
    BleSessionStatus status;
    {
        std::lock_guard lock(app.mutex);
        status = app.status;
    }
    if (status.audio_in_use) {
        note_use();
        return;
    }
    pad2link::transport::Clock::time_point last;
    {
        std::lock_guard lock(activity.mutex);
        last = activity.last;
    }
    if (pad2link::transport::Clock::now() - last >= std::chrono::minutes(app.settings.auto_off_minutes)) {
        if (app.session->power_off()) {
            app.log.write("automatic power-off: not used for " + std::to_string(app.settings.auto_off_minutes) + " min");
        }
        note_use();  // not again before the next period
    }
}

// The controller's report rate and the jitter of its intervals, over one-second windows.
struct InputRate {
    std::mutex mutex;
    pad2link::transport::Clock::time_point window{}, last{};
    int count = 0;
    double sum = 0, sum2 = 0;  // intervals, ms
    double hz = 0, jitter_ms = 0;
} input_rate;

void count_input(pad2link::transport::Clock::time_point received) {
    auto& r = input_rate;
    std::lock_guard lock(r.mutex);
    if (r.last.time_since_epoch().count() != 0) {
        const double dt = std::chrono::duration<double, std::milli>(received - r.last).count();
        if (dt < 1000) {  // not across a reconnection
            r.sum += dt;
            r.sum2 += dt * dt;
            ++r.count;
        }
    }
    r.last = received;
    if (r.window.time_since_epoch().count() == 0) {
        r.window = received;
    }
    const double elapsed = std::chrono::duration<double>(received - r.window).count();
    if (elapsed >= 1.0) {
        r.hz = r.count / elapsed;
        const double mean = r.count != 0 ? r.sum / r.count : 0;
        r.jitter_ms = r.count != 0 ? std::sqrt(std::max(0.0, r.sum2 / r.count - mean * mean)) : 0;
        r.window = received;
        r.count = 0;
        r.sum = r.sum2 = 0;
    }
}

// The newest motion: report 0x05 (Steam's choice, or listened to besides 0x09 over Bluetooth
// for the test page) or report 0x09's quaternion over USB. On the transport threads.
struct MotionState {
    std::mutex mutex;
    proto::QuaternionMotion quaternion;
    proto::Motion latest;
    pad2link::transport::Clock::time_point at{};
} motion_state;

void update_motion(const proto::InputState& state, pad2link::transport::Clock::time_point received) {
    std::lock_guard lock(motion_state.mutex);
    const auto motion = state.imu ? std::optional(proto::motion_from_imu(*state.imu)) : motion_state.quaternion.feed(state);
    if (motion) {
        motion_state.latest = *motion;
        motion_state.at = received;
    }
}

// Report 0x05 listened to besides report 0x09 (Bluetooth, the test page).
void receive_imu(const pad2link::transport::InputReport& report) {
    if (const auto state = proto::parse_usb_report(report.bytes)) {
        update_motion(*state, report.received);
    }
}

void publish_input(const char* link, const pad2link::transport::InputReport& report) {
    if (report.headset || !app.ipc.has_watchers()) {
        return;
    }
    count_input(report.received);
    const auto state = proto::parse_usb_report(report.bytes);
    if (!state) {
        return;
    }
    update_motion(*state, report.received);
    const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(report.received.time_since_epoch()).count();
    auto last = last_input_ms.load();
    if (ms - last < 8 || !last_input_ms.compare_exchange_strong(last, ms)) {
        return;
    }
    char id[4], buttons[12], hz[16], jitter[16];
    std::snprintf(id, sizeof(id), "%02X", state->report_id);
    std::snprintf(buttons, sizeof(buttons), "%06X", state->buttons);
    {
        std::lock_guard lock(input_rate.mutex);
        std::snprintf(hz, sizeof(hz), "%.0f", input_rate.hz);
        std::snprintf(jitter, sizeof(jitter), "%.2f", input_rate.jitter_ms);
    }
    pad2link::ipc::Message event{{"event", "input"},
                                 {"link", link},
                                 {"report", id},
                                 {"buttons", buttons},
                                 {"lx", std::to_string(state->left.x)},
                                 {"ly", std::to_string(state->left.y)},
                                 {"rx", std::to_string(state->right.x)},
                                 {"ry", std::to_string(state->right.y)},
                                 {"hz", hz},
                                 {"jitter_ms", jitter},
                                 {"t", std::to_string(ms)}};
    {
        std::lock_guard lock(motion_state.mutex);
        if (report.received - motion_state.at < std::chrono::milliseconds(250)) {
            const auto& m = motion_state.latest;
            char gyro[64], accel[64];
            std::snprintf(gyro, sizeof(gyro), "%.1f,%.1f,%.1f", static_cast<double>(m.gyro_dps[0]),
                          static_cast<double>(m.gyro_dps[1]), static_cast<double>(m.gyro_dps[2]));
            std::snprintf(accel, sizeof(accel), "%.3f,%.3f,%.3f", static_cast<double>(m.accel_g[0]),
                          static_cast<double>(m.accel_g[1]), static_cast<double>(m.accel_g[2]));
            event.emplace_back("gyro", gyro);
            event.emplace_back("accel", accel);
        }
    }
    app.ipc.publish(event);
}

// Over Bluetooth, report 0x05 is listened to while the test page holds its lease (UI thread).
void apply_motion_lease() {
    const bool wanted = std::chrono::steady_clock::now() < app.motion_until;
    if (wanted != app.motion_on && app.session) {
        app.motion_on = wanted;
        app.session->set_imu(wanted);
    }
}

// For the Diagnostic page and bug reports: the link, the virtual controller and usbip-win2, the
// input path's latency, the commands relayed for Steam, the microphone, the reports' rate.
ipc::Message diagnostic_reply() {
    BleSessionStatus b;
    UsbSessionStatus u;
    {
        std::lock_guard lock(app.mutex);
        b = app.status;
        u = app.usb_status;
    }
    const auto v = current_view();
    ipc::Message m = {{"ok", "1"}, {"version", pad2link::kVersion}};
    const auto add = [&m](const char* key, const std::string& value) { m.emplace_back(key, value); };
    const auto number = [&m](const char* key, double value, int decimals) {
        char text[32];
        std::snprintf(text, sizeof(text), "%.*f", decimals, value);
        m.emplace_back(key, text);
    };
    const auto report = [](std::uint8_t id) {
        char text[8];
        std::snprintf(text, sizeof(text), "%02X", id);
        return std::string(text);
    };
    add("link", v.link == View::Link::Usb ? "usb" : v.link == View::Link::Bluetooth ? "bluetooth" : "none");
    const auto usbip = pad2link::session_win::usbip_win2_version();
    add("usbip", usbip.empty() ? "missing" : usbip);
    add("steam", pad2link::session_win::steam_running() ? "1" : "0");
    {
        std::lock_guard lock(input_rate.mutex);
        if (input_rate.hz > 0) {
            number("input_hz", input_rate.hz, 0);
            number("jitter_ms", input_rate.jitter_ms, 2);
        }
    }
    if (v.link == View::Link::Usb) {
        add("report", report(u.report_id));
        return m;
    }
    if (v.link != View::Link::Bluetooth) {
        return m;
    }
    number("interval_ms", b.connection_interval_ms, 2);
    add("attached", b.attached ? "1" : "0");
    add("report", report(b.bridge.report_id));
    add("vertical_axes", b.bridge.vertical_axes_corrected ? "1" : "0");
    if (b.latency.samples > 0) {
        number("latency_median_ms", b.latency.median_ms, 2);
        number("latency_p99_ms", b.latency.p99_ms, 2);
        number("latency_max_ms", b.latency.max_ms, 2);
    }
    add("commands_forwarded", std::to_string(b.bridge.commands_forwarded));
    add("commands_cached", std::to_string(b.bridge.commands_cached));
    add("commands_local", std::to_string(b.bridge.commands_local));
    add("commands_blocked", std::to_string(b.bridge.commands_blocked));
    add("commands_unanswered", std::to_string(b.bridge.commands_unanswered));
    add("headset_stream", b.bridge.headset ? "1" : "0");
    add("microphone", b.bridge.microphone ? "1" : "0");
    add("microphone_packets", std::to_string(b.bridge.microphone_packets));
    add("microphone_orphans", std::to_string(b.bridge.microphone_orphans));
    add("imu_listener", app.motion_on ? "1" : "0");
    return m;
}

ipc::Message answer(const ipc::Message& request) {
    const auto command = ipc::get(request, "command").value_or("");
    if (command == "watch") {
        return {{"ok", "1"}};  // the pipe pushes publish_input() to this client from now on
    }
    if (command == "motion") {
        app.motion_until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        apply_motion_lease();
        return {{"ok", "1"}};
    }
    apply_motion_lease();  // the window asks for its status every second: ends a lapsed lease
    if (command == "diagnostic") {
        return diagnostic_reply();
    }
    if (command == "identify") {
        const auto v = current_view();
        const bool ok = v.link == View::Link::Usb       ? app.usb_session->identify()
                        : v.link == View::Link::Bluetooth ? app.session->identify()
                                                          : false;
        return ok ? ipc::Message{{"ok", "1"}} : ipc::Message{{"ok", "0"}, {"error", "no controller connected"}};
    }
    if (command == "rumble_test") {
        const auto v = current_view();
        const bool ok = v.link == View::Link::Usb       ? app.usb_session->test_rumble()
                        : v.link == View::Link::Bluetooth ? app.session->test_rumble()
                                                          : false;
        return ok ? ipc::Message{{"ok", "1"}} : ipc::Message{{"ok", "0"}, {"error", "no controller connected"}};
    }
    if (command == "power_off") {
        if (current_view().link != View::Link::Bluetooth) {  // over the cable it stays on, powered
            return {{"ok", "0"}, {"error", "only over Bluetooth"}};
        }
        app.log.write("power off asked by a client");
        return app.session->power_off() ? ipc::Message{{"ok", "1"}} : ipc::Message{{"ok", "0"}, {"error", "no controller connected"}};
    }
    if (command == "pair") {
        if (current_view().link == View::Link::Usb) {
            return {{"ok", "0"}, {"error", "unplug the cable to pair over Bluetooth"}};
        }
        // force=1 (diagnostics only): pairs a controller even when this PC already is its host,
        // which gives it a new key.
        app.session->request_pairing(ipc::get(request, "force") == "1");
        return {{"ok", "1"}};
    }
    if (command == "fast_link" || command == "fast_link_off") {
        const auto error = start_fast_link(command == "fast_link");
        return error.empty() ? ipc::Message{{"ok", "1"}} : ipc::Message{{"ok", "0"}, {"error", error}};
    }
    if (command == "update_check" || command == "update_install") {
        {
            std::lock_guard lock(app.update_mutex);
            (command == "update_check" ? app.update_check_now : app.update_install_now) = true;
        }
        app.update_wake.notify_all();
        return {{"ok", "1"}};
    }
    if (command == "update_dismiss") {  // "Later": not offered again until a newer release
        std::lock_guard lock(app.update_mutex);
        if (app.update) {
            app.settings.dismissed_update = app.update->version;
            save_settings(app.settings_path, app.settings);
        }
        return {{"ok", "1"}};
    }
    if (command == "pair_cancel") {
        app.session->cancel_pairing();
        return {{"ok", "1"}};
    }
    if (command == "status") {
        return status_reply();
    }
    if (command == "settings") {
        return settings_reply();
    }
    if (command == "set") {
        const auto name = ipc::get(request, "name").value_or("");
        const auto value = ipc::get(request, "value").value_or("");
        if (name == "language") {
            return apply_language(value) ? settings_reply() : ipc::Message{{"ok", "0"}, {"error", "language must be auto, fr or en"}};
        }
        if (name == "player") {
            const int player = value.size() == 1 && value[0] >= '1' && value[0] <= '8' ? value[0] - '0' : 0;
            if (player == 0) {
                return {{"ok", "0"}, {"error", "player must be 1 to 8"}};
            }
            if (app.settings.player != player) {
                app.settings.player = player;
                save_settings(app.settings_path, app.settings);
                app.session->set_player(player);
                app.usb_session->set_player(player);
                app.log.write("player number: " + value);
            }
            return settings_reply();
        }
        if (name == "auto_off") {
            char* end = nullptr;
            const long minutes = std::strtol(value.c_str(), &end, 10);
            if (value.empty() || *end != '\0' || !valid_auto_off(static_cast<int>(minutes))) {
                return {{"ok", "0"}, {"error", "auto_off must be 0, 5, 10, 15, 30 or 60 (minutes)"}};
            }
            if (app.settings.auto_off_minutes != minutes) {
                app.settings.auto_off_minutes = static_cast<int>(minutes);
                save_settings(app.settings_path, app.settings);
                app.log.write(minutes == 0 ? "automatic power-off: never" : "automatic power-off: after " + value + " min");
            }
            return settings_reply();
        }
        if (name == "theme") {
            if (!valid_theme(value)) {
                return {{"ok", "0"}, {"error", "theme must be auto, dark or light"}};
            }
            if (app.settings.theme != value) {
                app.settings.theme = value;
                save_settings(app.settings_path, app.settings);
                app.log.write("theme: " + value);
            }
            return settings_reply();
        }
        if (value != "0" && value != "1") {
            return {{"ok", "0"}, {"error", "value must be 0 or 1"}};
        }
        if (!apply_setting(name, value == "1")) {
            return {{"ok", "0"}, {"error", "unknown setting: " + name}};
        }
        return settings_reply();
    }
    return {{"ok", "0"}, {"error", "unknown command: " + command}};
}

struct IpcExchange {
    const ipc::Message* request;
    ipc::Message reply;
};

// On the pipe's thread: the request goes to the UI thread, which owns the settings.
ipc::Message on_ipc_request(const ipc::Message& request) {
    IpcExchange exchange{&request, {}};
    DWORD_PTR result = 0;
    if (SendMessageTimeoutW(app.window, kIpcMessage, 0, reinterpret_cast<LPARAM>(&exchange), SMTO_BLOCK, 1000, &result) == 0) {
        return {{"ok", "0"}, {"error", "the daemon is busy or quitting"}};
    }
    return exchange.reply;
}

// The window (pad2link-ui): brought to the front when it is open, started otherwise, from this
// program's folder (installed) or the build tree's apps/ui (development).
void open_window() {
    if (HWND existing = FindWindowW(L"Pad2Link.Window", nullptr)) {
        ShowWindow(existing, IsIconic(existing) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(existing);
        return;
    }
    wchar_t self[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const fs::path folder = fs::path(self).parent_path();
    for (const auto& candidate : {folder / L"pad2link-ui.exe", folder.parent_path() / L"ui" / L"pad2link-ui.exe"}) {
        std::error_code ec;
        if (fs::exists(candidate, ec)) {
            AllowSetForegroundWindow(ASFW_ANY);  // the window comes to the front, as asked
            const auto result = reinterpret_cast<INT_PTR>(
                ShellExecuteW(nullptr, L"open", candidate.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
            app.log.write(result > 32 ? "window opened" : "window: pad2link-ui did not start");
            return;
        }
    }
    app.log.write("window: pad2link-ui.exe not found next to the daemon");
}

void show_menu(int x, int y) {
    const auto s = current_view();
    HMENU menu = CreatePopupMenu();
    auto first_line = status_text(s);
    first_line = first_line.substr(0, first_line.find(L'\n'));
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, product_line().c_str());
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, first_line.c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuOpen, app.text->menu_open);
    SetMenuDefaultItem(menu, kMenuOpen, FALSE);  // in bold: what a left click does
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (app.settings.auto_audio_switch ? MF_CHECKED : MF_UNCHECKED), kMenuAudioSwitch,
                app.text->menu_audio_switch);
    AppendMenuW(menu, MF_STRING | (app.settings.keep_headset_ready ? MF_CHECKED : MF_UNCHECKED), kMenuHeadsetReady,
                app.text->menu_headset_ready);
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
    app.update_wake.notify_all();
    if (app.update_thread.joinable()) {
        app.update_thread.join();
    }
    if (app.session_thread.joinable()) {
        app.session_thread.join();
    }
    if (app.usb_thread.joinable()) {
        app.usb_thread.join();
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
                case WM_CONTEXTMENU:  // right click: the menu
                    show_menu(GET_X_LPARAM(wparam), GET_Y_LPARAM(wparam));
                    break;
                case NIN_BALLOONUSERCLICK:  // the update's balloon
                case NIN_SELECT:  // left click (or Enter): the window
                case NIN_KEYSELECT:
                    open_window();
                    break;
                default:
                    break;
            }
            return 0;
        case kUpdateMessage:
            announce_update();
            return 0;
        case kIpcMessage: {
            auto* exchange = reinterpret_cast<IpcExchange*>(lparam);
            exchange->reply = answer(*exchange->request);
            return 0;
        }
        case kStatusMessage:
        case kAudioMessage: {
            if (message == kStatusMessage) {
                apply_motion_lease();  // ends it within 2 s once the test page is gone
                check_auto_off();
                update_tray(false);
            } else {
                app.audio_event_pending = false;
            }
            follow_jack(current_view());
            return 0;
        }
        case WM_SETTINGCHANGE:
            if (lparam && std::wstring(reinterpret_cast<const wchar_t*>(lparam)) == L"ImmersiveColorSet") {
                update_tray(false);  // the taskbar went light or dark
            }
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wparam)) {
                case kMenuAutostart:
                    apply_setting("start_with_windows", !autostart_enabled());
                    break;
                case kMenuAudioSwitch:
                    apply_setting("auto_audio_switch", !app.settings.auto_audio_switch);
                    break;
                case kMenuHeadsetReady:
                    apply_setting("keep_headset_ready", !app.settings.keep_headset_ready);
                    break;
                case kMenuLogs:
                    ShellExecuteW(nullptr, L"open", app.log_directory.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    break;
                case kMenuOpen:
                    open_window();
                    break;
                case kMenuQuit:
                    DestroyWindow(window);
                    break;
                default:
                    break;
            }
            return 0;
        case WM_POWERBROADCAST:
            // Sleep drops the Bluetooth link and the USB devices; the sessions see it (no report
            // for 1 s, the cable gone) and reconnect after the resume. Logged for diagnostics.
            if (wparam == PBT_APMSUSPEND) {
                app.log.write("Windows going to sleep");
            } else if (wparam == PBT_APMRESUMEAUTOMATIC) {
                app.log.write("Windows resumed");
                PostMessageW(window, kStatusMessage, 0, 0);
            }
            return TRUE;
        case WM_ENDSESSION:
            if (wparam) {  // logging off or shutting down: release the controller cleanly
                app.log.write("Windows session ending");
                app.ipc.stop();
                stop_session();
            }
            return 0;
        case WM_DESTROY: {
            if (app.audio.switched()) {  // quitting: the user's devices back
                app.audio.leave_controller(pad2link::audio_win::find_controller_endpoints());
                remember_audio_devices();
            }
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
    pad2link::crash_win::install_crash_dumps(L"pad2link-daemon");
    app.instance = instance;
    app.text = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH ? &kFrench : &kEnglish;

    // Single instance: the daemon owns the controller and the virtual device. The mutex lives as
    // long as the process.
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\Pad2Link.Daemon");
    if (single == nullptr || GetLastError() == ERROR_ALREADY_EXISTS) {
        // Started again (the Start menu's shortcut): the window, as the icon's click would.
        open_window();
        return 0;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // the UI thread: audio devices, shell
    app.log_directory = local_app_data() / "Pad2Link" / "logs";
    app.log.open(app.log_directory);
    app.log.write(std::string("Pad2Link daemon ") + pad2link::kVersion + " started");
    app.log.write(fix_directinput_name() ? "DirectInput name: Nintendo Switch 2 Pro Controller"
                                         : "DirectInput name: could not be written");
    app.settings_path = settings_file();
    app.settings = load_settings(app.settings_path);
    app.text = strings_for(app.settings.language);
    app.audio.set_remembered(app.settings.previous_audio_devices);
    // Before any controller connects, the defaults are the user's own (a controller plugged over
    // USB is left out by its adapter name).
    app.audio.observe(pad2link::audio_win::find_controller_endpoints());
    remember_audio_devices();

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
    // Audio device events: Windows makes the controller the default by itself when it reappears;
    // put right at once rather than at the next status update.
    pad2link::audio_win::AudioDeviceWatcher audio_events([] {
        if (!app.audio_event_pending.exchange(true)) {
            PostMessageW(app.window, kAudioMessage, 0, 0);
        }
    });

    pad2link::session_win::BleSessionOptions options;  // scan until found, reconnect, fast link if bonded
    options.keep_headset_ready = app.settings.keep_headset_ready;
    options.player = app.settings.player;
    app.session = std::make_unique<BleSession>(options);
    app.session->on_log([](const std::string& line) { app.log.write(line); });
    app.session->on_input([](const pad2link::transport::InputReport& r) {
        if (!r.headset) {
            note_input(r);
        }
        publish_input("bluetooth", r);
    });
    app.session->on_imu(receive_imu);
    app.session->on_status([](const BleSessionStatus& s) {
        {
            std::lock_guard lock(app.mutex);
            app.status = s;
        }
        PostMessageW(app.window, kStatusMessage, 0, 0);
    });
    app.session_thread = std::thread([] {
        if (!app.session->run([] { return app.stopping.load(); })) {
            app.log.write("session ended: " + app.session->last_error());
        }
    });
    // The controller plugged over USB: start-up (it leaves Bluetooth), battery, jack, report 0x09
    // after Steam.
    app.usb_session = std::make_unique<UsbSession>();
    app.usb_session->set_player(app.settings.player);
    app.usb_session->on_log([](const std::string& line) { app.log.write(line); });
    app.usb_session->on_input([](const pad2link::transport::InputReport& r) { publish_input("usb", r); });
    app.usb_session->on_status([](const UsbSessionStatus& s) {
        {
            std::lock_guard lock(app.mutex);
            app.usb_status = s;
        }
        PostMessageW(app.window, kStatusMessage, 0, 0);
    });
    app.usb_thread = std::thread([] { app.usb_session->run([] { return app.stopping.load(); }); });
    // Online updates, when the project's repository is set (an older downloaded setup goes first).
    {
        std::error_code ec;
        fs::remove_all(updates_dir(), ec);
    }
    app.auto_update = app.settings.auto_update;
    app.check_updates = app.settings.check_updates;
    if (pad2link::kRepositoryUrl[0] != '\0') {
        app.update_thread = std::thread(update_loop);
    }

    std::string ipc_error;
    if (app.ipc.start(on_ipc_request, ipc_error)) {
        std::string name;  // ASCII
        for (const wchar_t c : pad2link::ipc::current_pipe_name()) {
            name += static_cast<char>(c);
        }
        app.log.write("clients: listening on " + name);
    } else {
        app.log.write("clients: no pipe: " + ipc_error);
    }

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    app.ipc.stop();  // the window is gone: pending requests fail at once
    stop_session();
    app.log.write("Pad2Link daemon stopped");
    ReleaseMutex(single);
    CloseHandle(single);
    return 0;
}
