// The UI's view of the daemon: the input states it pushes (command=watch) and its status, asked
// once a second on a background thread, so that the window never waits for the pipe.
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "pad2link/ipc/pipe_win.hpp"
#include "pad2link/protocol/calibration.hpp"

namespace pad2link::ui {

struct InputSnapshot {
    bool fresh = false;  // a state arrived in the last second
    std::string link;    // "bluetooth" or "usb"
    std::uint32_t buttons = 0;
    std::uint16_t lx = 2048, ly = 2048, rx = 2048, ry = 2048;  // raw 12-bit
    float hz = 0, jitter_ms = 0;  // the controller's report rate, over the last second
    // Pitch, yaw, roll rates in degrees per second and acceleration in g, SDL's axes (when sent:
    // after want_motion(), over Bluetooth after about a second).
    std::optional<std::array<float, 3>> gyro, accel;
};

struct StatusSnapshot {
    bool daemon = false;       // the daemon answered
    std::string link = "none";  // none, bluetooth, usb
    std::string state;         // without a link: starting, scanning, stopped
    std::optional<int> battery;  // percent
    bool charging = false;
    std::string jack;  // none, headphones, headset (when known)
    bool audio_switched = false;  // Windows' default devices are the controller's
    std::optional<protocol::StickCalibration> left_stick, right_stick;  // when the daemon read them
    std::string left_stick_source, right_stick_source;  // factory or user
    // The controller's identity (empty until read).
    std::string address, firmware, dsp, bt_patch, serial;
    int controller_type = -1;
    std::string host;     // the controller's paired host: this_pc, other, none (Bluetooth, when read)
    std::string pairing;  // a pairing asked from the window: idle, waiting, done, failed, expired
    // The fast link: active, available, restart, outdated, removed, working (empty: not offered),
    // and the administrator step's last outcome (written, removed, cancelled, error: ...).
    std::string fast_link, fast_link_result;
    // Online updates: none, checking, available, downloading, ready, failed; the newer release.
    std::string update = "none", update_version, update_notes, update_page, update_error;
    std::uint64_t update_size = 0;
    int update_progress = 0;      // percent, while downloading
    bool update_dismissed = false;  // put off with "Later"
};

struct SettingsSnapshot {
    bool known = false;  // read from the daemon at least once
    bool auto_audio_switch = false;
    bool keep_headset_ready = false;
    bool start_with_windows = false;
    std::string language;  // auto, fr or en
    std::string theme;     // auto, dark or light
    int player = 1;        // the LEDs' player number, 1..8
    int auto_off = 15;     // minutes without use before the controller is switched off; 0: never
    bool auto_update = false;
    bool check_updates = true;
};

class DaemonLink {
public:
    DaemonLink() = default;
    ~DaemonLink();
    DaemonLink(const DaemonLink&) = delete;
    DaemonLink& operator=(const DaemonLink&) = delete;

    void start();
    void stop();

    [[nodiscard]] InputSnapshot input() const;
    [[nodiscard]] StatusSnapshot status() const;
    [[nodiscard]] SettingsSnapshot settings() const;
    // Shown at once, sent to the daemon on the background thread (within 100 ms).
    void set_setting(const std::string& name, bool on);
    void set_setting(const std::string& name, const std::string& value);
    // A request to the daemon without an answer to show (identify, power_off), on the background thread.
    void send(const std::string& command);
    // The test page shows: called every frame, it asks the daemon for the motion once a second
    // (a 3-second lease: over Bluetooth, report 0x05 is listened to only meanwhile).
    void want_motion();
    // The Diagnostic page shows: called every frame, the daemon's diagnostic is asked once a
    // second meanwhile (command=diagnostic, its keys as they come).
    void want_diagnostic();
    [[nodiscard]] std::optional<ipc::Message> diagnostic() const;

private:
    void poll_status();
    void refresh();
    void send_pending();

    ipc::Watcher watcher_;
    mutable std::mutex mutex_;
    InputSnapshot input_;
    std::chrono::steady_clock::time_point input_time_{};
    StatusSnapshot status_;
    SettingsSnapshot settings_;
    std::vector<ipc::Message> pending_;  // requests to send
    std::chrono::steady_clock::time_point motion_asked_{};
    std::chrono::steady_clock::time_point diagnostic_wanted_{};
    std::optional<ipc::Message> diagnostic_;
    std::atomic<bool> stopping_{false};
    std::thread status_thread_;
};

}  // namespace pad2link::ui
