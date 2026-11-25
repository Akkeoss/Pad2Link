// pad2link-cli dump --usb / --ble: identifies a controller, runs the start-up sequence, then
// prints the decoded input reports, their rate and jitter. watch --usb: plug events.
// Windows only.
#include "dump.hpp"

#include <windows.h>
#include <timeapi.h>
#include "cli_util.hpp"
#include "stop.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "pad2link/protocol/calibration.hpp"
#include "pad2link/protocol/commands.hpp"
#include "pad2link/protocol/headset_audio.hpp"
#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/pairing_zone.hpp"
#include "pad2link/protocol/report.hpp"
#include "pad2link/protocol/rumble.hpp"
#include "pad2link/protocol/safety.hpp"
#include "pad2link/ble_win/ble_transport.hpp"
#include "pad2link/protocol/advertisement.hpp"
#include "pad2link/transport/setup.hpp"
#include "pad2link/usb_win/device_watcher.hpp"
#include "pad2link/usb_win/usb_transport.hpp"

namespace pad2link::cli {

namespace {

namespace proto = pad2link::protocol;
using namespace std::chrono_literals;
using Clock = transport::Clock;

struct Options {
    double seconds = 5.0;   // 0 = until Ctrl+C
    int player = 1;         // player LED pattern 1..8
    bool init = true;
    bool hold = false;      // keep the command interface after the setup
    bool imu = false;       // stream report 0x05 (documented IMU) instead of 0x09
    bool rumble = false;
    bool show_serial = false;
    bool sticks = false;         // guided stick calibration check instead of streaming
    double scan_seconds = 120.0;  // Bluetooth only
    bool pro_report = false;     // Bluetooth: report 0x09 instead of 0x05
    bool low_latency = true;     // Bluetooth: ask Windows for ThroughputOptimized parameters
    bool align_others = false;   // Bluetooth experiment: align the other LE links to 15 ms
};

std::optional<Options> parse_options(int argc, char** argv) {
    Options o;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--usb" || arg == "--ble") {
            continue;
        } else if (arg == "--scan" && i + 1 < argc) {
            o.scan_seconds = std::atof(argv[++i]);
        } else if (arg == "--report" && i + 1 < argc) {
            const std::string_view report = argv[++i];
            if (report != "05" && report != "09") {
                return std::nullopt;
            }
            o.pro_report = report == "09";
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
        } else if (arg == "--sticks") {
            o.sticks = true;
        } else if (arg == "--show-serial") {
            o.show_serial = true;
        } else if (arg == "--no-low-latency") {
            o.low_latency = false;
        } else if (arg == "--align-others") {
            o.align_others = true;
        } else {
            return std::nullopt;
        }
    }
    if (o.player < 1 || o.player > 8 || o.seconds < 0 || o.scan_seconds <= 0) {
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
    // Report 0x05 carries a millisecond timestamp: its spacing tells reports the controller never
    // sent apart from reports lost or delayed on the way.
    std::optional<std::uint32_t> last_counter;
    std::vector<double> controller_spacing_ms;
    // Per-window counters, printed and reset every few seconds by stream_reports().
    std::size_t window_reports = 0;
    std::size_t window_missing = 0;
    std::map<std::uint32_t, std::size_t> spacing_histogram;  // ms -> count

    // Most frequent spacing: the controller's report period on this link.
    [[nodiscard]] std::uint32_t nominal_spacing() const {
        std::uint32_t nominal = 0;
        std::size_t best = 0;
        for (const auto& [spacing, count] : spacing_histogram) {
            if (count > best) {
                best = count;
                nominal = spacing;
            }
        }
        return nominal;
    }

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
            ++window_reports;
            if (state->report_id == proto::report_id::kUnified) {
                if (last_counter) {
                    const std::uint32_t spacing = state->counter - *last_counter;
                    controller_spacing_ms.push_back(static_cast<double>(spacing));
                    ++spacing_histogram[spacing];
                    const std::uint32_t nominal = nominal_spacing();
                    if (nominal > 0 && spacing * 2 > nominal * 3) {
                        window_missing += (spacing + nominal / 2) / nominal - 1;
                    }
                }
                last_counter = state->counter;
            } else {
                last_counter.reset();
            }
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
    if (monitor.controller_spacing_ms.size() >= 2) {
        auto spacing = monitor.controller_spacing_ms;
        std::sort(spacing.begin(), spacing.end());
        const double nominal = spacing[spacing.size() / 2];
        std::size_t missing = 0;
        for (const double gap : spacing) {
            if (nominal > 0 && gap > 1.5 * nominal) {
                missing += static_cast<std::size_t>(gap / nominal + 0.5) - 1;
            }
        }
        std::printf("Controller   timestamps every %.0f ms (p50), max gap %.0f ms, ~%zu report(s) missing\n", nominal,
                    spacing.back(), missing);
        std::vector<std::pair<std::size_t, std::uint32_t>> common;
        for (const auto& [ms, count] : monitor.spacing_histogram) {
            common.emplace_back(count, ms);
        }
        std::sort(common.rbegin(), common.rend());
        std::printf("Spacing      ");
        for (std::size_t i = 0; i < std::min<std::size_t>(common.size(), 8); ++i) {
            std::printf("%u ms x%zu  ", common[i].second, common[i].first);
        }
        std::printf("\n");
    }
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

// --- Guided stick check -----------------------------------------------------------------

struct AxisStats {
    double min = std::numeric_limits<double>::max();
    double max = std::numeric_limits<double>::lowest();
    double sum = 0;
    std::size_t count = 0;

    void add(double v) {
        min = std::min(min, v);
        max = std::max(max, v);
        sum += v;
        ++count;
    }
    [[nodiscard]] double mean() const { return count != 0 ? sum / static_cast<double>(count) : 0.0; }
};

struct StickStats {
    AxisStats x;
    AxisStats y;
    std::array<double, 8> sector_reach{};  // furthest radius reached in each 45-degree sector

    void add(double vx, double vy) {
        x.add(vx);
        y.add(vy);
        const double radius = std::hypot(vx, vy);
        const double angle = std::atan2(vy, vx) + 3.14159265358979323846;  // 0 .. 2 pi
        const auto sector = static_cast<std::size_t>(angle / (2 * 3.14159265358979323846) * 8.0) % 8;
        sector_reach[sector] = std::max(sector_reach[sector], radius);
    }
};

struct StickSample {
    double lx, ly, rx, ry;
};

StickSample calibrated(const proto::InputState& s, const transport::DeviceInfo& info) {
    const proto::AxisCalibration none{};
    const auto& c_lx = info.left_stick ? info.left_stick->x : none;
    const auto& c_ly = info.left_stick ? info.left_stick->y : none;
    const auto& c_rx = info.right_stick ? info.right_stick->x : none;
    const auto& c_ry = info.right_stick ? info.right_stick->y : none;
    return {static_cast<double>(proto::apply_axis_calibration(c_lx, s.left.x)),
            static_cast<double>(proto::apply_axis_calibration(c_ly, s.left.y)),
            static_cast<double>(proto::apply_axis_calibration(c_rx, s.right.x)),
            static_cast<double>(proto::apply_axis_calibration(c_ry, s.right.y))};
}

// Collects every new report for `seconds` (reports are deduplicated by counter).
void collect(Monitor& monitor, const transport::DeviceInfo& info, double seconds, StickStats& left, StickStats& right) {
    const auto end = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(seconds));
    std::size_t seen = 0;
    while (Clock::now() < end && !stop_requested()) {
        std::optional<proto::InputState> state;
        std::size_t count = 0;
        {
            std::lock_guard lock(monitor.mutex);
            state = monitor.latest;
            count = monitor.count;
        }
        if (state && count != seen) {
            seen = count;
            const auto v = calibrated(*state, info);
            left.add(v.lx, v.ly);
            right.add(v.rx, v.ry);
        }
        std::this_thread::sleep_for(3ms);
    }
}

void announce(const char* instruction, double seconds) {
    std::printf("\n%s\n", instruction);
    for (int i = 3; i > 0; --i) {
        std::printf("  starts in %d...\r", i);
        std::fflush(stdout);
        std::this_thread::sleep_for(1s);
    }
    std::printf("  recording %.0f s...   \n", seconds);
    std::fflush(stdout);
}

bool report_stick(const char* name, const StickStats& rest, const StickStats& moved) {
    constexpr double kCentreTolerance = 0.05;  // well inside the usual deadzones
    constexpr double kFullReach = 0.90;
    const bool centred = std::abs(rest.x.mean()) <= kCentreTolerance && std::abs(rest.y.mean()) <= kCentreTolerance;
    const bool x_range = moved.x.min <= -kFullReach && moved.x.max >= kFullReach;
    const bool y_range = moved.y.min <= -kFullReach && moved.y.max >= kFullReach;
    double weakest = 2.0;
    for (const double reach : moved.sector_reach) {
        weakest = std::min(weakest, reach);
    }
    const bool round = weakest >= kFullReach;
    std::printf("\n%s stick\n", name);
    std::printf("  centre    x %+.3f  y %+.3f   (noise x %.3f..%.3f, y %.3f..%.3f)  %s\n", rest.x.mean(), rest.y.mean(),
                rest.x.min, rest.x.max, rest.y.min, rest.y.max, centred ? "OK" : "OFF CENTRE");
    std::printf("  range     x %+.2f .. %+.2f   y %+.2f .. %+.2f   %s\n", moved.x.min, moved.x.max, moved.y.min,
                moved.y.max, x_range && y_range ? "OK" : "INCOMPLETE");
    std::printf("  circle    weakest of 8 directions reaches %.2f   %s\n", weakest,
                round ? "OK" : "INCOMPLETE (or not every direction was pushed)");
    return centred && x_range && y_range && round;
}

int stick_check(Monitor& monitor, const transport::DeviceInfo& info) {
    std::printf("\nStick check  calibration: left %s, right %s (same formula as SDL/Steam)\n",
                info.left_stick ? (info.left_stick_user ? "user" : "factory") : "NONE, linear",
                info.right_stick ? (info.right_stick_user ? "user" : "factory") : "NONE, linear");
    install_stop_requests();
    StickStats rest_left, rest_right, ignored, move_left, move_right;
    announce("1/3  Let go of both sticks and do not touch the controller.", 3);
    collect(monitor, info, 3, rest_left, rest_right);
    announce("2/3  LEFT stick: slow full circles, pushed against the edge, several turns.", 6);
    collect(monitor, info, 6, move_left, ignored);
    announce("3/3  RIGHT stick: slow full circles, pushed against the edge, several turns.", 6);
    collect(monitor, info, 6, ignored, move_right);
    const bool left_ok = report_stick("Left", rest_left, move_left);
    const bool right_ok = report_stick("Right", rest_right, move_right);
    std::printf("\nVerdict      %s\n", left_ok && right_ok ? "both sticks centred, full range, round"
                                                           : "see the lines marked above (retry if a phase was missed)");
    return left_ok && right_ok ? 0 : 3;
}

// Prints the latest state when buttons change and twice a second, until the time is up, Enter
// is pressed or the controller disconnects; then the rate and jitter.
void stream_reports(transport::Transport& transport, Monitor& monitor, const transport::DeviceInfo& info,
                    double seconds) {
    install_stop_requests();
    if (seconds > 0) {
        std::printf("Streaming    %.0f s (Enter to stop)\n", seconds);
    } else {
        std::printf("Streaming    until Enter\n");
    }
    const auto end = Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                        std::chrono::duration<double>(seconds));
    std::uint32_t shown_buttons = 0xFFFFFFFF;
    auto next_line = Clock::now();
    const auto started = Clock::now();
    auto next_window = started + 5s;
    while (!stop_requested() && (seconds == 0 || Clock::now() < end) && transport.connected()) {
        if (Clock::now() >= next_window) {
            std::lock_guard lock(monitor.mutex);
            const auto t = std::chrono::duration<double>(Clock::now() - started).count();
            std::printf("  -- %5.0f s  %zu reports, ~%zu missing\n", t, monitor.window_reports, monitor.window_missing);
            monitor.window_reports = 0;
            monitor.window_missing = 0;
            next_window += 5s;
        }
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
    transport.stop();
    if (!transport.connected()) {
        std::printf("Disconnected %s\n", transport.last_error().c_str());
    }
    print_statistics(monitor);
}


}  // namespace

int cmd_dump_usb(int argc, char** argv) {
    const auto options = parse_options(argc, argv);
    if (!options) {
        std::fprintf(stderr,
                     "Usage: pad2link-cli dump --usb [--seconds N] [--player 1-8] [--imu] [--rumble]\n"
                     "                           [--no-init] [--hold] [--sticks] [--show-serial]\n"
                     "       pad2link-cli dump --ble [--scan N] [--seconds N] [--report 05|09] [--player 1-8]\n"
                     "                           [--rumble] [--no-low-latency] [--align-others] [--sticks] [--show-serial]\n");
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

    if (options->sticks) {
        const int verdict = stick_check(monitor, info);
        usb->stop();
        usb->release_commands();
        return verdict;
    }
    stream_reports(*usb, monitor, info, options->seconds);

    if (selected_unified) {
        const bool restored = transport::select_input_report(*usb, proto::report_id::kPro);
        std::printf("Report       0x09 %s\n", restored ? "restored" : "NOT restored");
    }
    usb->release_commands();
    return 0;
}

int cmd_dump_ble(int argc, char** argv) {
    const auto options = parse_options(argc, argv);
    if (!options || options->imu || options->hold || !options->init) {
        std::fprintf(stderr, "Usage: pad2link-cli dump --ble [--scan N] [--seconds N] [--report 05|09] [--player 1-8]\n"
                             "                           [--rumble] [--no-low-latency] [--align-others] [--sticks] [--show-serial]\n");
        return 2;
    }
    std::string error;
    const auto adapter = ble_win::default_adapter(error);
    if (!adapter) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::printf("Adapter      %s%s\n", format_address(adapter->address).c_str(),
                adapter->low_energy ? "" : "  (no Bluetooth LE support!)");
    install_stop_requests();
    std::printf("Scanning     up to %.0f s (Enter to cancel): unplug the USB cable, then press any button if the\n"
                "             controller is paired with this PC (pair --ble), or the SYNC button on the top otherwise\n",
                options->scan_seconds);
    const auto found = ble_win::scan_for_controller(
        std::chrono::milliseconds(static_cast<long long>(options->scan_seconds * 1000)), adapter->address, error, [] { return stop_requested(); });
    if (!found) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const auto& ad = found->advertisement;
    std::printf("Controller   %s, RSSI %d dBm, %s\n", format_address(found->address).c_str(), found->rssi_dbm,
                !ad.host ? "discovery advertisement (pairing mode)"
                : ad.wake ? "wake advertisement for this PC"
                          : "reconnection advertisement for this PC");

    const auto channel = options->pro_report ? ble_win::InputChannel::Pro09 : ble_win::InputChannel::Unified05;
    auto ble = ble_win::connect_ble_transport(found->address, channel, error);
    if (!ble) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::printf("Connected    GATT channels ready, no Windows pairing\n");
    if (const auto interval = ble->connection_interval_ms()) {
        std::printf("Link         connection interval %.2f ms at connection\n", *interval);
    }

    const auto info = transport::read_device_info(*ble);
    print_device_info(info, options->show_serial);
    const auto pattern = proto::kPlayerLedPatterns[static_cast<std::size_t>(options->player - 1)];
    const auto result = transport::initialize_ble(*ble, pattern);
    std::printf("Init         %zu/%zu commands answered, player %d LEDs%s\n", result.answered, result.sent,
                options->player, result.answered == 0 ? std::string("  (" + ble->last_error() + ")").c_str() : "");

    Monitor monitor;
    if (!ble->start([&monitor](const transport::InputReport& report) { monitor.on_report(report); })) {
        std::fprintf(stderr, "error: %s\n", ble->last_error().c_str());
        return 1;
    }
    std::printf("Reports      0x%02X notifications enabled\n", options->pro_report ? 0x09 : 0x05);
    // Without this request Windows keeps 13.75 ms only during GATT discovery, then relaxes the
    // link to 43.75 ms (24 Hz); ThroughputOptimized holds it at 15 ms (measured on this PC).
    if (options->low_latency) {
        const bool requested = ble->request_low_latency();
        std::this_thread::sleep_for(1500ms);  // let Windows renegotiate before measuring
        if (const auto interval = ble->connection_interval_ms()) {
            std::printf("Link         connection interval %.2f ms after the request%s\n", *interval,
                        requested ? "" : "  (low latency request not supported)");
        }
    }
    std::unique_ptr<ble_win::LinkAlignment> alignment;
    if (options->align_others) {
        alignment = ble_win::align_other_links(found->address, error);
        std::printf("Align        %zu other link(s) asked for 15 ms%s\n", alignment ? alignment->aligned_count() : 0,
                    error.empty() ? "" : ("  (" + error + ")").c_str());
        std::this_thread::sleep_for(2s);
        std::string ignored;
        for (const auto& link : ble_win::connected_le_links(ignored)) {
            if (link.interval_ms) {
                std::printf("             %-24s %.2f ms, latency %u\n", link.name.c_str(), *link.interval_ms,
                            static_cast<unsigned>(link.latency.value_or(0)));
            }
        }
    }
    if (options->rumble) {
        rumble_pulse(*ble);
    }
    if (options->sticks) {
        return stick_check(monitor, info);
    }
    stream_reports(*ble, monitor, info, options->seconds);
    if (alignment) {
        alignment.reset();  // cancel the requests: Windows restores each device's parameters
        std::printf("Align        requests cancelled\n");
    }
    return 0;
}

namespace {

void print_hexdump(const std::vector<std::uint8_t>& bytes, const std::vector<std::uint8_t>* before) {
    for (std::size_t line = 0; line < bytes.size(); line += 16) {
        std::printf("  %04zX ", line);
        for (std::size_t i = line; i < std::min(line + 16, bytes.size()); ++i) {
            const bool changed = before != nullptr && i < before->size() && (*before)[i] != bytes[i];
            std::printf("%s%02x", changed ? "*" : " ", bytes[i]);
        }
        std::printf("\n");
    }
}

proto::Key128 random_key() {
    std::random_device device;
    proto::Key128 key{};
    for (auto& byte : key) {
        byte = static_cast<std::uint8_t>(device() & 0xFF);
    }
    return key;
}

}  // namespace

int cmd_pair_ble(int argc, char** argv) {
    double scan_seconds = 180;
    bool dry_run = false;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--scan" && i + 1 < argc) {
            scan_seconds = std::atof(argv[++i]);
        } else if (arg == "--dry-run") {
            dry_run = true;
        } else if (arg != "--ble") {
            std::fprintf(stderr, "Usage: pad2link-cli pair --ble [--scan N] [--dry-run]\n");
            return 2;
        }
    }
    std::string error;
    const auto adapter = ble_win::default_adapter(error);
    if (!adapter) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::printf("Adapter      %s (this PC, the host to pair)\n", format_address(adapter->address).c_str());
    install_stop_requests();
    std::printf("Scanning     up to %.0f s (Enter to cancel): press the SYNC button on the top of the controller\n",
                scan_seconds);
    const auto found = ble_win::scan_for_controller(
        std::chrono::milliseconds(static_cast<long long>(scan_seconds * 1000)), adapter->address, error, [] { return stop_requested(); });
    if (!found) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::printf("Controller   %s, RSSI %d dBm\n", format_address(found->address).c_str(), found->rssi_dbm);
    auto ble = ble_win::connect_ble_transport(found->address, ble_win::InputChannel::Unified05, error);
    if (!ble) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }

    const auto before = transport::read_pairing_info(*ble);
    if (!before) {
        std::fprintf(stderr, "error: cannot read the pairing zone (%s): stopping before any write\n",
                     ble->last_error().c_str());
        return 1;
    }
    std::printf("Pairing zone 0x%06X before:\n", proto::flash::kPairingInfo);
    print_hexdump(*before, nullptr);
    if (const auto hosts = proto::parse_pairing_zone(*before);
        hosts && hosts->host_count != 0 && !hosts->knows(proto::from_u64(adapter->address))) {
        std::printf("Warning      the controller keeps one host: pairing replaces %s, which will have to pair it again\n",
                    format_address(proto::to_u64(hosts->hosts[0].address)).c_str());
    }
    if (dry_run) {
        std::printf("Dry run      nothing written\n");
        return 0;
    }

    const auto result = transport::pair_with_host(*ble, proto::from_u64(adapter->address), random_key(), random_key());
    std::printf("Pairing      addresses %s, keys %s (B1 %s), confirmation %s (B2 %s), finalize %s\n",
                result.addresses ? "ok" : "NO ANSWER", result.keys ? "ok" : "NO ANSWER",
                result.b1_matches ? "as documented" : "not found", result.confirmed ? "ok" : "NO ANSWER",
                result.b2_matches ? "verified" : "not verified", result.finalized ? "ok" : "NO ANSWER");
    if (const auto after = transport::read_pairing_info(*ble)) {
        std::printf("Pairing zone after (* = changed byte):\n");
        print_hexdump(*after, &*before);
    }
    if (!result.complete()) {
        std::fprintf(stderr, "error: pairing incomplete: %s\n", ble->last_error().c_str());
        return 1;
    }
    std::printf("Paired       the controller now reconnects to this PC when a button is pressed.\n"
                "             Test: wait until it turns off, press a button, run pad2link-cli dump --ble\n");
    return 0;
}

int cmd_links_ble(int, char**) {
    std::string error;
    const auto links = ble_win::connected_le_links(error);
    if (!error.empty()) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::printf("%-28s %-17s %10s %8s %10s %s\n", "Device", "Address", "Interval", "Latency", "Timeout", "PHY");
    for (const auto& link : links) {
        char interval[16] = "?";
        char latency[16] = "?";
        char timeout[16] = "?";
        if (link.interval_ms) {
            std::snprintf(interval, sizeof(interval), "%.2f ms", *link.interval_ms);
        }
        if (link.latency) {
            std::snprintf(latency, sizeof(latency), "%u", static_cast<unsigned>(*link.latency));
        }
        if (link.supervision_timeout_ms) {
            std::snprintf(timeout, sizeof(timeout), "%.0f ms", *link.supervision_timeout_ms);
        }
        std::printf("%-28s %-17s %10s %8s %10s %s\n", link.name.c_str(), format_address(link.address).c_str(),
                    interval, latency, timeout, link.phy.empty() ? "?" : link.phy.c_str());
    }
    if (links.empty()) {
        std::printf("(no Bluetooth LE device connected)\n");
    }
    std::string preset_error;
    std::printf("\nWindows presets (BluetoothLEPreferredConnectionParameters):\n");
    for (const auto& p : ble_win::connection_presets(preset_error)) {
        std::printf("  %-20s interval %.2f-%.2f ms, latency %u, timeout %.0f ms\n", p.name.c_str(), p.min_interval_ms,
                    p.max_interval_ms, p.latency, p.timeout_ms);
    }
    if (!preset_error.empty()) {
        std::printf("  (%s)\n", preset_error.c_str());
    }
    return 0;
}

int cmd_scan_ble(int argc, char** argv) {
    double seconds = 60;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--seconds" && i + 1 < argc) {
            seconds = std::atof(argv[++i]);
        } else if (arg != "--ble") {
            std::fprintf(stderr, "Usage: pad2link-cli scan --ble [--seconds N]\n");
            return 2;
        }
    }
    std::string error;
    const auto adapter = ble_win::default_adapter(error);
    if (!adapter) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::printf("This PC      %s\n", format_address(adapter->address).c_str());
    std::printf("Listening    %.0f s for Nintendo advertisements (press buttons, SYNC...; Enter to stop)\n", seconds);
    std::fflush(stdout);
    // A burst is a run of identical advertisements with gaps under kBurstGap: how long the
    // controller advertises after a button press, or until a host connects.
    constexpr auto kBurstGap = std::chrono::seconds(2);
    struct Burst {
        Clock::time_point first, last;
        std::size_t count = 0;
    };
    std::mutex mutex;
    std::map<std::string, std::vector<Burst>> seen;  // per distinct advertisement kind
    const auto started = Clock::now();
    const auto at = [&started](Clock::time_point t) { return std::chrono::duration<double>(t - started).count(); };
    const bool ok = ble_win::scan_all_advertisements(
        std::chrono::milliseconds(static_cast<long long>(seconds * 1000)),
        [&](const ble_win::FoundController& c) {
            const auto& ad = c.advertisement;
            std::string kind = !ad.host ? "discovery (pairing mode, SYNC)"
                               : proto::to_u64(*ad.host) == adapter->address
                                   ? std::string(ad.wake ? "wake" : "reconnection") + " for THIS PC"
                                   : std::string(ad.wake ? "wake" : "reconnection") + " for another host " +
                                         format_address(proto::to_u64(*ad.host));
            kind += c.connectable ? (c.directed ? " [connectable, directed]" : " [connectable, undirected]")
                                  : " [not connectable]";
            char product[16];
            std::snprintf(product, sizeof(product), "%04X:%04X", ad.vendor_id, ad.product_id);
            const std::string key = format_address(c.address) + " " + product + " " + kind;
            const auto now = Clock::now();
            std::lock_guard lock(mutex);
            auto& bursts = seen[key];
            if (bursts.empty() || now - bursts.back().last > kBurstGap) {
                bursts.push_back(Burst{now, now, 0});
                std::printf("%7.1f s    %s %s, RSSI %d dBm, %s\n", at(now), format_address(c.address).c_str(), product,
                            c.rssi_dbm, kind.c_str());
                std::fflush(stdout);
            }
            bursts.back().last = now;
            ++bursts.back().count;
        },
        error, [] { return stop_requested(); });
    std::printf("Seen         %zu distinct advertisement kind(s)\n", seen.size());
    for (const auto& [key, bursts] : seen) {
        std::printf("  %s\n", key.c_str());
        for (const auto& b : bursts) {
            std::printf("    %7.1f s -> %7.1f s  lasted %5.1f s, %zu advertisement(s)\n", at(b.first), at(b.last),
                        std::chrono::duration<double>(b.last - b.first).count(), b.count);
        }
    }
    if (!ok) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    return 0;
}

int cmd_gatt_ble(int argc, char** argv) {
    double scan_seconds = 120;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--scan" && i + 1 < argc) {
            scan_seconds = std::atof(argv[++i]);
        } else if (arg != "--ble") {
            std::fprintf(stderr, "Usage: pad2link-cli gatt --ble [--scan N]\n");
            return 2;
        }
    }
    std::string error;
    const auto adapter = ble_win::default_adapter(error);
    if (!adapter) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    install_stop_requests();
    std::printf("Scanning     up to %.0f s (Enter to cancel): press a button (paired with this PC) or SYNC\n",
                scan_seconds);
    std::fflush(stdout);
    const auto found = ble_win::scan_for_controller(std::chrono::milliseconds(static_cast<long long>(scan_seconds * 1000)),
                                                    adapter->address, error, [] { return stop_requested(); });
    if (!found) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::printf("Controller   %s, RSSI %d dBm\n", format_address(found->address).c_str(), found->rssi_dbm);
    const auto table = ble_win::list_gatt_table(found->address, error);
    if (!table) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const std::pair<const char*, const char*> known[] = {
        {proto::gatt::kService, "controller service"},
        {proto::gatt::kInputUnified, "input report 0x05"},
        {proto::gatt::kInputPro, "input report 0x09"},
        {proto::gatt::kInputProHeadset, "input 0x09 + microphone (fw >= 2.0.0)"},
        {proto::gatt::kRumbleOutput, "rumble"},
        {proto::gatt::kHeadsetOutput, "headset output? (fw >= 2.0.0)"},
        {proto::gatt::kCommandWrite, "commands"},
        {proto::gatt::kRumbleAndCommand, "rumble + command"},
        {proto::gatt::kLargeCommand, "large command"},
        {proto::gatt::kCommandResponse, "command responses"},
        {proto::gatt::kExtendedResponse, "extended responses"},
        {proto::gatt::kReportRateDescriptor, "report rate"},
    };
    const auto name = [&known](const std::string& uuid) -> std::string {
        for (const auto& [k, v] : known) {
            if (uuid == k) {
                return std::string("  <- ") + v;
            }
        }
        return {};
    };
    std::printf("ATT MTU      %u bytes\n", table->max_pdu_size);
    for (const auto& s : table->services) {
        std::printf("Service      0x%04X %s%s\n", s.handle, s.uuid.c_str(), name(s.uuid).c_str());
        for (const auto& c : s.characteristics) {
            std::printf("  char       0x%04X (value 0x%04X) %s [%s]%s\n", c.handle, c.handle + 1, c.uuid.c_str(),
                        c.properties.c_str(), name(c.uuid).c_str());
            for (const auto& d : c.descriptors) {
                std::printf("    desc     0x%04X %s%s\n", d.handle, d.uuid.c_str(), name(d.uuid).c_str());
            }
        }
    }
    return 0;
}

// --- pad2link-cli mic --ble / notify --ble ----------------------------------------------

namespace {

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// "85" (default, 85 00 as the console writes for report 0x09), "none", or 4 hex digits.
bool parse_report_rate(std::string_view text, std::optional<std::array<std::uint8_t, 2>>& rate) {
    if (text == "none") {
        rate.reset();
        return true;
    }
    if (text == "85") {
        rate = std::array<std::uint8_t, 2>{0x85, 0x00};
        return true;
    }
    if (text.size() != 4) {
        return false;
    }
    std::array<std::uint8_t, 2> value{};
    for (std::size_t i = 0; i < 2; ++i) {
        const int high = hex_value(text[2 * i]), low = hex_value(text[2 * i + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        value[i] = static_cast<std::uint8_t>((high << 4) | low);
    }
    rate = value;
    return true;
}

std::string rate_text(const std::optional<std::array<std::uint8_t, 2>>& rate) {
    if (!rate) {
        return "not written";
    }
    char text[16];
    std::snprintf(text, sizeof(text), "%02x %02x", (*rate)[0], (*rate)[1]);
    return text;
}

// Arrival statistics of a notification stream: rate, sizes, and gaps between notifications
// (several per connection event show up as gaps under 3 ms).
struct StreamStats {
    std::size_t count = 0;
    std::map<std::size_t, std::size_t> sizes;
    std::array<std::size_t, 5> gaps{};  // < 3 ms, 3-10, 10-20, 20-40, >= 40
    Clock::time_point first{}, last{};

    void add(std::size_t size, Clock::time_point at) {
        if (count++ == 0) {
            first = at;
        } else {
            const double ms = std::chrono::duration<double, std::milli>(at - last).count();
            ++gaps[ms < 3 ? 0 : ms < 10 ? 1 : ms < 20 ? 2 : ms < 40 ? 3 : 4];
        }
        last = at;
        ++sizes[size];
    }

    [[nodiscard]] double seconds() const { return std::chrono::duration<double>(last - first).count(); }

    void print(const char* what) const {
        const double span = seconds();
        std::printf("%-12s %zu (%.1f/s)\nSizes       ", what, count, span > 0 ? static_cast<double>(count) / span : 0.0);
        for (const auto& [size, n] : sizes) {
            std::printf(" %zu B x%zu", size, n);
        }
        std::printf("\nGaps         <3 ms x%zu, 3-10 x%zu, 10-20 x%zu, 20-40 x%zu, >=40 x%zu\n", gaps[0], gaps[1], gaps[2],
                    gaps[3], gaps[4]);
    }
};

// Scan (this PC or SYNC), connect without starting the input channel, run the BLE start-up.
// `align_others`: ask the other Bluetooth LE links for 15 ms too (fewer lost connection events).
struct Listening {
    std::unique_ptr<ble_win::BleTransport> ble;
    std::unique_ptr<ble_win::LinkAlignment> alignment;
};

// Start-up sent after connecting: the console's sequence (full), player LEDs only (what
// jony25's tool sends), or nothing.
enum class InitMode { Full, Leds, None };

Listening connect_for_listening(double scan_seconds, bool align_others = false, bool low_latency = true,
                                InitMode init_mode = InitMode::Full,
                                ble_win::InputChannel channel = ble_win::InputChannel::Pro09) {
    std::string error;
    const auto adapter = ble_win::default_adapter(error);
    if (!adapter) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return {};
    }
    install_stop_requests();
    std::printf("Scanning     up to %.0f s (Enter to cancel): press a button (paired with this PC) or SYNC\n",
                scan_seconds);
    std::fflush(stdout);
    const auto found = ble_win::scan_for_controller(std::chrono::milliseconds(static_cast<long long>(scan_seconds * 1000)),
                                                    adapter->address, error, [] { return stop_requested(); });
    if (!found) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return {};
    }
    Listening out;
    out.ble = ble_win::connect_ble_transport(found->address, channel, error);
    if (!out.ble) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return {};
    }
    std::printf("Controller   %s, RSSI %d dBm\n", format_address(found->address).c_str(), found->rssi_dbm);
    if (init_mode == InitMode::Full) {
        const auto init = transport::initialize_ble(*out.ble, proto::kPlayerLedPatterns[0]);
        std::printf("Init         console sequence, %zu/%zu commands answered\n", init.answered, init.sent);
    } else if (init_mode == InitMode::Leds) {
        const auto leds = proto::make_player_leds(proto::Transport::Bluetooth, proto::kPlayerLedPatterns[0]);
        const auto answer = out.ble->command(leds.view(), transport::kDefaultCommandTimeoutMs);
        std::printf("Init         player LEDs only, %s\n", answer ? "answered" : "no answer");
    } else {
        std::printf("Init         none\n");
    }
    if (low_latency) {
        (void)out.ble->request_low_latency();
    }
    if (align_others) {
        out.alignment = ble_win::align_other_links(found->address, error);
        std::printf("Align        %zu other link(s) asked for 15 ms%s\n",
                    out.alignment ? out.alignment->aligned_count() : 0,
                    error.empty() ? "" : ("  (" + error + ")").c_str());
        std::this_thread::sleep_for(2s);
    }
    return out;
}

// Prints every change of the connection interval while waiting. `rediscover_ms` > 0: an
// uncached service discovery that often (experiment, see BleTransport::rediscover_services).
void wait_while_connected(ble_win::BleTransport& ble, double seconds, int rediscover_ms = 0) {
    const auto start = Clock::now();
    auto next_discovery = start;
    const auto end = start + std::chrono::milliseconds(static_cast<long long>(seconds * 1000));
    std::optional<double> shown;
    auto next_check = start;
    while (Clock::now() < end && !stop_requested() && ble.connected()) {
        if (Clock::now() >= next_check) {
            next_check += 250ms;
            const auto interval = ble.connection_interval_ms();
            if (interval && (!shown || std::abs(*interval - *shown) > 0.01)) {
                std::printf("Interval     %5.2f s: %.2f ms\n", std::chrono::duration<double>(Clock::now() - start).count(),
                            *interval);
                std::fflush(stdout);
                shown = interval;
            }
        }
        if (rediscover_ms > 0 && Clock::now() >= next_discovery) {
            next_discovery = Clock::now() + std::chrono::milliseconds(rediscover_ms);
            (void)ble.rediscover_services();
        }
        std::this_thread::sleep_for(50ms);
    }
}

}  // namespace

// Records the headset microphone over Bluetooth: listens to the headset report (...c0f9),
// pairs the chunks into Opus packets and writes them to a file, one 2-byte little-endian length
// then the packet; a zero length marks a packet the controller skipped (20 ms to conceal).
// tools/audio/mic_to_wav.py decodes the file.
int cmd_mic_ble(int argc, char** argv) {
    double scan_seconds = 120, seconds = 10;
    std::string out_path = "mic.opusraw";
    std::optional<std::array<std::uint8_t, 2>> rate = std::array<std::uint8_t, 2>{0x85, 0x00};
    bool align_others = false, low_latency = true, with_05 = false;
    int rediscover_ms = 0;
    InitMode init_mode = InitMode::Full;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--scan" && i + 1 < argc) {
            scan_seconds = std::atof(argv[++i]);
        } else if (arg == "--seconds" && i + 1 < argc) {
            seconds = std::atof(argv[++i]);
        } else if (arg == "--init" && i + 1 < argc) {
            const std::string_view mode = argv[++i];
            init_mode = mode == "leds" ? InitMode::Leds : mode == "none" ? InitMode::None : InitMode::Full;
        } else if (arg == "--with-05") {
            with_05 = true;
        } else if (arg == "--rediscover" && i + 1 < argc) {
            rediscover_ms = std::atoi(argv[++i]);
        } else if (arg == "--out" && i + 1 < argc) {
            out_path = argv[++i];
        } else if (arg == "--rate" && i + 1 < argc && parse_report_rate(argv[i + 1], rate)) {
            ++i;
        } else if (arg == "--align-others") {
            align_others = true;
        } else if (arg == "--no-low-latency") {
            low_latency = false;
        } else if (arg != "--ble") {
            std::fprintf(stderr, "Usage: pad2link-cli mic --ble [--seconds N] [--out FILE] [--rate 85|none|XXXX] [--align-others]\n"
                                 "                          [--no-low-latency] [--init full|leds|none] [--with-05] [--rediscover MS] [--scan N]\n");
            return 2;
        }
    }
    std::ofstream out(out_path, std::ios::binary);
    if (!out) {
        std::fprintf(stderr, "error: cannot create %s\n", out_path.c_str());
        return 1;
    }
    auto listening = connect_for_listening(scan_seconds, align_others, low_latency, init_mode,
                                           with_05 ? ble_win::InputChannel::Unified05 : ble_win::InputChannel::Pro09);
    auto& ble = listening.ble;
    if (!ble) {
        return 1;
    }
    // Optionally keep report 0x05 flowing too, as jony25's tool does.
    std::atomic<std::size_t> unified_reports{0};
    if (with_05 && !ble->start([&unified_reports](const transport::InputReport&) { ++unified_reports; })) {
        std::fprintf(stderr, "error: cannot start report 0x05: %s\n", ble->last_error().c_str());
        return 1;
    }

    struct Stats {
        StreamStats stream;
        std::size_t unparsed = 0, with_audio = 0, packets = 0, repeated_chunks = 0;
        std::map<std::uint8_t, std::size_t> states, tocs;
        std::array<std::uint8_t, proto::kHeadsetAudioChunkSize> last_chunk{};
        // Timeline: one record per 20 ms since the first packet; a missing packet becomes an
        // empty record, which the decoder conceals.
        std::size_t records = 0, missing = 0;
        Clock::time_point first_packet{};
        // Byte 0 counts the reports the controller produces: its steps show the reports it
        // skipped (step 1 = none).
        std::optional<std::uint8_t> last_counter;
        std::array<std::size_t, 6> counter_steps{};  // 0, 1, 2, 3, 4, >= 5
    } stats;
    std::mutex mutex;
    proto::MicAssembler assembler;
    const bool started = ble->listen(proto::gatt::kInputProHeadset, rate, [&](proto::ByteSpan bytes, Clock::time_point at) {
        std::lock_guard lock(mutex);
        stats.stream.add(bytes.size(), at);
        if (!bytes.empty()) {
            if (stats.last_counter) {
                const auto step = static_cast<std::uint8_t>(bytes[0] - *stats.last_counter);
                ++stats.counter_steps[std::min<std::size_t>(step, 5)];
            }
            stats.last_counter = bytes[0];
        }
        const auto parsed = proto::parse_pro_headset_report(bytes);
        if (!parsed) {
            ++stats.unparsed;
            return;
        }
        ++stats.states[parsed->state.headset_state];
        if (parsed->audio_length == proto::kHeadsetAudioChunkSize) {
            ++stats.with_audio;
            if (parsed->audio == stats.last_chunk) {
                ++stats.repeated_chunks;
            }
            stats.last_chunk = parsed->audio;
        }
        if (const auto packet = assembler.feed(*parsed)) {
            ++stats.packets;
            ++stats.tocs[packet->front()];
            if (stats.records == 0) {
                stats.first_packet = at;
            }
            // Behind real time by more than 1.5 packets: the controller skipped some.
            const double due = std::chrono::duration<double, std::milli>(at - stats.first_packet).count() / 20.0;
            const std::uint8_t empty[2] = {0, 0};
            while (due - static_cast<double>(stats.records) > 1.5) {
                out.write(reinterpret_cast<const char*>(empty), sizeof(empty));
                ++stats.records;
                ++stats.missing;
            }
            const std::uint8_t length[2] = {static_cast<std::uint8_t>(packet->size() & 0xFF),
                                            static_cast<std::uint8_t>(packet->size() >> 8)};
            out.write(reinterpret_cast<const char*>(length), sizeof(length));
            out.write(reinterpret_cast<const char*>(packet->data()), static_cast<std::streamsize>(packet->size()));
            ++stats.records;
        }
    });
    if (!started) {
        std::fprintf(stderr, "error: %s\n", ble->last_error().c_str());
        return 1;
    }
    std::printf("Recording    %.0f s into %s, report rate %s: speak into the headset microphone (Enter to stop)\n",
                seconds, out_path.c_str(), rate_text(rate).c_str());
    std::fflush(stdout);
    wait_while_connected(*ble, seconds, rediscover_ms);
    ble->stop_listening();
    std::lock_guard lock(mutex);
    out.close();
    stats.stream.print("Reports");
    const auto& c = stats.counter_steps;
    std::printf("Counter      steps 0 x%zu, 1 x%zu, 2 x%zu, 3 x%zu, 4 x%zu, >=5 x%zu  (1 = no report skipped)\n", c[0], c[1],
                c[2], c[3], c[4], c[5]);
    if (with_05) {
        std::printf("Report 0x05  %zu received alongside\n", unified_reports.load());
    }
    std::printf("Audio        %zu unparsed, %zu with an audio chunk, %zu chunk(s) identical to the previous\nStates      ",
                stats.unparsed, stats.with_audio, stats.repeated_chunks);
    for (const auto& [state, count] : stats.states) {
        std::printf(" 0x%02X x%zu", state, count);
    }
    const double span = stats.stream.seconds();
    std::printf("\nPackets      %zu Opus packets (%.1f/s, 50/s expected), %zu orphan first half(s), %zu missing (to conceal)\nTOC         ",
                stats.packets, span > 0 ? static_cast<double>(stats.packets) / span : 0.0, assembler.orphans(),
                stats.missing);
    for (const auto& [toc, count] : stats.tocs) {
        std::printf(" 0x%02X x%zu", toc, count);
    }
    std::printf("\n");
    if (const auto interval = ble->connection_interval_ms()) {
        std::printf("Link         connection interval %.2f ms\n", *interval);
    }
    return 0;
}

// Diagnostics: listens to one characteristic of the controller service and reports what
// arrives (rate, sizes, gaps, first notifications).
int cmd_notify_ble(int argc, char** argv) {
    double scan_seconds = 120, seconds = 10;
    std::optional<std::array<std::uint8_t, 2>> rate;
    std::string uuid;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--scan" && i + 1 < argc) {
            scan_seconds = std::atof(argv[++i]);
        } else if (arg == "--seconds" && i + 1 < argc) {
            seconds = std::atof(argv[++i]);
        } else if (arg == "--rate" && i + 1 < argc && parse_report_rate(argv[i + 1], rate)) {
            ++i;
        } else if (arg != "--ble" && uuid.empty() && arg.size() == 36) {
            uuid = arg;
        } else if (arg != "--ble") {
            uuid.clear();
            break;
        }
    }
    if (uuid.empty()) {
        std::fprintf(stderr, "Usage: pad2link-cli notify --ble <characteristic uuid> [--seconds N] [--rate 85|none|XXXX] [--scan N]\n");
        return 2;
    }
    auto listening = connect_for_listening(scan_seconds);
    auto& ble = listening.ble;
    if (!ble) {
        return 1;
    }
    StreamStats stats;
    std::vector<std::vector<std::uint8_t>> samples;
    std::mutex mutex;
    if (!ble->listen(uuid, rate, [&](proto::ByteSpan bytes, Clock::time_point at) {
            std::lock_guard lock(mutex);
            stats.add(bytes.size(), at);
            if (samples.size() < 4) {
                samples.emplace_back(bytes.begin(), bytes.end());
            }
        })) {
        std::fprintf(stderr, "error: %s\n", ble->last_error().c_str());
        return 1;
    }
    std::printf("Listening    %.0f s to %s, report rate %s (Enter to stop)\n", seconds, uuid.c_str(),
                rate_text(rate).c_str());
    std::fflush(stdout);
    wait_while_connected(*ble, seconds);
    ble->stop_listening();
    std::lock_guard lock(mutex);
    stats.print("Notifications");
    for (const auto& s : samples) {
        std::printf("Sample      ");
        for (const auto b : s) {
            std::printf(" %02x", b);
        }
        std::printf("\n");
    }
    return 0;
}

// --- pad2link-cli headset-probe --ble -----------------------------------------------------
// Research on the headset OUTPUT over Bluetooth: plays a plan of writes built by
// tools/audio/headset_probe_plan.py (candidate formats, one tone frequency each) while recording
// the headset microphone, which hears its own earpiece. tools/audio/headset_probe_analyze.py
// then looks for each frequency. Writes only to the two candidate output characteristics.

int cmd_headset_probe(int argc, char** argv) {
    double scan_seconds = 120;
    std::string plan_path, out_path = "headset-mic.opusraw", watch;
    bool audio_setup = false;
    std::size_t from = 0;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--audio-setup") {
            audio_setup = true;
        } else if (arg == "--watch" && i + 1 < argc) {
            watch = argv[++i];
        } else if (arg == "--from" && i + 1 < argc) {
            from = static_cast<std::size_t>(std::atoi(argv[++i]));
        } else if (arg == "--plan" && i + 1 < argc) {
            plan_path = argv[++i];
        } else if (arg == "--out" && i + 1 < argc) {
            out_path = argv[++i];
        } else if (arg == "--scan" && i + 1 < argc) {
            scan_seconds = std::atof(argv[++i]);
        } else if (arg != "--ble") {
            plan_path.clear();
            break;
        }
    }
    if (plan_path.empty()) {
        std::fprintf(stderr, "Usage: pad2link-cli headset-probe --ble --plan FILE [--out FILE] [--audio-setup] [--watch 7fde|d3bd]\n"
                             "                                   [--from VARIANT] [--scan N]\n");
        return 2;
    }
    const std::map<std::string, const char*, std::less<>> watchable = {{"7fde", proto::gatt::kUnknownInput},
                                                                        {"d3bd", proto::gatt::kUnknownNotify}};
    if (!watch.empty() && watchable.find(watch) == watchable.end()) {
        std::fprintf(stderr, "error: --watch accepts 7fde or d3bd\n");
        return 2;
    }
    // b380: the transport only accepts it with an all-zero command header (no command).
    const std::map<std::string, const char*, std::less<>> allowed = {{"2b06", proto::gatt::kHeadsetOutput},
                                                                      {"7fdf", proto::gatt::kUnknownOutput},
                                                                      {"b380", proto::gatt::kUnknownAndCommand}};
    struct PlannedWrite {
        long long ms;
        const char* uuid;  // nullptr: a controller command (`command`, `sub`, `data` = payload)
        std::vector<std::uint8_t> data;
        std::uint8_t command = 0, sub = 0;
    };
    // Only the console's two audio-related commands may appear in a plan (C lines).
    const auto plan_command_allowed = [](std::uint8_t command) { return command == 0x17 || command == 0x18; };
    std::vector<PlannedWrite> writes;
    std::vector<std::pair<long long, std::string>> variants;
    long long end_ms = 0;
    std::ifstream plan(plan_path);
    if (!plan) {
        std::fprintf(stderr, "error: cannot read %s\n", plan_path.c_str());
        return 1;
    }
    for (std::string line; std::getline(plan, line);) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.size() < 3 || line[0] == '#') {
            continue;
        }
        const auto space = line.find(' ', 2);
        const long long ms = std::atoll(line.c_str() + 2);
        if (line[0] == 'V' && space != std::string::npos) {
            variants.emplace_back(ms, line.substr(space + 1));
        } else if (line[0] == 'E') {
            end_ms = ms;
        } else if (line[0] == 'C' && space != std::string::npos) {
            // C <ms> <command hex> <subcommand hex> [<payload hex>]
            unsigned command = 0x100, sub = 0x100;
            std::string payload;
            std::istringstream fields(line.substr(space + 1));
            fields >> std::hex >> command >> sub >> payload;
            if (command > 0xFF || sub > 0xFF || !plan_command_allowed(static_cast<std::uint8_t>(command))) {
                std::fprintf(stderr, "error: plan command '%s' is not allowed\n", line.c_str());
                return 1;
            }
            PlannedWrite w{ms, nullptr, {}, static_cast<std::uint8_t>(command), static_cast<std::uint8_t>(sub)};
            for (std::size_t i = 0; i + 1 < payload.size(); i += 2) {
                const int high = hex_value(payload[i]), low = hex_value(payload[i + 1]);
                if (high < 0 || low < 0) {
                    std::fprintf(stderr, "error: bad hex in the plan\n");
                    return 1;
                }
                w.data.push_back(static_cast<std::uint8_t>((high << 4) | low));
            }
            writes.push_back(std::move(w));
        } else if (line[0] == 'W' && space != std::string::npos) {
            const auto second = line.find(' ', space + 1);
            const auto name = line.substr(space + 1, second - space - 1);
            const auto it = allowed.find(name);
            if (it == allowed.end() || second == std::string::npos) {
                std::fprintf(stderr, "error: plan writes to '%s', which is not an allowed characteristic\n", name.c_str());
                return 1;
            }
            PlannedWrite w{ms, it->second, {}};
            const std::string hex = line.substr(second + 1);
            for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
                const int high = hex_value(hex[i]), low = hex_value(hex[i + 1]);
                if (high < 0 || low < 0) {
                    std::fprintf(stderr, "error: bad hex in the plan\n");
                    return 1;
                }
                w.data.push_back(static_cast<std::uint8_t>((high << 4) | low));
            }
            writes.push_back(std::move(w));
        }
    }
    // --from N: start at variant N (after a disconnection), keeping the 1 s lead-in.
    if (from > 0 && from < variants.size()) {
        const long long shift = variants[from].first - 1000;
        std::erase_if(writes, [&](const PlannedWrite& w) { return w.ms < variants[from].first; });
        for (auto& w : writes) {
            w.ms -= shift;
        }
        variants.erase(variants.begin(), variants.begin() + static_cast<std::ptrdiff_t>(from));
        for (auto& v : variants) {
            v.first -= shift;
        }
        end_ms -= shift;
    }
    std::printf("Plan         %zu variants, %zu writes, %.1f s\n", variants.size(), writes.size(), end_ms / 1000.0);
    std::ofstream out(out_path, std::ios::binary);
    if (!out) {
        std::fprintf(stderr, "error: cannot create %s\n", out_path.c_str());
        return 1;
    }
    // Fast link: no ThroughputOptimized request (15 ms), other links aligned on 15 ms.
    // With --watch, the microphone comes through the input channel and the watched
    // characteristic through the extra listener.
    auto listening = connect_for_listening(scan_seconds, true, false, InitMode::Full,
                                           watch.empty() ? ble_win::InputChannel::Pro09 : ble_win::InputChannel::ProHeadset09);
    auto& ble = listening.ble;
    if (!ble) {
        return 1;
    }

    if (audio_setup) {
        // The console's own audio-related traffic, with its own data (ndeadly's captures).
        const std::array<std::uint8_t, 2> enable = {0x01, 0x00};
        std::printf("Setup        01 00 -> ...d282: %s\n",
                    ble->write_characteristic(proto::gatt::kSystemWrite, proto::ByteSpan(enable.data(), enable.size()), true)
                        ? "ok"
                        : ble->last_error().c_str());
        const auto send = [&ble](const char* what, std::uint8_t cmd, std::uint8_t sub, std::vector<std::uint8_t> payload) {
            const auto request =
                proto::make_command(cmd, sub, proto::Transport::Bluetooth, proto::ByteSpan(payload.data(), payload.size()));
            if (!request.ok() || !proto::check_host_command(request.view()).allowed()) {
                std::printf("Setup        %-34s refused\n", what);
                return;
            }
            const auto answer = ble->command(request.view(), transport::kDefaultCommandTimeoutMs);
            std::printf("Setup        %-34s", what);
            if (!answer) {
                std::printf(" no answer\n");
                return;
            }
            for (const auto b : *answer) {
                std::printf(" %02x", b);
            }
            std::printf("\n");
        };
        send("18/01 (query)", 0x18, 0x01, {});
        send("0C/01 feature info, bits 3 and 6", 0x0C, 0x01, {0x48, 0x00, 0x00, 0x00});
        send("17/02 48000 Hz, 2, 240", 0x17, 0x02, {0x80, 0xBB, 0x00, 0x00, 0x02, 0xF0, 0x00});
        send("18/03 07", 0x18, 0x03, {0x07});
        std::fflush(stdout);
    }

    std::mutex mutex;
    proto::MicAssembler assembler;
    std::optional<Clock::time_point> plan_start;
    std::size_t records = 0, packets = 0, reports = 0;
    std::map<std::uint8_t, std::size_t> states;
    const auto write_record = [&out](const std::uint8_t* data, std::size_t size) {
        const std::uint8_t length[2] = {static_cast<std::uint8_t>(size & 0xFF), static_cast<std::uint8_t>(size >> 8)};
        out.write(reinterpret_cast<const char*>(length), sizeof(length));
        out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    };
    const auto on_microphone = [&](proto::ByteSpan bytes, Clock::time_point at) {
        std::lock_guard lock(mutex);
        ++reports;
        const auto parsed = proto::parse_pro_headset_report(bytes);
        if (!parsed) {
            return;
        }
        ++states[parsed->state.headset_state];
        const auto packet = assembler.feed(*parsed);
        if (!packet || !plan_start || at < *plan_start) {
            return;
        }
        // Timeline anchored on the plan start: one record per 20 ms.
        const double due = std::chrono::duration<double, std::milli>(at - *plan_start).count() / 20.0;
        while (due - static_cast<double>(records) > 1.5) {
            write_record(nullptr, 0);
            ++records;
        }
        write_record(packet->data(), packet->size());
        ++records;
        ++packets;
    };
    std::size_t watched = 0;
    bool listening_ok = false;
    if (watch.empty()) {
        listening_ok = ble->listen(proto::gatt::kInputProHeadset, std::array<std::uint8_t, 2>{0x85, 0x00}, on_microphone);
    } else {
        listening_ok = ble->start([&](const transport::InputReport& r) { on_microphone(r.bytes, r.received); }) &&
                       ble->listen(watchable.at(watch), std::nullopt, [&](proto::ByteSpan bytes, Clock::time_point at) {
                           std::lock_guard lock(mutex);
                           if (++watched <= 20) {
                               const double t = plan_start ? std::chrono::duration<double>(at - *plan_start).count() : 0.0;
                               std::printf("%7.3f s    %s notify %zu B:", t, watch.c_str(), bytes.size());
                               for (std::size_t i = 0; i < std::min<std::size_t>(bytes.size(), 40); ++i) {
                                   std::printf(" %02x", bytes[i]);
                               }
                               std::printf("\n");
                               std::fflush(stdout);
                           }
                       });
    }
    if (!listening_ok) {
        std::fprintf(stderr, "error: %s\n", ble->last_error().c_str());
        return 1;
    }
    std::printf("Probe        keep the earpiece against the microphone; Enter to stop\n");
    std::fflush(stdout);
    std::this_thread::sleep_for(500ms);
    timeBeginPeriod(1);
    const auto start = Clock::now();
    {
        std::lock_guard lock(mutex);
        plan_start = start;
    }
    std::size_t ok = 0, failed = 0, next_variant = 0, index = 0;
    std::string first_error;
    for (const auto& w : writes) {
        if (!ble->connected()) {
            std::printf("%7.3f s    DISCONNECTED (after write %zu of %zu, during: %s)\n",
                        std::chrono::duration<double>(Clock::now() - start).count(), index, writes.size(),
                        next_variant > 0 ? variants[next_variant - 1].second.c_str() : "start");
            break;
        }
        if (stop_requested()) {
            break;
        }
        ++index;
        std::this_thread::sleep_until(start + std::chrono::milliseconds(w.ms));
        while (next_variant < variants.size() && variants[next_variant].first <= w.ms) {
            std::printf("%7.1f s    %s\n", variants[next_variant].first / 1000.0, variants[next_variant].second.c_str());
            std::fflush(stdout);
            ++next_variant;
        }
        if (!w.uuid) {
            const auto request = proto::make_command(w.command, w.sub, proto::Transport::Bluetooth,
                                                     proto::ByteSpan(w.data.data(), w.data.size()));
            if (!request.ok() || !proto::check_host_command(request.view()).allowed()) {
                std::printf("           command %02X/%02X refused\n", w.command, w.sub);
                continue;
            }
            const auto answer = ble->command(request.view(), 300);
            std::printf("           command %02X/%02X ->", w.command, w.sub);
            if (answer) {
                for (const auto b : *answer) {
                    std::printf(" %02x", b);
                }
            } else {
                std::printf(" no answer");
            }
            std::printf("\n");
            std::fflush(stdout);
            continue;
        }
        if (ble->write_characteristic(w.uuid, proto::ByteSpan(w.data.data(), w.data.size()))) {
            ++ok;
        } else {
            ++failed;
            if (first_error.empty()) {
                first_error = ble->last_error();
            }
        }
    }
    while (Clock::now() < start + std::chrono::milliseconds(end_ms) && ble->connected() && !stop_requested()) {
        std::this_thread::sleep_for(50ms);
    }
    timeEndPeriod(1);
    ble->stop_listening();
    ble->stop();
    std::lock_guard lock(mutex);
    out.close();
    std::printf("Writes       %zu accepted, %zu failed%s%s\n", ok, failed, first_error.empty() ? "" : ", first error: ",
                first_error.c_str());
    std::printf("Microphone   %zu reports, %zu Opus packets on the plan timeline (%zu records) -> %s\nStates      ",
                reports, packets, records, out_path.c_str());
    for (const auto& [state, count] : states) {
        std::printf(" 0x%02X x%zu", state, count);
    }
    std::printf("\n");
    if (!watch.empty()) {
        std::printf("Watched      %zu notification(s) on %s\n", watched, watch.c_str());
    }
    std::printf("Link         %s\n", ble->connected() ? "still connected" : "DISCONNECTED");
    return 0;
}

// --- pad2link-cli report-scan --ble -----------------------------------------------------
// Research: where does the command header sit in a combined report? For each offset, sends the
// read-only command 10/01 (firmware info) after that many bytes (report ID 00 + zeros), padded
// with zeros to a fixed length, on ...b379 (known: 0x21) or ...b380 (unknown). The offsets that
// get an answer locate the header, hence the size of the block before it.

int cmd_report_scan(int argc, char** argv) {
    double scan_seconds = 120;
    std::string which = "b380";
    std::size_t max_offset = 0x90;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--char" && i + 1 < argc) {
            which = argv[++i];
        } else if (arg == "--max" && i + 1 < argc) {
            max_offset = std::strtoul(argv[++i], nullptr, 0);
        } else if (arg == "--scan" && i + 1 < argc) {
            scan_seconds = std::atof(argv[++i]);
        } else if (arg != "--ble") {
            which.clear();
            break;
        }
    }
    const char* uuid = which == "b379" ? proto::gatt::kRumbleAndCommand
                       : which == "b380" ? proto::gatt::kUnknownAndCommand
                                         : nullptr;
    if (!uuid || max_offset < 1 || max_offset > 0x180) {
        std::fprintf(stderr, "Usage: pad2link-cli report-scan --ble [--char b379|b380] [--max OFFSET] [--scan N]\n");
        return 2;
    }
    auto listening = connect_for_listening(scan_seconds, false, false);
    auto& ble = listening.ble;
    if (!ble) {
        return 1;
    }
    const auto request = proto::make_firmware_info(proto::Transport::Bluetooth);  // 10/01, read-only
    const std::size_t total = max_offset + request.size;  // same length for every offset
    std::printf("Scanning     %s, command 10/01 at offsets 1..0x%zX, reports of %zu bytes\n", which.c_str(), max_offset, total);
    std::fflush(stdout);
    std::vector<std::size_t> answered;
    for (std::size_t offset = 1; offset <= max_offset && ble->connected() && !stop_requested(); ++offset) {
        std::vector<std::uint8_t> prefix(offset, 0x00);
        const auto answer = ble->command_through(uuid, proto::ByteSpan(prefix.data(), prefix.size()), request.view(),
                                                 total - offset - request.size, 250);
        if (answer) {
            answered.push_back(offset);
            std::printf("  offset 0x%02zX (%zu): answered:", offset, offset);
            for (std::size_t i = 0; i < std::min<std::size_t>(answer->size(), 24); ++i) {
                std::printf(" %02x", (*answer)[i]);
            }
            std::printf("\n");
            std::fflush(stdout);
        }
    }
    std::printf("Answered     %zu offset(s)%s\n", answered.size(), ble->connected() ? "" : "  (DISCONNECTED during the scan)");
    return 0;
}

// --- pad2link-cli flash-read --------------------------------------------------------------
// Research: reads a range of the controller's flash (command 02/01, read-only) into a file, for
// example the DSP firmware (0x175000-0x1F9FFF, unencrypted per ndeadly). Refuses the private
// ranges: factory data (serial number) and pairing (keys).

int cmd_flash_read(int argc, char** argv) {
    bool usb = false, ble = false;
    std::uint32_t start = 0, length = 0;
    std::string out_path;
    double scan_seconds = 120;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--usb") {
            usb = true;
        } else if (arg == "--ble") {
            ble = true;
        } else if (arg == "--start" && i + 1 < argc) {
            start = static_cast<std::uint32_t>(std::strtoul(argv[++i], nullptr, 0));
        } else if (arg == "--length" && i + 1 < argc) {
            length = static_cast<std::uint32_t>(std::strtoul(argv[++i], nullptr, 0));
        } else if (arg == "--out" && i + 1 < argc) {
            out_path = argv[++i];
        } else if (arg == "--scan" && i + 1 < argc) {
            scan_seconds = std::atof(argv[++i]);
        } else {
            usb = ble = false;
            break;
        }
    }
    if (usb == ble || length == 0 || out_path.empty()) {
        std::fprintf(stderr, "Usage: pad2link-cli flash-read --usb|--ble --start ADDR --length N --out FILE [--scan N]\n");
        return 2;
    }
    const std::uint64_t end = std::uint64_t{start} + length;
    const std::pair<std::uint32_t, std::uint32_t> privates[] = {{0x13000, 0x15000}, {0x1FA000, 0x1FB000}};
    for (const auto& [from, to] : privates) {
        if (start < to && end > from) {
            std::fprintf(stderr, "error: 0x%06X-0x%06X is private (serial number or pairing keys): not read\n", from,
                         to - 1);
            return 1;
        }
    }
    if (end > 0x200000) {
        std::fprintf(stderr, "error: the flash is 2 MB (0x200000)\n");
        return 1;
    }
    std::unique_ptr<transport::Transport> t;
    std::string error;
    if (usb) {
        const auto controllers = usb_win::enumerate_controllers();
        if (controllers.empty()) {
            std::fprintf(stderr, "No Switch 2 Pro Controller found over USB (057E:2069).\n");
            return 1;
        }
        auto u = usb_win::open_usb_transport(controllers.front(), error);
        if (!u || !u->acquire_commands()) {
            std::fprintf(stderr, "error: %s\n", u ? u->last_error().c_str() : error.c_str());
            return 1;
        }
        t = std::move(u);
    } else {
        auto listening = connect_for_listening(scan_seconds, false, true, InitMode::None);
        if (!listening.ble) {
            return 1;
        }
        t = std::move(listening.ble);
    }
    const std::size_t blocks = (length + proto::flash::kBlockSize - 1) / proto::flash::kBlockSize;
    std::printf("Reading      0x%06X-0x%06X (%zu blocks of 0x40)\n", start, static_cast<unsigned>(end - 1), blocks);
    std::fflush(stdout);
    const auto started = Clock::now();
    const auto data = transport::read_flash(*t, start, blocks, [&](std::size_t done) {
        if (done % 1024 == 0 || done == blocks) {
            std::printf("             %zu / %zu blocks (%.0f s)\n", done, blocks,
                        std::chrono::duration<double>(Clock::now() - started).count());
            std::fflush(stdout);
        }
    });
    if (!data) {
        std::fprintf(stderr, "error: no block answered (%s)\n", t->last_error().c_str());
        return 1;
    }
    std::ofstream out(out_path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data->data()), static_cast<std::streamsize>(std::min<std::size_t>(data->size(), length)));
    std::printf("Saved        %zu bytes -> %s%s\n", std::min<std::size_t>(data->size(), length), out_path.c_str(),
                data->size() < length ? "  (stopped early: a block was not answered)" : "");
    if (usb) {
        t->release_commands();
    }
    return 0;
}

// --- pad2link-cli info -----------------------------------------------------------------

namespace {

// Waits up to `timeout` for a decoded report with `report_id` newer than `after`.
std::optional<proto::InputState> wait_report(Monitor& monitor, std::uint8_t report_id, std::size_t after,
                                             std::chrono::milliseconds timeout) {
    const auto end = Clock::now() + timeout;
    while (Clock::now() < end) {
        {
            std::lock_guard lock(monitor.mutex);
            if (monitor.count > after && monitor.latest && monitor.latest->report_id == report_id) {
                return monitor.latest;
            }
        }
        std::this_thread::sleep_for(5ms);
    }
    return std::nullopt;
}

const char* headset_text(std::uint8_t state) {
    return proto::headset_has_microphone(state) ? "headset with microphone"
           : proto::headset_connected(state)    ? "headphones"
                                                : "none";
}

void print_pairing_zone(const std::vector<std::uint8_t>& zone, std::uint64_t this_pc, bool raw) {
    if (const auto parsed = proto::parse_pairing_zone(zone)) {
        if (parsed->host_count == 0) {
            std::printf("Paired hosts none\n");
        }
        for (std::size_t h = 0; h < parsed->host_count; ++h) {
            const auto& host = parsed->hosts[h];
            const std::uint64_t address = proto::to_u64(host.address);
            std::printf("%s %s%s%s\n", h == 0 ? "Paired hosts" : "            ", format_address(address).c_str(),
                        host.address_count > 1 ? " (+ secondary address, console)" : "",
                        address == this_pc ? " (this PC)" : "");
        }
        if (this_pc != 0 && !parsed->knows(proto::from_u64(this_pc))) {
            std::printf("             this PC is not paired: connect with SYNC, or `pair --ble` (replaces the host above)\n");
        }
    } else {
        std::printf("Paired hosts unreadable (zone truncated, %zu bytes)\n", zone.size());
    }
    if (raw) {
        std::printf("Pairing zone 0x%06X, %zu bytes:\n", proto::flash::kPairingInfo, zone.size());
        for (std::size_t line = 0; line < zone.size(); line += 16) {
            std::printf("  %04zX ", line);
            for (std::size_t i = line; i < std::min(line + 16, zone.size()); ++i) {
                std::printf(" %02x", zone[i]);
            }
            std::printf("\n");
        }
    }
}

void print_info(transport::Transport& t, Monitor& monitor, const transport::DeviceInfo& info, bool show_serial,
                bool raw_pairing, std::uint64_t this_pc) {
    if (info.firmware) {
        const auto& f = *info.firmware;
        std::printf("Type         %s\n", controller_type_name(f.controller_type));
        std::printf("Firmware     %s%s%s, Bluetooth patch %s\n", version_text(f.firmware).c_str(),
                    f.dsp ? ", DSP " : "", f.dsp ? version_text(*f.dsp).c_str() : "",
                    version_text(f.bluetooth_patch).c_str());
        std::printf("Audio (BLE)  %s\n", f.supports_bluetooth_headset() ? "supported by this firmware (>= 2.0.0)"
                                                                         : "not supported (firmware < 2.0.0)");
    }
    if (info.serial) {
        std::printf("Serial       %s%s\n", masked_serial(*info.serial, show_serial).c_str(),
                    show_serial ? "" : "  (--show-serial to show it)");
    }
    const std::size_t before = monitor.reports();
    if (const auto pro = wait_report(monitor, proto::report_id::kPro, before, 1500ms)) {
        if (pro->power) {
            std::printf("Battery      level %u/9%s%s\n", pro->power->battery_level,
                        pro->power->charging ? ", charging" : "", pro->power->external_power ? ", external power" : "");
        }
        std::printf("Headset      %s (state 0x%02X)\n", headset_text(pro->headset_state), pro->headset_state);
    }
    if (t.switch_input_report(proto::report_id::kUnified)) {
        const std::size_t now = monitor.reports();
        if (const auto unified = wait_report(monitor, proto::report_id::kUnified, now, 1500ms)) {
            if (unified->battery_mv) {
                std::printf("Voltage      %u mV\n", *unified->battery_mv);
            }
        }
        (void)t.switch_input_report(proto::report_id::kPro);  // back to the DirectInput report
    }
    std::printf("Calibration  left stick %s, right stick %s, gyro bias %s, accel bias %s\n",
                info.left_stick ? (info.left_stick_user ? "user" : "factory") : "none",
                info.right_stick ? (info.right_stick_user ? "user" : "factory") : "none",
                info.gyro_bias ? "yes" : "no", info.accel_bias ? "yes" : "no");
    if (const auto zone = transport::read_pairing_zone(t, 8)) {
        print_pairing_zone(*zone, this_pc, raw_pairing);
    } else {
        std::printf("Paired hosts unreadable (%s)\n", t.last_error().c_str());
    }
}

}  // namespace

int cmd_info(int argc, char** argv) {
    bool usb = false, ble = false, show_serial = false, raw_pairing = false, any_host = false;
    double scan_seconds = 120;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--usb") {
            usb = true;
        } else if (arg == "--ble") {
            ble = true;
        } else if (arg == "--show-serial") {
            show_serial = true;
        } else if (arg == "--raw-pairing") {
            raw_pairing = true;
        } else if (arg == "--any-host") {
            any_host = true;
        } else if (arg == "--scan" && i + 1 < argc) {
            scan_seconds = std::atof(argv[++i]);
        } else {
            usb = ble = false;
            break;
        }
    }
    if (usb == ble) {
        std::fprintf(stderr, "Usage: pad2link-cli info --usb|--ble [--show-serial] [--raw-pairing] [--scan N] [--any-host]\n");
        return 2;
    }
    std::string error;
    std::uint64_t this_pc = 0;
    if (const auto adapter = ble_win::default_adapter(error)) {
        this_pc = adapter->address;
    }
    Monitor monitor;
    const auto on_report = [&monitor](const transport::InputReport& report) { monitor.on_report(report); };
    if (usb) {
        const auto controllers = usb_win::enumerate_controllers();
        if (controllers.empty()) {
            std::fprintf(stderr, "No Switch 2 Pro Controller found over USB (057E:2069).\n");
            return 1;
        }
        auto t = usb_win::open_usb_transport(controllers.front(), error);
        if (!t) {
            std::fprintf(stderr, "error: %s\n", error.c_str());
            return 1;
        }
        std::printf("Connection   USB, %s\n", narrow(controllers.front().device_instance).c_str());
        if (!t->acquire_commands()) {
            std::fprintf(stderr, "error: %s\n", t->last_error().c_str());
            return 1;
        }
        const auto info = transport::read_device_info(*t);
        (void)transport::initialize_usb(*t, proto::kPlayerLedPatterns[0]);
        t->start(on_report);
        print_info(*t, monitor, info, show_serial, raw_pairing, this_pc);
        t->stop();
        t->release_commands();
        return 0;
    }
    std::printf("This PC      %s\n", format_address(this_pc).c_str());
    install_stop_requests();
    std::printf("Scanning     up to %.0f s (Enter to cancel): press a button (%s) or SYNC\n", scan_seconds,
                any_host ? "paired with any host" : "paired with this PC");
    std::fflush(stdout);
    const auto found = ble_win::scan_for_controller(std::chrono::milliseconds(static_cast<long long>(scan_seconds * 1000)),
                                                    this_pc, error, [] { return stop_requested(); }, any_host);
    if (!found) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    if (const auto& host = found->advertisement.host) {
        const std::uint64_t target = proto::to_u64(*host);
        std::printf("Advertising  %s for %s%s", found->advertisement.wake ? "wake" : "reconnection",
                    format_address(target).c_str(), target == this_pc ? " (this PC)" : " (another host, --any-host)");
    } else {
        std::printf("Advertising  discovery (SYNC)");
    }
    std::printf(", %s\n", found->connectable ? (found->directed ? "connectable, directed" : "connectable, undirected")
                                             : "not connectable");
    auto t = ble_win::connect_ble_transport(found->address, ble_win::InputChannel::Pro09, error);
    if (!t) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::printf("Connection   Bluetooth, %s, RSSI %d dBm\n", format_address(found->address).c_str(), found->rssi_dbm);
    const auto info = transport::read_device_info(*t);
    (void)transport::initialize_ble(*t, proto::kPlayerLedPatterns[0]);
    t->request_low_latency();
    t->start(on_report);
    print_info(*t, monitor, info, show_serial, raw_pairing, this_pc);
    if (const auto interval = t->connection_interval_ms()) {
        std::printf("Link         connection interval %.2f ms\n", *interval);
    }
    t->stop();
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
    while (!stop_requested() && (seconds == 0 || elapsed() < seconds)) {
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
