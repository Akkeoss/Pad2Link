// Shared pieces of the Bluetooth research commands (Windows only): connecting to the controller
// for an experiment, and the headset probe engine used by `headset-probe` and `session`.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "pad2link/ble_win/ble_transport.hpp"

namespace pad2link::cli {

// Start-up sent after connecting: the console's sequence (full), player LEDs only (what
// jony25's tool sends), or nothing.
enum class InitMode { Full, Leds, None };

struct Listening {
    std::unique_ptr<ble_win::BleTransport> ble;
    std::unique_ptr<ble_win::LinkAlignment> alignment;
};

// Scans (this PC or SYNC), connects without starting the input channel and runs the start-up.
// `align_others`: ask the other Bluetooth LE links for 15 ms too (fewer lost connection events).
// `low_latency`: ThroughputOptimized (15 ms); leave it off with the fast link (7.5 ms bond).
// Progress goes to stdout, errors to stderr; an empty result on failure.
[[nodiscard]] Listening connect_for_listening(double scan_seconds, bool align_others = false, bool low_latency = true,
                                              InitMode init_mode = InitMode::Full,
                                              ble_win::InputChannel channel = ble_win::InputChannel::Pro09);

// A headset probe plan (tools/audio/headset_probe_plan.py), one line each:
//   V <ms> <index> <Hz> <name>         a variant starts
//   W <ms> <characteristic> <hex>      one write (2b06, 7fdf, b380 without command)
//   C <ms> <cmd> <sub> [<payload hex>] a controller command, 17 or 18 only, after the safety check
//   A                                  run console_audio_setup() first
//   E <ms>                             end
struct ProbePlan {
    struct Step {
        long long ms = 0;
        const char* uuid = nullptr;  // nullptr: a controller command (`command`, `sub`, `data`)
        std::vector<std::uint8_t> data;
        std::uint8_t command = 0, sub = 0;
    };
    std::vector<Step> steps;
    std::vector<std::pair<long long, std::string>> variants;
    long long end_ms = 0;
    bool audio_setup = false;
};

[[nodiscard]] std::optional<ProbePlan> load_probe_plan(const std::string& path, std::string& error);

// Keeps the variants from `from` on, shifted to start at 1 s (resume after a disconnection).
void start_plan_at(ProbePlan& plan, std::size_t from);

// The console's audio-related traffic with its own data (ndeadly's captures): 01 00 to
// 00c5af5d-...-d282, 18/01, 0C/01 (bits 3 and 6), 17/02 (48000 Hz, 2, 240), 18/03 07.
void console_audio_setup(ble_win::BleTransport& ble, std::FILE* log);

struct ProbeOutcome {
    std::size_t writes_ok = 0, writes_failed = 0, reports = 0, packets = 0, records = 0, watched = 0;
    std::map<std::uint8_t, std::size_t> states;
    std::string first_error;
    bool disconnected = false;
};

// Plays `plan` while recording the headset microphone (...c0f9) to `mic_path` on the plan's
// timeline (one record per 20 ms, empty records for missing packets), and printing the first
// notifications of `watch_uuid` (optional). Stops early on a disconnection or `cancelled`.
[[nodiscard]] ProbeOutcome run_probe_plan(ble_win::BleTransport& ble, const ProbePlan& plan, const std::string& mic_path,
                                          const char* watch_uuid, std::FILE* log, const std::function<bool()>& cancelled);

void print_probe_outcome(const ProbeOutcome& outcome, const std::string& mic_path, std::FILE* log);

}  // namespace pad2link::cli
