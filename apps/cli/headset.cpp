// pad2link-cli headset --ble: plays what Windows plays on its default playback device (WASAPI
// loopback) in the headset plugged into the controller, over Bluetooth. The console's sequence
// (18/04 01, 18/03, 17/02), then 240-byte stereo CELT Opus packets on ...2b06 every 20 ms.
// Stops on Enter, after --seconds, or when the controller or the playback device goes away.
#include "headset.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <string_view>
#include <thread>

#include "pad2link/audio_win/headset_streamer.hpp"
#include "pad2link/audio_win/loopback_capture.hpp"
#include "pad2link/protocol/commands.hpp"
#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/report.hpp"
#include "pad2link/protocol/safety.hpp"
#include "research.hpp"
#include "stop.hpp"

namespace pad2link::cli {

namespace proto = pad2link::protocol;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace {

bool send_command(ble_win::BleTransport& ble, const char* what, const proto::CommandBuffer& request) {
    std::printf("Command      %-28s", what);
    if (!request.ok() || !proto::check_host_command(request.view()).allowed()) {
        std::printf(" refused\n");
        return false;
    }
    const auto answer = ble.command(request.view(), transport::kDefaultCommandTimeoutMs);
    if (!answer) {
        std::printf(" no answer\n");
        return false;
    }
    for (const auto b : *answer) {
        std::printf(" %02x", b);
    }
    std::printf("\n");
    return true;
}

enum class End { Stopped, TimeUp, Disconnected, DeviceGone, Failed };

struct Totals {
    std::uint64_t audio = 0, idle = 0, write_errors = 0, encode_errors = 0, late = 0;
};

std::string state_text(int state) {
    if (state < 0) {
        return "?";
    }
    char text[16];
    std::snprintf(text, sizeof(text), "%d / 0x%02X", state >> 4, state);
    return text;
}

// One connection: the console's sequence, then the stream until Enter, the deadline, a
// disconnection or the loss of the playback device.
End stream_to(ble_win::BleTransport& ble, audio_win::LoopbackCapture& capture, proto::HeadsetMode mode, bool feedback,
              const std::function<bool()>& time_up, Clock::time_point origin, Totals& totals) {
    const bool started = send_command(ble, "18/04 01 output on", proto::make_headset_output(proto::Transport::Bluetooth, true)) &&
                         send_command(ble, mode == proto::HeadsetMode::Stable ? "18/03 07 Stable" : "18/03 02 low latency",
                                      proto::make_headset_mode(proto::Transport::Bluetooth, mode)) &&
                         send_command(ble, "17/02 48 kHz, 2, 240", proto::make_headset_stream_format(proto::Transport::Bluetooth));
    if (!started) {
        std::fprintf(stderr, "error: the controller did not accept the headset sequence\n");
        return ble.connected() ? End::Failed : End::Disconnected;
    }

    // --feedback: the headset report's state byte (jack and microphone bits below, and a counter
    // in the high nibble while the stream plays, probably the controller's playback buffer).
    // That report carries the microphone too, one per connection event (133/s at 7.5 ms): it
    // loads the radio, and the mouse and keyboard on the same adapter suffer, so it is off by
    // default.
    std::atomic<int> state{-1};
    if (feedback && !ble.listen(proto::gatt::kInputProHeadset, std::array<std::uint8_t, 2>{0x85, 0x00},
                                [&state](proto::ByteSpan bytes, transport::Clock::time_point) {
                                    if (const auto report = proto::parse_pro_headset_report(bytes)) {
                                        state = report->state.headset_state;
                                    }
                                })) {
        std::printf("Note         no headset report (%s): no controller feedback\n", ble.last_error().c_str());
    }

    capture.clear();
    audio_win::HeadsetStreamer streamer;
    std::string error;
    if (!streamer.start([&ble](proto::ByteSpan half) { return ble.write_characteristic(proto::gatt::kHeadsetOutput, half); },
                        [&capture](std::int16_t* pcm) { return capture.read_frame(pcm); }, error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return End::Failed;
    }
    std::printf("Streaming    play something on this PC; Enter stops\n");
    std::fflush(stdout);

    auto next_line = Clock::now() + 1s;
    End end = End::Stopped;
    while (true) {
        if (stop_requested()) {
            break;
        }
        if (time_up()) {
            end = End::TimeUp;
            break;
        }
        if (!ble.connected()) {
            end = End::Disconnected;
            break;
        }
        if (capture.failed()) {
            end = End::DeviceGone;
            break;
        }
        if (Clock::now() >= next_line) {
            const auto s = streamer.stats();
            std::printf("%6.0f s     audio %llu, idle %llu, write errors %llu, late %llu | PC buffer %5.1f ms, "
                        "interruptions %llu, dropped %llu ms | controller state %s\n",
                        std::chrono::duration<double>(Clock::now() - origin).count(),
                        static_cast<unsigned long long>(s.audio), static_cast<unsigned long long>(s.idle),
                        static_cast<unsigned long long>(s.write_errors), static_cast<unsigned long long>(s.late),
                        capture.buffered_ms(), static_cast<unsigned long long>(capture.underruns()),
                        static_cast<unsigned long long>(capture.dropped_ms()), state_text(state.load()).c_str());
            std::fflush(stdout);
            next_line += 1s;
        }
        std::this_thread::sleep_for(50ms);
    }
    streamer.stop();
    if (ble.connected()) {
        send_command(ble, "18/04 00 output off", proto::make_headset_output(proto::Transport::Bluetooth, false));
    }
    ble.stop_listening();
    const auto s = streamer.stats();
    totals.audio += s.audio;
    totals.idle += s.idle;
    totals.write_errors += s.write_errors;
    totals.encode_errors += s.encode_errors;
    totals.late += s.late;
    return end;
}

}  // namespace

int cmd_headset_ble(int argc, char** argv) {
    double scan_seconds = 600, seconds = 0;  // 0: until Enter
    auto mode = proto::HeadsetMode::Stable;
    bool feedback = false;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--scan" && i + 1 < argc) {
            scan_seconds = std::atof(argv[++i]);
        } else if (arg == "--seconds" && i + 1 < argc) {
            seconds = std::atof(argv[++i]);
        } else if (arg == "--low-latency") {
            mode = proto::HeadsetMode::LowLatency;
        } else if (arg == "--feedback") {
            feedback = true;
        } else if (arg != "--ble") {
            std::fprintf(stderr, "Usage: pad2link-cli headset --ble [--seconds N] [--low-latency] [--feedback] [--scan N]\n");
            return 2;
        }
    }
    install_stop_requests();

    audio_win::LoopbackCapture capture;
    std::string error;
    if (!capture.start(error)) {
        std::fprintf(stderr, "error: cannot capture the Windows audio: %s\n", error.c_str());
        return 1;
    }
    std::printf("Capture      %s\n", capture.description().c_str());

    const auto origin = Clock::now();
    const auto time_up = [&] {
        return seconds > 0 && Clock::now() - origin >= std::chrono::duration<double>(seconds);
    };
    Totals totals;
    const char* reason = "stopped";
    while (!stop_requested()) {
        if (time_up()) {
            reason = "time is up";
            break;
        }
        // Fast link (7.5 ms bond), other links aligned on 15 ms.
        auto listening = connect_for_listening(scan_seconds, true, false);
        if (!listening.ble) {
            reason = "no controller";
            break;
        }
        const End end = stream_to(*listening.ble, capture, mode, feedback, time_up, origin, totals);
        if (end == End::Disconnected) {
            std::printf("Controller   DISCONNECTED: press A to resume the sound\n");
            std::fflush(stdout);
            continue;
        }
        reason = end == End::TimeUp       ? "time is up"
                 : end == End::DeviceGone ? "the playback device went away"
                 : end == End::Failed     ? "error"
                                          : "stopped";
        break;
    }
    capture.stop();
    std::printf("Done         %s: %llu audio packets, %llu idle, %llu write errors, %llu encode errors, %llu late\n", reason,
                static_cast<unsigned long long>(totals.audio), static_cast<unsigned long long>(totals.idle),
                static_cast<unsigned long long>(totals.write_errors), static_cast<unsigned long long>(totals.encode_errors),
                static_cast<unsigned long long>(totals.late));
    return 0;
}

}  // namespace pad2link::cli
