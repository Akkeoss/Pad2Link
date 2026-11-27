// pad2link-cli bridge --ble: connects the controller over Bluetooth, exports the virtual USB
// controller on 127.0.0.1, bridges them, and attaches the virtual controller with usbip-win2.
// Steam, SDL and DirectInput then see a Switch 2 Pro Controller plugged over USB, and Windows its
// headphones: what Windows plays on them goes to the headset on the controller's jack (Opus, in
// the console's format). Windows only.
#include "bridge.hpp"

#include <windows.h>
#include <timeapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

#include "cli_util.hpp"
#include "pad2link/audio_win/headset_streamer.hpp"
#include "pad2link/audio_win/microphone_decoder.hpp"
#include "pad2link/ble_win/ble_transport.hpp"
#include "pad2link/bridge/bridge.hpp"
#include "pad2link/bridge/pcm_fifo.hpp"
#include "pad2link/protocol/commands.hpp"
#include "pad2link/protocol/ids.hpp"
#include "pad2link/transport/setup.hpp"
#include "pad2link/usb_emu/server.hpp"
#include "pad2link/usb_emu/switch2_device.hpp"
#include "stop.hpp"

namespace pad2link::cli {

namespace {

namespace proto = pad2link::protocol;
using Clock = std::chrono::steady_clock;

struct Options {
    double scan_seconds = 120;
    double seconds = 0;  // 0 = until Enter
    unsigned long port = usb_emu::UsbipServer::kDefaultPort;
    int player = 1;
    bool attach = true;
    bool align_others = false;
    bool low_latency = true;  // ThroughputOptimized (15 ms); off with the fast link (7.5 ms bond)
    bool pro_report = true;  // start on report 0x09 (DirectInput); Steam switches to 0x05
    bool trace = false;
    bool raw_y = false;  // keep report 0x09's Nintendo vertical axes for DirectInput too
};

bool parse(int argc, char** argv, Options& o) {
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--ble") {
            continue;
        } else if (arg == "--scan" && i + 1 < argc) {
            o.scan_seconds = std::atof(argv[++i]);
        } else if (arg == "--seconds" && i + 1 < argc) {
            o.seconds = std::atof(argv[++i]);
        } else if (arg == "--port" && i + 1 < argc) {
            o.port = std::strtoul(argv[++i], nullptr, 10);
        } else if (arg == "--player" && i + 1 < argc) {
            o.player = std::atoi(argv[++i]);
        } else if (arg == "--no-attach") {
            o.attach = false;
        } else if (arg == "--align-others") {
            o.align_others = true;
        } else if (arg == "--no-low-latency") {
            o.low_latency = false;
        } else if (arg == "--trace") {
            o.trace = true;
        } else if (arg == "--raw-y") {
            o.raw_y = true;
        } else if (arg == "--report" && i + 1 < argc) {
            o.pro_report = std::string_view(argv[++i]) != "05";
        } else {
            return false;
        }
    }
    return o.port > 0 && o.port <= 65535 && o.player >= 1 && o.player <= 8 && o.scan_seconds > 0;
}

// Runs usbip-win2's client to attach the virtual controller. Returns its exit code (0 = ok).
int attach_with_usbip(unsigned long port, const std::string& bus_id) {
    wchar_t program_files[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"ProgramFiles", program_files, MAX_PATH) == 0) {
        wcscpy_s(program_files, L"C:\\Program Files");
    }
    const std::wstring exe = std::wstring(program_files) + L"\\USBip\\usbip.exe";
    std::wstring command = L"\"" + exe + L"\" --tcp-port " + std::to_wstring(port) + L" attach -r 127.0.0.1 -b " +
                           std::wstring(bus_id.begin(), bus_id.end()) + L" --once --receive-mode low-latency";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                        &startup, &process)) {
        return -1;  // usbip-win2 not installed
    }
    WaitForSingleObject(process.hProcess, 180000);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return static_cast<int>(code);
}

// The USB frame number usbip-win2 0.9.8.1 gives Windows' audio driver: the interrupt time in ms
// (KeQueryInterruptTime / 10 000 in its root hub filter). QueryInterruptTime is the user-mode
// twin (Windows 10, kernelbase.dll); GetTickCount64 is close enough without it.
std::uint32_t usbip_win2_frame() {
    using Query = void(WINAPI*)(PULONGLONG);
    static const auto query = reinterpret_cast<Query>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "QueryInterruptTime")));
    if (query) {
        ULONGLONG time = 0;  // 100 ns units
        query(&time);
        return static_cast<std::uint32_t>(time / 10'000);
    }
    return static_cast<std::uint32_t>(GetTickCount64());
}

}  // namespace

int cmd_bridge_ble(int argc, char** argv) {
    Options options;
    if (!parse(argc, argv, options)) {
        std::fprintf(stderr, "Usage: pad2link-cli bridge --ble [--scan N] [--seconds N] [--port N] [--player 1-8]\n"
                             "                             [--report 05|09] [--align-others] [--no-low-latency] [--raw-y] [--trace]\n"
                             "                             [--no-attach]\n");
        return 2;
    }
    std::mutex print_mutex;
    const auto started = Clock::now();
    const auto elapsed = [&] { return std::chrono::duration<double>(Clock::now() - started).count(); };
    const auto say = [&](const std::string& message) {
        std::lock_guard lock(print_mutex);
        std::printf("%8.3f s  %s\n", elapsed(), message.c_str());
        std::fflush(stdout);
    };

    // 1. The controller over Bluetooth.
    std::string error;
    const auto adapter = ble_win::default_adapter(error);
    if (!adapter) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    install_stop_requests();
    say("scanning (Enter to cancel): press any button on a paired controller, or its SYNC button");
    const auto found = ble_win::scan_for_controller(
        std::chrono::milliseconds(static_cast<long long>(options.scan_seconds * 1000)), adapter->address, error,
        [] { return stop_requested(); });
    if (!found) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    auto ble = ble_win::connect_ble_transport(
        found->address, options.pro_report ? ble_win::InputChannel::Pro09 : ble_win::InputChannel::Unified05, error);
    if (!ble) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    say("controller " + format_address(found->address) + " connected over Bluetooth");
    const auto pattern = proto::kPlayerLedPatterns[static_cast<std::size_t>(options.player - 1)];
    const auto init = transport::initialize_ble(*ble, pattern);
    say("Bluetooth start-up: " + std::to_string(init.answered) + "/" + std::to_string(init.sent) + " commands answered");
    if (options.low_latency) {
        ble->request_low_latency();
    }
    std::unique_ptr<ble_win::LinkAlignment> alignment;
    if (options.align_others) {
        alignment = ble_win::align_other_links(found->address, error);
    }

    // 2. The virtual controller and the bridge.
    usb_emu::Switch2Device device;
    bridge::Bridge bridge(*ble, device);
    bridge.on_log(say);
    bridge.set_trace(options.trace);
    bridge.set_directinput_vertical_axes(!options.raw_y);

    // Headphones: the host's PCM (one 192-byte packet per ms) -> FIFO -> software volume ->
    // Opus -> ...2b06, while the host plays on them (the bridge sends the headset sequence).
    bridge::PcmFifo headphones;
    device.on_headphone_audio([&headphones](proto::ByteSpan pcm) { headphones.push(pcm); });
    audio_win::HeadsetStreamer streamer;
    const auto read_headphones = [&headphones, &device](std::int16_t* pcm) {
        if (!headphones.read_frame(pcm)) {
            return false;
        }
        const double gain = device.audio_level(usb_emu::AudioStream::Headphones).gain();
        if (gain < 0.999) {
            for (std::size_t i = 0; i < bridge::PcmFifo::kFramePairs * 2; ++i) {
                pcm[i] = static_cast<std::int16_t>(pcm[i] * gain);
            }
        }
        return true;
    };
    bridge.on_headset([&](bool stream) {
        if (!stream) {
            streamer.stop();
            say("headset: stream stopped");
            return;
        }
        headphones.clear();
        std::string stream_error;
        if (streamer.start([&ble](proto::ByteSpan half) { return ble->write_characteristic(proto::gatt::kHeadsetOutput, half); },
                           read_headphones, stream_error)) {
            say("headset: streaming what Windows plays on the controller's headphones");
        } else {
            say("headset: " + stream_error);
        }
    });
    // Microphone: 100-byte Opus packets (only while Windows records from the virtual
    // microphone) -> 48 kHz mono -> volume -> stereo 16-bit PCM into the virtual device.
    audio_win::MicrophoneDecoder microphone_decoder;
    std::atomic<std::size_t> microphone_decoded{0}, microphone_errors{0};
    std::atomic<int> microphone_peak{0};  // largest decoded sample since the last status line
    bridge.on_microphone([&](const proto::MicPacket& packet) {
        std::array<std::int16_t, audio_win::MicrophoneDecoder::kFrameSamples> mono{};
        if (!microphone_decoder.decode(packet, mono.data())) {
            ++microphone_errors;
            return;
        }
        ++microphone_decoded;
        int peak = 0;
        for (const auto v : mono) {
            peak = std::max(peak, std::abs(static_cast<int>(v)));
        }
        if (peak > microphone_peak) {
            microphone_peak = peak;
        }
        const double gain = device.audio_level(usb_emu::AudioStream::Microphone).gain();
        std::array<std::uint8_t, mono.size() * 4> pcm{};
        for (std::size_t i = 0; i < mono.size(); ++i) {
            const auto bits = static_cast<std::uint16_t>(
                static_cast<std::int16_t>(std::clamp(mono[i] * gain, -32768.0, 32767.0)));
            pcm[i * 4] = pcm[i * 4 + 2] = static_cast<std::uint8_t>(bits & 0xFF);  // left = right
            pcm[i * 4 + 1] = pcm[i * 4 + 3] = static_cast<std::uint8_t>(bits >> 8);
        }
        device.push_microphone_audio(pcm);
    });
    if (!bridge.start(error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    usb_emu::UsbipServer server(device, static_cast<std::uint16_t>(options.port));
    server.on_log(say);
    server.set_frame_clock(usbip_win2_frame);
    if (!server.start(error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    say("virtual controller exported on 127.0.0.1:" + std::to_string(options.port));
    if (const auto interval = ble->connection_interval_ms()) {
        char text[64];
        std::snprintf(text, sizeof(text), "Bluetooth connection interval %.2f ms", *interval);
        say(text);
    }

    // 3. Attach it with usbip-win2 (in the background: it can take a while).
    std::thread attacher;
    if (options.attach) {
        attacher = std::thread([&] {
            const int code = attach_with_usbip(options.port, device.exported().bus_id);
            say(code == 0    ? "usbip-win2: virtual controller attached"
                : code == -1 ? "usbip-win2 not found (C:\\Program Files\\USBip\\usbip.exe): attach it by hand"
                             : "usbip-win2 attach failed (exit code " + std::to_string(code) + ")");
        });
    }

    timeBeginPeriod(1);  // isochronous completions every few ms
    say("bridge running (Enter to stop)");
    auto next_status = Clock::now() + std::chrono::seconds(2);
    std::size_t last_reports = 0, last_microphone = 0;
    auto last_status = Clock::now();
    while (!stop_requested() && (options.seconds == 0 || elapsed() < options.seconds) && ble->connected()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        const auto now = Clock::now();
        if (now >= next_status) {
            const auto b = bridge.stats();
            const auto s = server.stats();
            const double hz = static_cast<double>(b.reports - last_reports) /
                              std::chrono::duration<double>(now - last_status).count();
            char text[256];
            std::snprintf(text, sizeof(text),
                          "%.1f Hz report 0x%02X%s | commands fwd %zu, cache %zu, local %zu, blocked %zu, fallback %zu | rumble %zu | "
                          "USB IN %zu%s",
                          hz, b.report_id, b.vertical_axes_corrected ? " (Y for DirectInput)" : "", b.commands_forwarded, b.commands_cached, b.commands_local, b.commands_blocked,
                          b.commands_unanswered, b.rumble, s.in_completed, server.client_attached() ? "" : " (not attached)");
            say(text);
            if (b.headset) {
                const auto a = streamer.stats();
                const auto level = device.audio_level(usb_emu::AudioStream::Headphones);
                std::snprintf(text, sizeof(text),
                              "headset: audio %llu, idle %llu, write errors %llu, late %llu | FIFO %.0f ms, underruns %llu, "
                              "dropped %llu ms | volume %.1f dB%s | USB iso %zu",
                              static_cast<unsigned long long>(a.audio), static_cast<unsigned long long>(a.idle),
                              static_cast<unsigned long long>(a.write_errors), static_cast<unsigned long long>(a.late),
                              headphones.buffered_ms(), static_cast<unsigned long long>(headphones.underruns()),
                              static_cast<unsigned long long>(headphones.dropped_ms()), level.volume_db(),
                              level.mute ? " (muted)" : "", s.iso);
                say(text);
            }
            if (b.microphone) {
                const double per_second = static_cast<double>(b.microphone_packets - last_microphone) /
                                          std::chrono::duration<double>(now - last_status).count();
                const auto level = device.audio_level(usb_emu::AudioStream::Microphone);
                std::snprintf(text, sizeof(text),
                              "microphone: %.1f packets/s (%.0f %% of 50), %zu half packets lost | decoded %zu, errors %zu, "
                              "peak %d | volume %.1f dB%s, gain %.2f | USB iso %zu",
                              per_second, per_second * 2.0, b.microphone_orphans, microphone_decoded.load(),
                              microphone_errors.load(), microphone_peak.exchange(0), level.volume_db(),
                              level.mute ? " (MUTED)" : "", level.gain(), s.iso);
                say(text);
            }
            last_microphone = b.microphone_packets;
            last_reports = b.reports;
            last_status = now;
            next_status = now + std::chrono::seconds(2);
        }
    }
    if (!ble->connected()) {
        say("controller disconnected: " + ble->last_error());
    }
    bridge.stop();  // stops the headset stream too
    server.stop();  // usbip-win2 sees the connection close and detaches the virtual controller
    timeEndPeriod(1);
    if (attacher.joinable()) {
        attacher.join();
    }
    alignment.reset();
    say("bridge stopped");
    return 0;
}

}  // namespace pad2link::cli
