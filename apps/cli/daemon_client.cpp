// pad2link-cli daemon status|settings|set NAME 0|1|watch: the running daemon's status and
// settings, over its pipe (src/ipc), the way the UI reads and changes them; watch prints the
// input states it pushes (the UI's test page).
#include "daemon_client.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

#include "pad2link/ipc/pipe_win.hpp"
#include "pad2link/protocol/report.hpp"
#include "stop.hpp"

namespace pad2link::cli {

namespace {

// Once a second: the events received and the latest state, until Enter or `seconds`.
int watch(double seconds) {
    install_stop_requests();
    std::mutex mutex;
    ipc::Message latest;
    std::atomic<int> count{0};
    ipc::Watcher watcher;
    watcher.start([&](const ipc::Message& event) {
        std::lock_guard lock(mutex);
        latest = event;
        ++count;
    });
    std::printf("Watching     %s\n", seconds > 0 ? "(Enter to stop)" : "until Enter");
    const auto start = std::chrono::steady_clock::now();
    auto next = start + std::chrono::seconds(1);
    while (!stop_requested() && (seconds <= 0 || std::chrono::steady_clock::now() - start < std::chrono::duration<double>(seconds))) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        if (std::chrono::steady_clock::now() < next) {
            continue;
        }
        next += std::chrono::seconds(1);
        ipc::Message event;
        {
            std::lock_guard lock(mutex);
            event = latest;
        }
        const int n = count.exchange(0);
        if (!watcher.connected()) {
            std::printf("  daemon not reachable\n");
            continue;
        }
        std::string error;
        (void)ipc::request({{"command", "motion"}}, error, 500);  // like the test page: the motion too
        const auto value = [&](const char* key) { return ipc::get(event, key).value_or("-"); };
        const auto buttons = static_cast<std::uint32_t>(std::strtoul(value("buttons").c_str(), nullptr, 16));
        std::string names;
        for (std::uint32_t bit = 1; bit <= protocol::button::kC; bit <<= 1) {
            if ((buttons & bit) != 0) {
                names += std::string(" ") + protocol::button_name(bit);
            }
        }
        std::string motion;
        if (const auto gyro = ipc::get(event, "gyro")) {
            motion = "  gyro " + *gyro + "  accel " + value("accel");
        }
        std::printf("  %3d/s  %-9s report %s  L (%4s, %4s)  R (%4s, %4s)%s %s\n", n, value("link").c_str(),
                    value("report").c_str(), value("lx").c_str(), value("ly").c_str(), value("rx").c_str(),
                    value("ry").c_str(), motion.c_str(), names.c_str());
    }
    watcher.stop();
    return 0;
}

}  // namespace

int cmd_daemon(int argc, char** argv) {
    const auto usage = [] {
        std::fprintf(stderr, "Usage: pad2link-cli daemon status\n"
                             "       pad2link-cli daemon diagnostic\n"
                             "       pad2link-cli daemon settings\n"
                             "       pad2link-cli daemon set auto_audio_switch|keep_headset_ready|start_with_windows|auto_update|check_updates 0|1\n"
                             "       pad2link-cli daemon set language auto|fr|en\n"
                             "       pad2link-cli daemon set theme auto|dark|light\n"
                             "       pad2link-cli daemon set player 1-8\n"
                             "       pad2link-cli daemon set auto_off 0|5|10|15|30|60   (minutes; 0: never)\n"
                             "       pad2link-cli daemon identify|power_off|rumble_test\n"
                             "       pad2link-cli daemon pair [--force]|pair_cancel   (Nintendo pairing with this PC)\n"
                             "       pad2link-cli daemon fast_link|fast_link_off   (administrator prompt, then restart)\n"
                             "       pad2link-cli daemon update_check|update_install   (online updates)\n"
                             "       pad2link-cli daemon watch [--seconds N]   (the input states it pushes, with the motion)\n");
        return 2;
    };
    if (argc < 3) {
        return usage();
    }
    const std::string_view what = argv[2];
    if (what == "watch") {
        const bool timed = argc == 5 && std::string_view(argv[3]) == "--seconds";
        return argc == 3 || timed ? watch(timed ? std::strtod(argv[4], nullptr) : 0) : usage();
    }
    ipc::Message request;
    if ((what == "status" || what == "settings" || what == "diagnostic" || what == "identify" || what == "power_off" ||
         what == "rumble_test" || what == "pair" || what == "pair_cancel" || what == "fast_link" ||
         what == "fast_link_off" || what == "update_check" || what == "update_install") &&
        argc == 3) {
        request = {{"command", std::string(what)}};
    } else if (what == "pair" && argc == 4 && std::string_view(argv[3]) == "--force") {
        request = {{"command", "pair"}, {"force", "1"}};  // diagnostics: a new key even when paired here
    } else if (what == "set" && argc == 5) {
        request = {{"command", "set"}, {"name", argv[3]}, {"value", argv[4]}};
    } else {
        return usage();
    }
    std::string error;
    const auto reply = ipc::request(request, error);
    if (!reply) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    if (ipc::get(*reply, "ok") != "1") {
        std::fprintf(stderr, "error: %s\n", ipc::get(*reply, "error").value_or("refused").c_str());
        return 1;
    }
    for (const auto& [key, value] : *reply) {
        if (key != "ok") {
            std::printf("%-24s %s\n", key.c_str(), value.c_str());
        }
    }
    return 0;
}

}  // namespace pad2link::cli
