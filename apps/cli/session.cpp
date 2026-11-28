// pad2link-cli session --ble: runs headset probe plans one after the other on a single
// connection, so that a series of experiments needs one button press. Plans dropped into
// <dir>/inbox (*.plan) run in name order; each one ends up in <dir>/done with its log
// (<name>.log) and microphone recording (<name>.opusraw). A STOP file in the inbox ends the
// session. When an experiment crashes the controller, the session waits for it again (press A).
// <dir>/status.txt always says what the session is doing.
#include "session.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "research.hpp"
#include "stop.hpp"

namespace pad2link::cli {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

void write_status(const fs::path& dir, const std::string& text) {
    std::ofstream(dir / "status.txt") << text << "\n";
    std::printf("Session      %s\n", text.c_str());
    std::fflush(stdout);
}

std::vector<fs::path> pending_plans(const fs::path& inbox) {
    std::vector<fs::path> plans;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(inbox, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".plan") {
            plans.push_back(entry.path());
        }
    }
    std::sort(plans.begin(), plans.end());
    return plans;
}

}  // namespace

int cmd_session(int argc, char** argv) {
    fs::path dir = "build/session";
    double scan_seconds = 600;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--dir" && i + 1 < argc) {
            dir = argv[++i];
        } else if (arg == "--scan" && i + 1 < argc) {
            scan_seconds = std::atof(argv[++i]);
        } else if (arg != "--ble") {
            std::fprintf(stderr, "Usage: pad2link-cli session --ble [--dir DIR] [--scan N]\n");
            return 2;
        }
    }
    const fs::path inbox = dir / "inbox", done = dir / "done";
    std::error_code ec;
    fs::create_directories(inbox, ec);
    fs::create_directories(done, ec);
    const auto stop_file = inbox / "STOP";
    const auto stopping = [&stop_file] { return stop_requested() || fs::exists(stop_file); };

    Listening connection;
    while (!stopping()) {
        if (!connection.ble || !connection.ble->connected()) {
            connection = {};
            write_status(dir, "waiting for the controller: press A");
            // Fast link: no ThroughputOptimized request (15 ms), other links aligned on 15 ms.
            connection = connect_for_listening(scan_seconds, true, false);
            if (!connection.ble) {
                continue;
            }
            write_status(dir, "connected, waiting for plans in " + inbox.string());
        }
        const auto plans = pending_plans(inbox);
        if (plans.empty()) {
            std::this_thread::sleep_for(300ms);
            continue;
        }
        const auto& source = plans.front();
        const auto name = source.stem().string();
        write_status(dir, "running " + name);
        const auto log_path = done / (name + ".log");
        const auto mic_path = done / (name + ".opusraw");
        std::FILE* log = nullptr;
        if (fopen_s(&log, log_path.string().c_str(), "w") != 0 || !log) {
            write_status(dir, "error: cannot write " + log_path.string());
            break;
        }
        std::string error;
        if (auto plan = load_probe_plan(source.string(), error)) {
            std::fprintf(log, "Plan         %s: %zu variants, %zu steps, %.1f s\n", name.c_str(), plan->variants.size(),
                         plan->steps.size(), static_cast<double>(plan->end_ms) / 1000.0);
            if (plan->audio_setup) {
                console_audio_setup(*connection.ble, log);
            }
            const auto outcome = run_probe_plan(*connection.ble, *plan, mic_path.string(), nullptr, log, stopping);
            print_probe_outcome(outcome, mic_path.string(), log);
            std::printf("Done         %s: %zu writes, %zu microphone packets%s\n", name.c_str(), outcome.writes_ok,
                        outcome.packets, outcome.disconnected ? ", DISCONNECTED" : "");
        } else {
            std::fprintf(log, "error: %s\n", error.c_str());
            std::printf("Done         %s: plan error (%s)\n", name.c_str(), error.c_str());
        }
        std::fclose(log);
        fs::rename(source, done / source.filename(), ec);
        if (ec) {
            fs::remove(source, ec);
        }
    }
    fs::remove(stop_file, ec);
    write_status(dir, "stopped");
    return 0;
}

}  // namespace pad2link::cli
