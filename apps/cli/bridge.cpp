// pad2link-cli bridge --ble: connects the controller over Bluetooth, exports the virtual USB
// controller on 127.0.0.1, bridges them, and attaches the virtual controller with usbip-win2.
// Steam, SDL and DirectInput then see a Switch 2 Pro Controller plugged over USB, and Windows its
// headphones and microphone. The session itself (session_win::BleSession) is the daemon's.
// Windows only.
#include "bridge.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <string_view>

#include "pad2link/session_win/ble_session.hpp"
#include "stop.hpp"

namespace pad2link::cli {

namespace {

using Clock = std::chrono::steady_clock;

struct Options {
    session_win::BleSessionOptions session;
    double seconds = 0;  // 0 = until Enter
};

bool parse(int argc, char** argv, Options& o) {
    auto& s = o.session;
    s.scan_seconds = 120;
    s.reconnect = false;
    s.status_lines = true;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--ble") {
            continue;
        } else if (arg == "--scan" && i + 1 < argc) {
            s.scan_seconds = std::atof(argv[++i]);
        } else if (arg == "--seconds" && i + 1 < argc) {
            o.seconds = std::atof(argv[++i]);
        } else if (arg == "--port" && i + 1 < argc) {
            s.port = std::strtoul(argv[++i], nullptr, 10);
        } else if (arg == "--player" && i + 1 < argc) {
            s.player = std::atoi(argv[++i]);
        } else if (arg == "--no-attach") {
            s.attach = false;
        } else if (arg == "--align-others") {
            s.align_others = true;
        } else if (arg == "--low-latency") {
            s.low_latency = true;
        } else if (arg == "--no-low-latency") {
            s.low_latency = false;
        } else if (arg == "--reconnect") {
            s.reconnect = true;
        } else if (arg == "--headset-ready") {
            s.keep_headset_ready = true;
        } else if (arg == "--trace") {
            s.trace = true;
        } else if (arg == "--raw-y") {
            s.raw_y = true;
        } else if (arg == "--report" && i + 1 < argc) {
            s.pro_report = std::string_view(argv[++i]) != "05";
        } else {
            return false;
        }
    }
    return s.port > 0 && s.port <= 65535 && s.player >= 1 && s.player <= 8 && s.scan_seconds >= 0;
}

}  // namespace

int cmd_bridge_ble(int argc, char** argv) {
    Options options;
    if (!parse(argc, argv, options)) {
        std::fprintf(stderr,
                     "Usage: pad2link-cli bridge --ble [--scan N] [--seconds N] [--port N] [--player 1-8] [--report 05|09]\n"
                     "                             [--align-others] [--low-latency|--no-low-latency] [--reconnect] [--headset-ready]\n"
                     "                             [--raw-y] [--trace] [--no-attach]\n"
                     "  ThroughputOptimized (15 ms) is asked for only when the link is slower than 10 ms, unless forced.\n");
        return 2;
    }
    std::mutex print_mutex;
    const auto started = Clock::now();
    const auto elapsed = [&] { return std::chrono::duration<double>(Clock::now() - started).count(); };
    session_win::BleSession session(options.session);
    session.on_log([&](const std::string& message) {
        std::lock_guard lock(print_mutex);
        std::printf("%8.3f s  %s\n", elapsed(), message.c_str());
        std::fflush(stdout);
    });
    install_stop_requests();
    const bool ok = session.run([&] { return stop_requested() || (options.seconds > 0 && elapsed() >= options.seconds); });
    std::printf("%8.3f s  bridge stopped\n", elapsed());
    return ok ? 0 : 1;
}

}  // namespace pad2link::cli
