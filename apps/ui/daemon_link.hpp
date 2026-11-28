// The UI's view of the daemon: the input states it pushes (command=watch) and its status, asked
// once a second on a background thread, so that the window never waits for the pipe.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "pad2link/ipc/pipe_win.hpp"
#include "pad2link/protocol/calibration.hpp"

namespace pad2link::ui {

struct InputSnapshot {
    bool fresh = false;  // a state arrived in the last second
    std::string link;    // "bluetooth" or "usb"
    std::uint32_t buttons = 0;
    std::uint16_t lx = 2048, ly = 2048, rx = 2048, ry = 2048;  // raw 12-bit
};

struct StatusSnapshot {
    bool daemon = false;       // the daemon answered
    std::string link = "none";  // none, bluetooth, usb
    std::string state;         // without a link: starting, scanning, stopped
    std::optional<int> battery;  // percent
    bool charging = false;
    std::string jack;  // none, headphones, headset (when known)
    std::optional<protocol::StickCalibration> left_stick, right_stick;  // when the daemon read them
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

private:
    void poll_status();

    ipc::Watcher watcher_;
    mutable std::mutex mutex_;
    InputSnapshot input_;
    std::chrono::steady_clock::time_point input_time_{};
    StatusSnapshot status_;
    std::atomic<bool> stopping_{false};
    std::thread status_thread_;
};

}  // namespace pad2link::ui
