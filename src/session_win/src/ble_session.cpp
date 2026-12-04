#include "pad2link/session_win/ble_session.hpp"

// clang-format off
#include <windows.h>
#include <timeapi.h>
// clang-format on

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <random>
#include <thread>

#include "pad2link/audio_win/headset_streamer.hpp"
#include "pad2link/audio_win/microphone_decoder.hpp"
#include "pad2link/ble_win/ble_transport.hpp"
#include "pad2link/bridge/pcm_fifo.hpp"
#include "pad2link/protocol/commands.hpp"
#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/pairing_zone.hpp"
#include "pad2link/protocol/report.hpp"
#include "pad2link/session_win/usb_presence.hpp"
#include "pad2link/transport/setup.hpp"
#include "pad2link/usb_emu/switch2_device.hpp"

namespace pad2link::session_win {

namespace proto = pad2link::protocol;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

namespace {

// Runs usbip-win2's client to attach the virtual controller. Returns its exit code (0 = ok,
// -1 = usbip-win2 not installed).
int attach_with_usbip(unsigned long port, const std::string& bus_id) {
    const std::wstring exe = usbip_win2_path();
    std::wstring command = L"\"" + exe + L"\" --tcp-port " + std::to_wstring(port) + L" attach -r 127.0.0.1 -b " +
                           std::wstring(bus_id.begin(), bus_id.end()) + L" --once --receive-mode low-latency";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                        &startup, &process)) {
        return -1;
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

std::string format_address(std::uint64_t address) {
    char text[18];
    std::snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X", static_cast<unsigned>((address >> 40) & 0xFF),
                  static_cast<unsigned>((address >> 32) & 0xFF), static_cast<unsigned>((address >> 24) & 0xFF),
                  static_cast<unsigned>((address >> 16) & 0xFF), static_cast<unsigned>((address >> 8) & 0xFF),
                  static_cast<unsigned>(address & 0xFF));
    return text;
}

struct BleSession::Impl {
    explicit Impl(BleSessionOptions o)
        : options(o), keep_headset_ready(o.keep_headset_ready),
          player_leds(proto::kPlayerLedPatterns[static_cast<std::size_t>(std::clamp(o.player, 1, 8) - 1)]) {}

    const BleSessionOptions options;
    std::atomic<bool> keep_headset_ready;
    std::atomic<bool> imu_wanted{false};
    mutable std::mutex mutex;  // status, error, handlers
    BleSessionStatus current;
    std::string error;
    LogHandler log_handler;
    StatusHandler status_handler;
    bridge::Bridge::InputHandler input_handler;
    bridge::Bridge::InputHandler imu_handler;
    bridge::Bridge* active = nullptr;  // the connected controller's bridge, under `mutex`
    std::uint8_t player_leds;          // the player number's LEDs (set_player()), under `mutex`
    std::uint64_t this_pc = 0;  // the Bluetooth adapter's address: the host to pair with
    // The pairing request, under `mutex` (copied into each published status).
    BleSessionStatus::Pairing pairing = BleSessionStatus::Pairing::Idle;
    Clock::time_point pairing_deadline{};
    bool pairing_forced = false;            // under `mutex`
    bool repaired = false;                  // under `mutex`
    std::optional<FastLink> fast_link;      // the connected controller's, under `mutex`

    void log(const std::string& message) {
        LogHandler handler;
        {
            std::lock_guard lock(mutex);
            handler = log_handler;
        }
        if (handler) {
            handler(message);
        }
    }

    void publish(const std::function<void(BleSessionStatus&)>& change) {
        BleSessionStatus copy;
        StatusHandler handler;
        {
            std::lock_guard lock(mutex);
            change(current);
            current.pairing = pairing;
            current.repaired = repaired;
            copy = current;
            handler = status_handler;
        }
        if (handler) {
            handler(copy);
        }
    }

    void fail(const std::string& message) {
        {
            std::lock_guard lock(mutex);
            error = message;
        }
        log("error: " + message);
    }

    enum class End { Stopped, Disconnected, Failed };

    void set_pairing(BleSessionStatus::Pairing state) {
        {
            std::lock_guard lock(mutex);
            pairing = state;
        }
        publish([](BleSessionStatus&) {});
    }

    // A request nobody answered within kPairingWait.
    void expire_pairing() {
        bool expired = false;
        {
            std::lock_guard lock(mutex);
            if (pairing == BleSessionStatus::Pairing::Waiting && Clock::now() > pairing_deadline) {
                pairing = BleSessionStatus::Pairing::Expired;
                expired = true;
            }
        }
        if (expired) {
            log("pairing: no controller came in SYNC mode, request expired");
            publish([](BleSessionStatus&) {});
        }
    }

    // The controller's host, from its pairing zone (read-only), and the key it keeps for this PC.
    void read_host(transport::Transport& ble, std::uint64_t device) {
        const auto zone = transport::read_pairing_info(ble);
        const auto parsed = zone ? proto::parse_pairing_zone(*zone) : std::nullopt;
        auto host = BleSessionStatus::Host::Unknown;
        std::uint64_t other = 0;
        std::optional<FastLink> link;
        if (parsed) {
            if (parsed->host_count == 0) {
                host = BleSessionStatus::Host::None;
            } else if (parsed->knows(proto::from_u64(this_pc))) {
                host = BleSessionStatus::Host::ThisPc;
                for (std::size_t i = 0; i < parsed->item_count; ++i) {
                    if (parsed->items[i].host == proto::from_u64(this_pc)) {
                        link = FastLink{this_pc, device, parsed->items[i].key};
                    }
                }
            } else {
                host = BleSessionStatus::Host::Other;
                other = proto::to_u64(parsed->hosts[0].address);
            }
        }
        log(host == BleSessionStatus::Host::ThisPc ? "pairing zone: paired with this PC"
            : host == BleSessionStatus::Host::Other ? "pairing zone: paired with " + format_address(other) +
                                                         " (a button press reconnects it there)"
            : host == BleSessionStatus::Host::None  ? "pairing zone: not paired"
                                                    : "pairing zone: unreadable");
        {
            std::lock_guard lock(mutex);
            fast_link = link;
        }
        publish([&](BleSessionStatus& st) {
            st.host = host;
            st.other_host = other;
        });
    }

    // A pending request, with the connected controller: Nintendo pairing unless this PC already
    // is its host. Commands go one at a time through the transport, the bridge's included.
    void pair_if_asked(transport::Transport& ble, std::uint64_t device) {
        expire_pairing();
        BleSessionStatus::Host host = BleSessionStatus::Host::Unknown;
        bool forced = false;
        {
            std::lock_guard lock(mutex);
            if (pairing != BleSessionStatus::Pairing::Waiting) {
                return;
            }
            host = current.host;
            forced = pairing_forced;
        }
        if (host == BleSessionStatus::Host::ThisPc && !forced) {
            log("pairing: the controller is already paired with this PC");
            set_pairing(BleSessionStatus::Pairing::Done);
            return;
        }
        const auto key = [] {
            std::random_device entropy;
            proto::Key128 k{};
            for (auto& byte : k) {
                byte = static_cast<std::uint8_t>(entropy() & 0xFF);
            }
            return k;
        };
        log("pairing: Nintendo pairing with this PC (asked from the window)");
        const auto result = transport::pair_with_host(ble, proto::from_u64(this_pc), key(), key());
        if (result.complete()) {
            log("pairing: done, a button press now reconnects the controller to this PC");
            {
                std::lock_guard lock(mutex);
                repaired = true;
            }
            read_host(ble, device);
            set_pairing(BleSessionStatus::Pairing::Done);
        } else {
            log("pairing: incomplete (" + ble.last_error() + ")");
            set_pairing(BleSessionStatus::Pairing::Failed);
        }
    }

    // One connection, from the connection to its end.
    End connect_once(std::uint64_t address, const std::function<bool()>& stopping) {
        std::string why;
        auto ble = ble_win::connect_ble_transport(
            address, options.pro_report ? ble_win::InputChannel::Pro09 : ble_win::InputChannel::Unified05, why);
        if (!ble) {
            fail(why);
            return End::Failed;
        }
        log("controller " + format_address(address) + " connected over Bluetooth");
        std::uint8_t pattern = 0;
        {
            std::lock_guard lock(mutex);
            pattern = player_leds;
        }
        const auto init = transport::initialize_ble(*ble, pattern);
        log("Bluetooth start-up: " + std::to_string(init.answered) + "/" + std::to_string(init.sent) + " commands answered");
        read_host(*ble, address);
        pair_if_asked(*ble, address);  // asked from the window, then SYNC pressed
        const double interval = ble->connection_interval_ms().value_or(0);
        // Paired with Windows (the fast link), Windows moves to 7.5 ms by itself, once the GATT
        // services are set up on a first connection: ThroughputOptimized would hold it at 15 ms.
        const bool windows_paired = ble->windows_paired();
        if (options.low_latency.value_or(interval > 10.0 && !windows_paired)) {
            ble->request_low_latency();
            log("asked Windows for ThroughputOptimized (15 ms)");
        } else if (windows_paired && interval > 10.0) {
            log("paired with Windows (fast link): Windows sets the interval");
        }
        std::unique_ptr<ble_win::LinkAlignment> alignment;
        if (options.align_others) {
            alignment = ble_win::align_other_links(address, why);
        }

        usb_emu::Switch2Device device;
        bridge::Bridge bridge(*ble, device);
        bridge.on_log([this](const std::string& m) { log(m); });
        bridge.set_trace(options.trace);
        bridge.set_directinput_vertical_axes(!options.raw_y);
        {
            std::lock_guard lock(mutex);
            bridge.on_input(input_handler);
            active = &bridge;
            if (player_leds != pattern) {  // changed during the start-up
                bridge.set_player_leds(player_leds);
            }
        }

        // Headphones: the host's PCM (one 192-byte packet per ms) -> FIFO -> software volume ->
        // Opus -> ...2b06, while the host plays on them (the bridge sends the headset sequence).
        bridge::PcmFifo headphones;
        Clock::time_point host_audio{};  // the host's last headphone packet, on the USB/IP thread
        std::mutex host_audio_mutex;
        device.on_headphone_audio([&headphones, &host_audio, &host_audio_mutex](proto::ByteSpan pcm) {
            headphones.push(pcm);
            std::lock_guard lock(host_audio_mutex);
            host_audio = Clock::now();
        });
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
                log("headset: stream stopped");
                return;
            }
            headphones.clear();
            std::string stream_error;
            if (streamer.start(
                    [&ble](proto::ByteSpan half) { return ble->write_characteristic(proto::gatt::kHeadsetOutput, half); },
                    read_headphones, stream_error)) {
                log("headset: streaming what Windows plays on the controller's headphones");
            } else {
                log("headset: " + stream_error);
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
        if (!bridge.start(why)) {
            fail(why);
            return End::Failed;
        }
        // The virtual controller: USB/IP server + usbip-win2's attach. Withdrawn while the real
        // controller is plugged over USB (27/11/2026: the controller then keeps its Bluetooth
        // link but plays its audio over USB, and Windows would see two controllers).
        std::unique_ptr<usb_emu::UsbipServer> server;
        std::thread attacher;
        const auto withdraw = [&] {
            if (server) {
                server->stop();  // usbip-win2 detaches it: Windows sees it unplugged at once
            }
            if (attacher.joinable()) {
                attacher.join();
            }
            server.reset();
            device.reset_host_state();
        };
        const auto expose = [&]() -> bool {
            std::string server_error;
            server = std::make_unique<usb_emu::UsbipServer>(device, static_cast<std::uint16_t>(options.port));
            server->on_log([this](const std::string& m) { log(m); });
            server->set_frame_clock(usbip_win2_frame);
            if (!server->start(server_error)) {
                server.reset();
                fail(server_error);
                return false;
            }
            log("virtual controller exported on 127.0.0.1:" + std::to_string(options.port));
            if (options.attach) {
                attacher = std::thread([&] {
                    const int code = attach_with_usbip(options.port, device.exported().bus_id);
                    log(code == 0    ? "usbip-win2: virtual controller attached"
                        : code == -1 ? "usbip-win2 not found (C:\\Program Files\\USBip\\usbip.exe): attach it by hand"
                                     : "usbip-win2 attach failed (exit code " + std::to_string(code) + ")");
                });
            }
            return true;
        };
        bool usb = physical_controller_plugged();
        if (usb) {
            log("the controller is plugged over USB: Windows uses it directly, no virtual controller");
            bridge.set_usb_audio(true);
        } else if (!expose()) {
            bridge.stop();
            return End::Failed;
        }
        const double final_interval = ble->connection_interval_ms().value_or(0);
        double shown_interval = final_interval;  // logged again when Windows changes it
        {
            char text[64];
            std::snprintf(text, sizeof(text), "Bluetooth connection interval %.2f ms", final_interval);
            log(text);
        }
        publish([&](BleSessionStatus& s) {
            s.state = BleSessionStatus::State::Connected;
            s.address = address;
            s.attached = false;
            s.usb = usb;
            s.connection_interval_ms = final_interval;
            s.windows_paired = windows_paired;
            s.report_hz = 0;
            s.bridge = bridge.stats();
        });

        timeBeginPeriod(1);  // isochronous completions every few ms
        auto next_status = Clock::now() + 2s;
        std::size_t last_reports = 0, last_microphone = 0;
        auto last_status = Clock::now();
        // The controller streams input reports continuously (about 133/s): a silence of
        // kSilence means it was switched off or went out of range, well before Windows notices.
        constexpr auto kSilence = 1s;
        std::size_t watched_reports = 0;
        auto reports_moved = Clock::now();
        std::optional<std::uint8_t> watched_jack;  // published at once when it changes
        bool headset_ready = false;                // what the bridge was last told
        bool imu = false;                          // what the transport was last told
        auto next_usb_check = Clock::now() + 1s;
        End end = End::Stopped;
        while (true) {
            if (stopping()) {
                end = End::Stopped;
                break;
            }
            if (!ble->connected()) {
                end = End::Disconnected;
                break;
            }
            std::this_thread::sleep_for(50ms);
            pair_if_asked(*ble, address);  // asked while this controller is connected
            const auto now = Clock::now();
            const auto now_stats = bridge.stats();
            const auto reports = now_stats.reports;
            if (now_stats.headset_state != watched_jack) {
                watched_jack = now_stats.headset_state;
                publish([&](BleSessionStatus& st) { st.bridge = now_stats; });
            }
            if (now >= next_usb_check) {  // the cable: about 1 ms of PnP queries once a second
                next_usb_check = now + 1s;
                const bool plugged = physical_controller_plugged();
                if (plugged != usb) {
                    usb = plugged;
                    if (usb) {
                        log("cable plugged: Windows uses the controller over USB, virtual controller withdrawn");
                        bridge.set_usb_audio(true);  // first: no 18/04 00 when the virtual streams close
                        withdraw();
                    } else {
                        log("cable unplugged: back to Bluetooth, virtual controller exposed again");
                        bridge.set_usb_audio(false);
                        expose();
                    }
                    publish([&](BleSessionStatus& st) {
                        st.usb = usb;
                        st.attached = false;
                    });
                }
            }
            // Over USB the controller ignores the Bluetooth audio: nothing to keep ready.
            const bool ready = keep_headset_ready && !usb && now_stats.headset_state &&
                               proto::headset_connected(*now_stats.headset_state);
            if (ready != headset_ready) {
                headset_ready = ready;
                bridge.set_headset_ready(ready);
                log(ready ? "headset plugged: output kept ready" : "headset output no longer kept ready");
            }
            // Over USB the test page reads the IMU from the cable's reports.
            const bool wanted_imu = imu_wanted && !usb;
            if (wanted_imu != imu) {
                imu = wanted_imu;
                transport::ReportHandler handler;
                if (imu) {
                    std::lock_guard lock(mutex);
                    handler = imu_handler;
                }
                if (ble->set_imu(std::move(handler))) {
                    log(imu ? "IMU: on for the test page" : "IMU: off");
                } else {
                    log("IMU: " + ble->last_error());
                }
            }
            if (reports != watched_reports) {
                watched_reports = reports;
                reports_moved = now;
            } else if (reports > 0 && now - reports_moved > kSilence) {
                log("no input report for 1 s: the controller was switched off or went out of range");
                end = End::Disconnected;
                break;
            }
            if (now < next_status) {
                continue;
            }
            const auto b = bridge.stats();
            const auto s = server ? server->stats() : usb_emu::UsbipServer::Stats{};
            const bool attached = server && server->client_attached();
            const double seconds = std::chrono::duration<double>(now - last_status).count();
            const double hz = static_cast<double>(b.reports - last_reports) / seconds;
            const double interval_now = ble->connection_interval_ms().value_or(0);  // Windows may change it
            if (interval_now > 0 && std::abs(interval_now - shown_interval) > 0.01) {
                char text[64];
                std::snprintf(text, sizeof(text), "Bluetooth connection interval now %.2f ms", interval_now);
                log(text);
                shown_interval = interval_now;
            }
            bool audio_in_use = b.microphone;
            {
                std::lock_guard lock(host_audio_mutex);
                audio_in_use = audio_in_use || now - host_audio < 5s;
            }
            publish([&](BleSessionStatus& st) {
                st.attached = attached;
                st.report_hz = hz;
                st.audio_in_use = audio_in_use;
                if (interval_now > 0) {
                    st.connection_interval_ms = interval_now;
                }
                st.latency = device.input_latency();
                st.bridge = b;
            });
            if (options.status_lines) {
                char text[320];
                std::snprintf(text, sizeof(text),
                              "%.1f Hz report 0x%02X%s | commands fwd %zu, cache %zu, local %zu, blocked %zu, fallback %zu | "
                              "rumble %zu | USB IN %zu%s",
                              hz, b.report_id, b.vertical_axes_corrected ? " (Y for DirectInput)" : "", b.commands_forwarded,
                              b.commands_cached, b.commands_local, b.commands_blocked, b.commands_unanswered, b.rumble,
                              s.in_completed, usb ? " (plugged over USB)" : attached ? "" : " (not attached)");
                log(text);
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
                    log(text);
                }
                if (b.microphone) {
                    const double per_second = static_cast<double>(b.microphone_packets - last_microphone) / seconds;
                    const auto level = device.audio_level(usb_emu::AudioStream::Microphone);
                    std::snprintf(text, sizeof(text),
                                  "microphone: %.1f packets/s (%.0f %% of 50), %zu half packets lost | decoded %zu, "
                                  "errors %zu, peak %d | volume %.1f dB%s, gain %.2f | USB iso %zu",
                                  per_second, per_second * 2.0, b.microphone_orphans, microphone_decoded.load(),
                                  microphone_errors.load(), microphone_peak.exchange(0), level.volume_db(),
                                  level.mute ? " (MUTED)" : "", level.gain(), s.iso);
                    log(text);
                }
            }
            last_microphone = b.microphone_packets;
            last_reports = b.reports;
            last_status = now;
            next_status = now + 2s;
        }
        if (end == End::Disconnected) {
            ble->abandon();  // no more GATT call to wait for: each would take seconds
            log("controller disconnected: " + ble->last_error());
            withdraw();  // Windows sees the virtual controller unplugged at once
        }
        {
            std::lock_guard lock(mutex);
            active = nullptr;
        }
        bridge.stop();  // stops the headset stream too
        withdraw();
        timeEndPeriod(1);
        alignment.reset();
        return end;
    }
};

BleSession::BleSession(BleSessionOptions options) : impl_(std::make_unique<Impl>(options)) {}

BleSession::~BleSession() = default;

void BleSession::on_log(LogHandler handler) {
    std::lock_guard lock(impl_->mutex);
    impl_->log_handler = std::move(handler);
}

void BleSession::on_input(bridge::Bridge::InputHandler handler) {
    std::lock_guard lock(impl_->mutex);
    impl_->input_handler = std::move(handler);
}

void BleSession::on_imu(bridge::Bridge::InputHandler handler) {
    std::lock_guard lock(impl_->mutex);
    impl_->imu_handler = std::move(handler);
}

void BleSession::set_imu(bool wanted) { impl_->imu_wanted = wanted; }

bool BleSession::identify() {
    std::lock_guard lock(impl_->mutex);
    if (impl_->active == nullptr) {
        return false;
    }
    impl_->active->identify(impl_->player_leds);
    return true;
}

bool BleSession::test_rumble() {
    std::lock_guard lock(impl_->mutex);
    if (impl_->active == nullptr) {
        return false;
    }
    impl_->active->test_rumble();
    return true;
}

bool BleSession::power_off() {
    std::lock_guard lock(impl_->mutex);
    if (impl_->active == nullptr) {
        return false;
    }
    impl_->active->power_off();
    return true;
}

void BleSession::set_keep_headset_ready(bool keep) { impl_->keep_headset_ready = keep; }

void BleSession::set_player(int player) {
    std::lock_guard lock(impl_->mutex);
    impl_->player_leds = proto::kPlayerLedPatterns[static_cast<std::size_t>(std::clamp(player, 1, 8) - 1)];
    if (impl_->active != nullptr) {
        impl_->active->set_player_leds(impl_->player_leds);
    }
}

void BleSession::request_pairing(bool force) {
    {
        std::lock_guard lock(impl_->mutex);
        impl_->pairing_deadline = Clock::now() + kPairingWait;
        impl_->pairing_forced = force;
    }
    impl_->log(force ? "pairing: forced (diagnostics), the connected controller gets a new key"
                     : "pairing: asked from the window, waiting for a controller (SYNC) or pairing the connected one");
    impl_->set_pairing(BleSessionStatus::Pairing::Waiting);
}

std::optional<FastLink> BleSession::fast_link() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->fast_link;
}

void BleSession::cancel_pairing() {
    impl_->log("pairing: cancelled");
    impl_->set_pairing(BleSessionStatus::Pairing::Idle);
}

void BleSession::on_status(StatusHandler handler) {
    std::lock_guard lock(impl_->mutex);
    impl_->status_handler = std::move(handler);
}

bool BleSession::run(const std::function<bool()>& stopping) {
    auto& d = *impl_;
    std::string why;
    const auto adapter = ble_win::default_adapter(why);
    if (!adapter) {
        d.fail(why);
        d.publish([](BleSessionStatus& s) { s.state = BleSessionStatus::State::Stopped; });
        return false;
    }
    d.this_pc = adapter->address;
    bool connected_once = false;
    // The cable plugged in: the USB session has the controller (its start-up drops Bluetooth), no
    // scanning meanwhile. Checked at most once a second (PnP queries).
    auto checked = Clock::now() - 1h;
    bool plugged = false;
    const auto cable = [&] {
        if (Clock::now() - checked >= 1s) {
            checked = Clock::now();
            plugged = physical_controller_plugged();
        }
        return plugged;
    };
    bool waiting_for_cable = false;
    while (!stopping()) {
        if (cable()) {
            if (!waiting_for_cable) {
                waiting_for_cable = true;
                d.log("controller plugged over USB: no Bluetooth scan until the cable is out");
                d.publish([](BleSessionStatus& s) {
                    s = BleSessionStatus{};
                    s.state = BleSessionStatus::State::Scanning;
                    s.usb = true;
                });
            }
            std::this_thread::sleep_for(250ms);
            continue;
        }
        waiting_for_cable = false;
        {
            std::lock_guard lock(d.mutex);
            d.fast_link.reset();  // no controller connected
        }
        d.publish([](BleSessionStatus& s) {
            s = BleSessionStatus{};
            s.state = BleSessionStatus::State::Scanning;
        });
        d.log("scanning: press any button on a paired controller, or its SYNC button");
        // Long scans in slices, so that stopping() is honoured.
        const auto timeout = d.options.scan_seconds > 0 ? std::chrono::milliseconds(static_cast<long long>(d.options.scan_seconds * 1000))
                                                        : std::chrono::milliseconds(std::chrono::hours(24 * 365));
        const auto found =
            ble_win::scan_for_controller(timeout, adapter->address, why, [&] {
                d.expire_pairing();
                return stopping() || cable();
            });
        if (!found) {
            if (stopping()) {
                break;
            }
            if (cable()) {
                continue;  // plugged in while scanning
            }
            d.fail(why);
            if (!d.options.reconnect || d.options.scan_seconds > 0) {
                d.publish([](BleSessionStatus& s) { s.state = BleSessionStatus::State::Stopped; });
                return connected_once;
            }
            std::this_thread::sleep_for(1s);
            continue;
        }
        connected_once = true;
        const auto end = d.connect_once(found->address, stopping);
        if (end == Impl::End::Stopped || !d.options.reconnect) {
            break;
        }
        if (end == Impl::End::Failed) {
            std::this_thread::sleep_for(2s);  // e.g. the port still in use: try again shortly
        }
    }
    d.publish([](BleSessionStatus& s) { s.state = BleSessionStatus::State::Stopped; });
    return true;
}

BleSessionStatus BleSession::status() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->current;
}

std::string BleSession::last_error() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->error;
}

}  // namespace pad2link::session_win
