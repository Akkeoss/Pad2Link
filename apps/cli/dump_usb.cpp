// pad2link-cli dump --usb: identifies a controller plugged over USB, runs the start-up
// sequence, then prints the decoded input reports, their rate and jitter (Windows only).
#include "dump_usb.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "pad2link/protocol/calibration.hpp"
#include "pad2link/protocol/commands.hpp"
#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/report.hpp"
#include "pad2link/protocol/rumble.hpp"
#include "pad2link/transport/setup.hpp"
#include "pad2link/usb_win/device_watcher.hpp"
#include "pad2link/usb_win/usb_transport.hpp"

namespace pad2link::cli {

namespace {

namespace proto = pad2link::protocol;
using namespace std::chrono_literals;
using Clock = transport::Clock;

std::atomic<bool> g_interrupted{false};

extern "C" void on_interrupt(int) { g_interrupted = true; }

// Stop requests: Ctrl+C in a Windows console, and Enter everywhere. When launched from WSL,
// Ctrl+C terminates a Windows program without running its handler (ping.exe behaves the same),
// so cleanup and statistics would be lost: Enter always works. EOF on stdin is ignored, so a
// redirected or closed stdin does not stop anything.
void install_stop_requests() {
    std::signal(SIGINT, on_interrupt);
    std::thread([] {
        for (int c = std::getchar(); c != EOF; c = std::getchar()) {
            if (c == '\n' || c == 'q') {
                g_interrupted = true;
                return;
            }
        }
    }).detach();
}

struct Options {
    double seconds = 5.0;   // 0 = until Ctrl+C
    int player = 1;         // player LED pattern 1..8
    bool init = true;
    bool hold = false;      // keep the command interface after the setup
    bool imu = false;       // stream report 0x05 (documented IMU) instead of 0x09
    bool rumble = false;
    bool show_serial = false;
};

std::optional<Options> parse_options(int argc, char** argv) {
    Options o;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--usb") {
            continue;
        } else if (arg == "--seconds" && i + 1 < argc) {
            o.seconds = std::atof(argv[++i]);
        } else if (arg == "--player" && i + 1 < argc) {
            o.player = std::atoi(argv[++i]);
        } else if (arg == "--no-init") {
            o.init = false;
        } else if (arg == "--hold") {
            o.hold = true;
        } else if (arg == "--imu") {
            o.imu = true;
        } else if (arg == "--rumble") {
            o.rumble = true;
        } else if (arg == "--show-serial") {
            o.show_serial = true;
        } else {
            return std::nullopt;
        }
    }
    if (o.player < 1 || o.player > 8 || o.seconds < 0) {
        return std::nullopt;
    }
    return o;
}

std::string narrow(const std::wstring& text) {
    std::string out;
    for (const wchar_t c : text) {
        out.push_back(c < 0x80 ? static_cast<char>(c) : '?');
    }
    return out;
}

std::string version_text(const proto::Version& v) {
    char text[16];
    std::snprintf(text, sizeof(text), "%u.%u.%u", v.major, v.minor, v.micro);
    return text;
}

std::string masked_serial(const proto::SerialNumber& serial, bool show) {
    std::string text(serial.data());
    if (!show && text.size() > 4) {
        std::fill(text.begin(), text.end() - 4, '*');
    }
    return text;
}

const char* controller_type_name(std::uint8_t type) {
    switch (static_cast<proto::ControllerType>(type)) {
        case proto::ControllerType::JoyConLeft: return "Joy-Con (L)";
        case proto::ControllerType::JoyConRight: return "Joy-Con (R)";
        case proto::ControllerType::Pro: return "Pro Controller";
        case proto::ControllerType::GameCube: return "GameCube controller";
    }
    return "unknown type";
}

void print_device_info(const transport::DeviceInfo& info, bool show_serial) {
    if (info.firmware) {
        const auto& f = *info.firmware;
        std::printf("Firmware     %s (%s), Bluetooth patch %s%s\n", version_text(f.firmware).c_str(),
                    controller_type_name(f.controller_type), version_text(f.bluetooth_patch).c_str(),
                    f.supports_bluetooth_headset() ? "" : "  [< 2.0.0: no headset audio]");
    } else {
        std::printf("Firmware     no answer\n");
    }
    if (info.serial) {
        std::printf("Serial       %s%s\n", masked_serial(*info.serial, show_serial).c_str(),
                    show_serial ? "" : "  (--show-serial to show it)");
    }
    std::printf("Calibration  left stick %s, right stick %s, gyro bias %s, accel bias %s\n",
                info.left_stick ? (info.left_stick_user ? "user" : "factory") : "none",
                info.right_stick ? (info.right_stick_user ? "user" : "factory") : "none",
                info.gyro_bias ? "yes" : "no", info.accel_bias ? "yes" : "no");
}

// Latest decoded state and timing statistics, shared with the reader thread.
struct Monitor {
    std::mutex mutex;
    std::optional<proto::InputState> latest;
    std::size_t count = 0;
    std::size_t undecoded = 0;
    std::optional<Clock::time_point> first;
    std::optional<Clock::time_point> last;
    std::vector<double> intervals_ms;

    void on_report(const transport::InputReport& report) {
        const auto state = proto::parse_usb_report(report.bytes);
        std::lock_guard lock(mutex);
        ++count;
        if (last) {
            intervals_ms.push_back(std::chrono::duration<double, std::milli>(report.received - *last).count());
        } else {
            first = report.received;
        }
        last = report.received;
        if (state) {
            latest = state;
        } else {
            ++undecoded;
        }
    }

    std::size_t reports() {
        std::lock_guard lock(mutex);
        return count;
    }
};

void print_state_line(const proto::InputState& s, const transport::DeviceInfo& info) {
    std::string pressed;
    for (std::uint32_t bit = 1; bit <= proto::button::kC; bit <<= 1) {
        if (s.pressed(bit)) {
            pressed += proto::button_name(bit);
            pressed += ' ';
        }
    }
    if (pressed.empty()) {
        pressed = "-";
    }
    const proto::AxisCalibration none{};
    const auto& lx = info.left_stick ? info.left_stick->x : none;
    const auto& ly = info.left_stick ? info.left_stick->y : none;
    const auto& rx = info.right_stick ? info.right_stick->x : none;
    const auto& ry = info.right_stick ? info.right_stick->y : none;
    std::printf("  0x%02X  L(%+.2f %+.2f)  R(%+.2f %+.2f)", s.report_id,
                static_cast<double>(proto::apply_axis_calibration(lx, s.left.x)),
                static_cast<double>(proto::apply_axis_calibration(ly, s.left.y)),
                static_cast<double>(proto::apply_axis_calibration(rx, s.right.x)),
                static_cast<double>(proto::apply_axis_calibration(ry, s.right.y)));
    if (s.power) {
        std::printf("  bat %u/9%s", s.power->battery_level, s.power->charging ? "+" : "");
    }
    if (s.imu) {
        std::printf("  acc(%6d %6d %6d) gyr(%6d %6d %6d)", s.imu->accel[0], s.imu->accel[1], s.imu->accel[2],
                    s.imu->gyro[0], s.imu->gyro[1], s.imu->gyro[2]);
    }
    std::printf("  %s%s\n", proto::headset_connected(s.headset_state) ? "[headset] " : "", pressed.c_str());
}

void print_statistics(Monitor& monitor) {
    std::lock_guard lock(monitor.mutex);
    if (monitor.count < 2 || !monitor.first || !monitor.last) {
        std::printf("Reports      %zu received\n", monitor.count);
        return;
    }
    const double span_s = std::chrono::duration<double>(*monitor.last - *monitor.first).count();
    auto sorted = monitor.intervals_ms;
    std::sort(sorted.begin(), sorted.end());
    const auto percentile = [&](double p) {
        const auto index = static_cast<std::size_t>(p * static_cast<double>(sorted.size() - 1));
        return sorted[index];
    };
    std::printf("Reports      %zu in %.2f s = %.1f Hz, interval p50 %.2f ms, p99 %.2f ms, max %.2f ms%s\n",
                monitor.count, span_s, static_cast<double>(monitor.count - 1) / span_s, percentile(0.50),
                percentile(0.99), sorted.back(), monitor.undecoded != 0 ? " (some undecoded)" : "");
}

void rumble_pulse(transport::Transport& usb) {
    proto::HdRumble on;
    on.high_amp = proto::scale_rumble_amplitude(0x6000);
    on.low_amp = proto::scale_rumble_amplitude(0x6000);
    const auto end = Clock::now() + 400ms;
    bool ok = true;
    while (Clock::now() < end && ok) {
        ok = usb.rumble(on, on);
        std::this_thread::sleep_for(std::chrono::milliseconds(proto::kRumbleIntervalMs));
    }
    const proto::HdRumble off;
    ok = usb.rumble(off, off) && ok;
    std::printf("Rumble       %s\n", ok ? "400 ms pulse sent" : usb.last_error().c_str());
}

}  // namespace

int cmd_dump_usb(int argc, char** argv) {
    const auto options = parse_options(argc, argv);
    if (!options) {
        std::fprintf(stderr,
                     "Usage: pad2link-cli dump --usb [--seconds N] [--player 1-8] [--imu] [--rumble]\n"
                     "                           [--no-init] [--hold] [--show-serial]\n");
        return 2;
    }

    const auto controllers = usb_win::enumerate_controllers();
    if (controllers.empty()) {
        std::fprintf(stderr, "No Switch 2 Pro Controller found over USB (057E:2069).\n"
                             "Is it plugged in, and not attached to WSL (usbipd detach)?\n");
        return 1;
    }
    const auto& paths = controllers.front();
    std::printf("Controller   %s%s\n", narrow(paths.device_instance).c_str(),
                controllers.size() > 1 ? "  (first of several)" : "");

    std::string error;
    auto usb = usb_win::open_usb_transport(paths, error);
    if (!usb) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }

    Monitor monitor;
    usb->start([&monitor](const transport::InputReport& report) { monitor.on_report(report); });
    std::this_thread::sleep_for(300ms);
    const std::size_t before_init = monitor.reports();

    transport::DeviceInfo info;
    bool selected_unified = false;
    if (usb->acquire_commands()) {
        std::printf("Commands     available (WinUSB interface 1)\n");
        info = transport::read_device_info(*usb);
        print_device_info(info, options->show_serial);
        if (options->init) {
            const auto pattern = proto::kPlayerLedPatterns[static_cast<std::size_t>(options->player - 1)];
            const auto result = transport::initialize_usb(*usb, pattern);
            std::printf("Init         %zu/%zu commands answered, player %d LEDs\n", result.answered, result.sent,
                        options->player);
        }
        if (options->imu) {
            selected_unified = transport::select_input_report(*usb, proto::report_id::kUnified);
            std::printf("Report       0x05 (IMU) %s\n", selected_unified ? "selected" : "NOT selected");
        }
        if (!options->hold && !selected_unified) {
            usb->release_commands();
            std::printf("Commands     released (Steam can take interface 1)\n");
        }
    } else {
        std::printf("Commands     unavailable, reports only: %s\n", usb->last_error().c_str());
        std::printf("Calibration  not readable without commands: sticks shown uncalibrated\n");
    }
    std::printf("Before init  %zu reports in 300 ms\n", before_init);

    if (options->rumble) {
        rumble_pulse(*usb);
    }

    install_stop_requests();
    if (options->seconds > 0) {
        std::printf("Streaming    %.0f s (Enter to stop)\n", options->seconds);
    } else {
        std::printf("Streaming    until Enter\n");
    }
    const auto end = Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                        std::chrono::duration<double>(options->seconds));
    std::uint32_t shown_buttons = 0xFFFFFFFF;
    auto next_line = Clock::now();
    while (!g_interrupted && (options->seconds == 0 || Clock::now() < end) && usb->connected()) {
        std::optional<proto::InputState> state;
        {
            std::lock_guard lock(monitor.mutex);
            state = monitor.latest;
        }
        const auto now = Clock::now();
        if (state && (state->buttons != shown_buttons || now >= next_line)) {
            print_state_line(*state, info);
            shown_buttons = state->buttons;
            next_line = now + 500ms;
        }
        std::this_thread::sleep_for(20ms);
    }
    usb->stop();
    if (!usb->connected()) {
        std::printf("Disconnected %s\n", usb->last_error().c_str());
    }
    print_statistics(monitor);

    if (selected_unified) {
        const bool restored = transport::select_input_report(*usb, proto::report_id::kPro);
        std::printf("Report       0x09 %s\n", restored ? "restored" : "NOT restored");
    }
    usb->release_commands();
    return 0;
}

int cmd_watch_usb(int argc, char** argv) {
    double seconds = 0;  // 0 = until Ctrl+C
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--seconds" && i + 1 < argc) {
            seconds = std::atof(argv[++i]);
        } else if (arg != "--usb") {
            std::fprintf(stderr, "Usage: pad2link-cli watch --usb [--seconds N]\n");
            return 2;
        }
    }
    const auto start = Clock::now();
    const auto elapsed = [&] { return std::chrono::duration<double>(Clock::now() - start).count(); };
    std::mutex mutex;
    std::condition_variable changed;
    bool pending = false;

    const auto print_controllers = [&] {
        const auto controllers = usb_win::enumerate_controllers();
        std::lock_guard lock(mutex);
        std::printf("%8.3f s  %zu controller(s)", elapsed(), controllers.size());
        for (const auto& c : controllers) {
            std::printf("  [%s, commands %s]", narrow(c.device_instance).c_str(),
                        c.winusb_path.empty() ? "not exposed" : "exposed");
        }
        std::printf("\n");
        std::fflush(stdout);
    };

    std::string error;
    auto watcher = usb_win::watch_controllers(
        [&](usb_win::DeviceEvent event, const std::wstring&) {
            std::lock_guard lock(mutex);
            std::printf("%8.3f s  %s\n", elapsed(), event == usb_win::DeviceEvent::Arrived ? "plugged" : "unplugged");
            std::fflush(stdout);
            pending = true;
            changed.notify_one();
        },
        error);
    if (!watcher) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    install_stop_requests();
    std::printf("Watching USB plug events (Enter to stop)\n");
    print_controllers();
    while (!g_interrupted && (seconds == 0 || elapsed() < seconds)) {
        std::unique_lock lock(mutex);
        if (changed.wait_for(lock, 100ms, [&] { return pending; })) {
            pending = false;
            lock.unlock();
            // The WinUSB interface can lag the HID one: let Windows finish installing both.
            std::this_thread::sleep_for(500ms);
            print_controllers();
        }
    }
    return 0;
}

}  // namespace pad2link::cli
