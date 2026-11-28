#include "research.hpp"

#include <windows.h>
#include <timeapi.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string_view>
#include <thread>

#include "cli_util.hpp"
#include "pad2link/protocol/commands.hpp"
#include "pad2link/protocol/headset_audio.hpp"
#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/report.hpp"
#include "pad2link/protocol/safety.hpp"
#include "pad2link/transport/setup.hpp"
#include "stop.hpp"

namespace pad2link::cli {

namespace proto = pad2link::protocol;
using Clock = transport::Clock;
using namespace std::chrono_literals;

Listening connect_for_listening(double scan_seconds, bool align_others, bool low_latency, InitMode init_mode,
                                ble_win::InputChannel channel) {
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
        std::printf("Align        %zu other link(s) asked for 15 ms%s\n", out.alignment ? out.alignment->aligned_count() : 0,
                    error.empty() ? "" : ("  (" + error + ")").c_str());
        std::this_thread::sleep_for(2s);
    }
    std::fflush(stdout);
    return out;
}

namespace {

bool parse_hex(std::string_view text, std::vector<std::uint8_t>& out) {
    out.clear();
    if (text.size() % 2 != 0) {
        return false;
    }
    for (std::size_t i = 0; i < text.size(); i += 2) {
        const int high = hex_value(text[i]), low = hex_value(text[i + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        out.push_back(static_cast<std::uint8_t>((high << 4) | low));
    }
    return true;
}

// The characteristics a plan may write to. b380 is accepted by the transport only with an
// all-zero command header, i.e. without any command.
const char* plan_characteristic(std::string_view name) {
    if (name == "2b06") return proto::gatt::kHeadsetOutput;
    if (name == "7fdf") return proto::gatt::kUnknownOutput;
    if (name == "b380") return proto::gatt::kUnknownAndCommand;
    return nullptr;
}

// Only the console's two audio-related command families may appear in a plan.
bool plan_command_allowed(std::uint8_t command) { return command == 0x17 || command == 0x18; }

void print_bytes(std::FILE* log, const std::vector<std::uint8_t>& bytes, std::size_t limit = 64) {
    for (std::size_t i = 0; i < std::min(bytes.size(), limit); ++i) {
        std::fprintf(log, " %02x", bytes[i]);
    }
}

}  // namespace

std::optional<ProbePlan> load_probe_plan(const std::string& path, std::string& error) {
    std::ifstream in(path);
    if (!in) {
        error = "cannot read " + path;
        return std::nullopt;
    }
    ProbePlan plan;
    std::size_t number = 0;
    for (std::string line; std::getline(in, line);) {
        ++number;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::istringstream fields(line);
        char kind = 0;
        fields >> kind;
        if (kind == 'A') {
            plan.audio_setup = true;
            continue;
        }
        long long ms = 0;
        fields >> ms;
        if (kind == 'E') {
            plan.end_ms = ms;
        } else if (kind == 'V') {
            std::string rest;
            std::getline(fields >> std::ws, rest);
            plan.variants.emplace_back(ms, rest);
        } else if (kind == 'W') {
            std::string name, hex;
            fields >> name >> hex;
            ProbePlan::Step step{ms, plan_characteristic(name), {}};
            if (!step.uuid || !parse_hex(hex, step.data)) {
                error = "line " + std::to_string(number) + ": bad write (characteristic '" + name + "' or hex)";
                return std::nullopt;
            }
            plan.steps.push_back(std::move(step));
        } else if (kind == 'C') {
            unsigned command = 0x100, sub = 0x100;
            std::string payload;
            fields >> std::hex >> command >> sub >> payload;
            ProbePlan::Step step{ms, nullptr, {}, static_cast<std::uint8_t>(command), static_cast<std::uint8_t>(sub)};
            if (command > 0xFF || sub > 0xFF || !plan_command_allowed(step.command) || !parse_hex(payload, step.data)) {
                error = "line " + std::to_string(number) + ": command not allowed (only 17 and 18) or bad payload";
                return std::nullopt;
            }
            plan.steps.push_back(std::move(step));
        } else {
            error = "line " + std::to_string(number) + ": unknown line type";
            return std::nullopt;
        }
    }
    return plan;
}

void start_plan_at(ProbePlan& plan, std::size_t from) {
    if (from == 0 || from >= plan.variants.size()) {
        return;
    }
    const long long begin = plan.variants[from].first;
    const long long shift = begin - 1000;
    std::erase_if(plan.steps, [begin](const ProbePlan::Step& s) { return s.ms < begin; });
    for (auto& s : plan.steps) {
        s.ms -= shift;
    }
    plan.variants.erase(plan.variants.begin(), plan.variants.begin() + static_cast<std::ptrdiff_t>(from));
    for (auto& v : plan.variants) {
        v.first -= shift;
    }
    plan.end_ms -= shift;
}

void console_audio_setup(ble_win::BleTransport& ble, std::FILE* log) {
    const std::array<std::uint8_t, 2> enable = {0x01, 0x00};
    std::fprintf(log, "Setup        01 00 -> ...d282: %s\n",
                 ble.write_characteristic(proto::gatt::kSystemWrite, proto::ByteSpan(enable.data(), enable.size()), true)
                     ? "ok"
                     : ble.last_error().c_str());
    const auto send = [&](const char* what, std::uint8_t cmd, std::uint8_t sub, std::vector<std::uint8_t> payload) {
        const auto request = proto::make_command(cmd, sub, proto::Transport::Bluetooth,
                                                 proto::ByteSpan(payload.data(), payload.size()));
        std::fprintf(log, "Setup        %-34s", what);
        if (!request.ok() || !proto::check_host_command(request.view()).allowed()) {
            std::fprintf(log, " refused\n");
            return;
        }
        const auto answer = ble.command(request.view(), transport::kDefaultCommandTimeoutMs);
        if (answer) {
            print_bytes(log, *answer);
        } else {
            std::fprintf(log, " no answer");
        }
        std::fprintf(log, "\n");
    };
    send("18/01 (query)", 0x18, 0x01, {});
    send("0C/01 feature info, bits 3 and 6", 0x0C, 0x01, {0x48, 0x00, 0x00, 0x00});
    send("17/02 48000 Hz, 2, 240", 0x17, 0x02, {0x80, 0xBB, 0x00, 0x00, 0x02, 0xF0, 0x00});
    send("18/03 07", 0x18, 0x03, {0x07});
    std::fflush(log);
}

ProbeOutcome run_probe_plan(ble_win::BleTransport& ble, const ProbePlan& plan, const std::string& mic_path,
                            const char* watch_uuid, std::FILE* log, const std::function<bool()>& cancelled) {
    ProbeOutcome outcome;
    std::ofstream out(mic_path, std::ios::binary);
    if (!out) {
        outcome.first_error = "cannot create " + mic_path;
        return outcome;
    }
    std::mutex mutex;
    proto::MicAssembler assembler;
    std::optional<Clock::time_point> plan_start;
    const auto write_record = [&out](const std::uint8_t* data, std::size_t size) {
        const std::uint8_t length[2] = {static_cast<std::uint8_t>(size & 0xFF), static_cast<std::uint8_t>(size >> 8)};
        out.write(reinterpret_cast<const char*>(length), sizeof(length));
        out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    };
    const bool listening =
        ble.listen(proto::gatt::kInputProHeadset, std::array<std::uint8_t, 2>{0x85, 0x00},
                   [&](proto::ByteSpan bytes, Clock::time_point at) {
                       std::lock_guard lock(mutex);
                       ++outcome.reports;
                       const auto parsed = proto::parse_pro_headset_report(bytes);
                       if (!parsed) {
                           return;
                       }
                       ++outcome.states[parsed->state.headset_state];
                       const auto packet = assembler.feed(*parsed);
                       if (!packet || !plan_start || at < *plan_start) {
                           return;
                       }
                       // Timeline anchored on the plan start: one record per 20 ms.
                       const double due = std::chrono::duration<double, std::milli>(at - *plan_start).count() / 20.0;
                       while (due - static_cast<double>(outcome.records) > 1.5) {
                           write_record(nullptr, 0);
                           ++outcome.records;
                       }
                       write_record(packet->data(), packet->size());
                       ++outcome.records;
                       ++outcome.packets;
                   }) &&
        (!watch_uuid || ble.listen(watch_uuid, std::nullopt, [&](proto::ByteSpan bytes, Clock::time_point at) {
            std::lock_guard lock(mutex);
            if (++outcome.watched <= 20) {
                const double t = plan_start ? std::chrono::duration<double>(at - *plan_start).count() : 0.0;
                std::fprintf(log, "%7.3f s    watched notify %zu B:", t, bytes.size());
                print_bytes(log, std::vector<std::uint8_t>(bytes.begin(), bytes.end()), 40);
                std::fprintf(log, "\n");
                std::fflush(log);
            }
        }));
    if (!listening) {
        outcome.first_error = ble.last_error();
        ble.stop_listening();
        return outcome;
    }
    std::this_thread::sleep_for(500ms);
    timeBeginPeriod(1);
    const auto start = Clock::now();
    {
        std::lock_guard lock(mutex);
        plan_start = start;
    }
    std::size_t next_variant = 0, index = 0;
    for (const auto& step : plan.steps) {
        if (!ble.connected()) {
            outcome.disconnected = true;
            std::fprintf(log, "%7.3f s    DISCONNECTED (after step %zu of %zu, during: %s)\n",
                         std::chrono::duration<double>(Clock::now() - start).count(), index, plan.steps.size(),
                         next_variant > 0 ? plan.variants[next_variant - 1].second.c_str() : "start");
            break;
        }
        if (cancelled && cancelled()) {
            break;
        }
        ++index;
        std::this_thread::sleep_until(start + std::chrono::milliseconds(step.ms));
        while (next_variant < plan.variants.size() && plan.variants[next_variant].first <= step.ms) {
            std::fprintf(log, "%7.1f s    %s\n", static_cast<double>(plan.variants[next_variant].first) / 1000.0,
                         plan.variants[next_variant].second.c_str());
            std::fflush(log);
            ++next_variant;
        }
        if (!step.uuid) {
            const auto request = proto::make_command(step.command, step.sub, proto::Transport::Bluetooth,
                                                     proto::ByteSpan(step.data.data(), step.data.size()));
            std::fprintf(log, "           command %02X/%02X ->", step.command, step.sub);
            if (!request.ok() || !proto::check_host_command(request.view()).allowed()) {
                std::fprintf(log, " refused\n");
                continue;
            }
            const auto answer = ble.command(request.view(), 300);
            if (answer) {
                print_bytes(log, *answer);
            } else {
                std::fprintf(log, " no answer");
            }
            std::fprintf(log, "\n");
            std::fflush(log);
            continue;
        }
        if (ble.write_characteristic(step.uuid, proto::ByteSpan(step.data.data(), step.data.size()))) {
            ++outcome.writes_ok;
        } else {
            ++outcome.writes_failed;
            if (outcome.first_error.empty()) {
                outcome.first_error = ble.last_error();
            }
        }
    }
    while (!outcome.disconnected && Clock::now() < start + std::chrono::milliseconds(plan.end_ms) && ble.connected() &&
           !(cancelled && cancelled())) {
        std::this_thread::sleep_for(50ms);
    }
    timeEndPeriod(1);
    outcome.disconnected = outcome.disconnected || !ble.connected();
    ble.stop_listening();
    std::lock_guard lock(mutex);
    return outcome;
}

void print_probe_outcome(const ProbeOutcome& o, const std::string& mic_path, std::FILE* log) {
    std::fprintf(log, "Writes       %zu accepted, %zu failed%s%s\n", o.writes_ok, o.writes_failed,
                 o.first_error.empty() ? "" : ", first error: ", o.first_error.c_str());
    std::fprintf(log, "Microphone   %zu reports, %zu Opus packets on the plan timeline (%zu records) -> %s\nStates      ",
                 o.reports, o.packets, o.records, mic_path.c_str());
    for (const auto& [state, count] : o.states) {
        std::fprintf(log, " 0x%02X x%zu", state, count);
    }
    std::fprintf(log, "\nWatched      %zu notification(s)\nLink         %s\n", o.watched,
                 o.disconnected ? "DISCONNECTED" : "still connected");
    std::fflush(log);
}

}  // namespace pad2link::cli
