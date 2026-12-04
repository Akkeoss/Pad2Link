#include "pad2link/bridge/bridge.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include "pad2link/protocol/command.hpp"
#include "pad2link/protocol/commands.hpp"
#include "pad2link/protocol/report.hpp"
#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/safety.hpp"
#include "pad2link/usb_emu/canned.hpp"

namespace pad2link::bridge {

namespace {

namespace proto = pad2link::protocol;
using Bytes = std::vector<std::uint8_t>;

// The blocks SDL reads at start-up (SDL_hidapi_switch2.c, HIDAPI_DriverSwitch2_InitUSB).
constexpr std::uint32_t kPrefetchedBlocks[] = {0x13000, 0x13040, 0x13080, 0x130C0, 0x13100, 0x13140, 0x1FC040, 0x1FC080};

bool is_flash_read(proto::ByteSpan c) {
    return c.size() >= 16 && c[0] == proto::cmd::kFlash && c[3] == proto::sub::kFlashReadBlock;
}

bool is_firmware_info(proto::ByteSpan c) {
    return c[0] == proto::cmd::kFirmwareInfo && c[3] == proto::sub::kFirmwareVersion;
}

// Report 0x09, USB framing: left stick at 6..8, right stick at 9..11, each a 12-bit X then a
// 12-bit Y (SDL_hidapi_switch2.c, HandleSwitchProState). Y becomes 4095 - Y.
void invert_vertical_axes(std::array<std::uint8_t, 64>& report) {
    for (const std::size_t base : {std::size_t{6}, std::size_t{9}}) {
        const int y = (report[base + 1] >> 4) | (report[base + 2] << 4);
        const int inverted = 4095 - y;
        report[base + 1] = static_cast<std::uint8_t>((report[base + 1] & 0x0F) | ((inverted & 0x0F) << 4));
        report[base + 2] = static_cast<std::uint8_t>(inverted >> 4);
    }
}

std::string command_name(proto::ByteSpan command) {
    char text[16];
    std::snprintf(text, sizeof(text), "%02X/%02X", command[0], command[3]);
    return text;
}

}  // namespace

struct Bridge::Impl {
    Impl(transport::Transport& c, usb_emu::Switch2Device& d) : controller(c), device(d) {}

    transport::Transport& controller;
    usb_emu::Switch2Device& device;

    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Bytes> commands;
    std::optional<bool> headset_request;  // newest wins: headphones wanted on/off
    bool host_headphones = false;         // the host plays on the virtual headphones
    bool headset_ready = false;           // keep the output on anyway (set_headset_ready)
    bool headset_on = false;              // command thread only
    HeadsetHandler headset_handler;
    std::optional<bool> microphone_request;  // newest wins: the host opened/closed the microphone
    bool microphone_on = false;              // command thread only
    bool audio_off = false;  // command thread only: we sent 18/04 00, which silences the microphone too
    std::optional<bool> usb_audio_request;  // newest wins (set_usb_audio)
    std::optional<std::uint8_t> identify_request;  // the player LEDs to come back to
    std::optional<std::uint8_t> player_leds_request;
    bool power_off_request = false;
    bool rumble_test_request = false;
    bool usb_audio = false;                 // command thread only
    MicrophoneHandler microphone_handler;
    proto::MicAssembler assembler;  // transport thread, reset before each start
    std::optional<Bytes> rumble_report;  // newest wins
    bool running = false;
    std::thread command_thread;
    std::thread rumble_thread;

    std::map<std::uint32_t, Bytes> flash_cache;  // address -> answer in USB framing
    std::optional<Bytes> firmware_info;          // 10/01 answer in USB framing
    std::atomic<bool> trace{false};
    std::atomic<bool> directinput_axes{true};
    std::atomic<bool> sdl_reads_pro_report{false};  // a host selected 0x09 itself

    std::atomic<std::size_t> reports{0};
    std::atomic<std::uint8_t> report_id{proto::report_id::kPro};
    mutable std::mutex stats_mutex;
    Stats counters;
    LogHandler log_handler;

    void log(const std::string& message) {
        LogHandler handler;
        {
            std::lock_guard lock(stats_mutex);
            handler = log_handler;
        }
        if (handler) {
            handler(message);
        }
    }

    void count(std::size_t Stats::*field) {
        std::lock_guard lock(stats_mutex);
        ++(counters.*field);
    }

    // Battery and jack state, read from the input reports at most every kPowerReadMs
    // (transport thread only).
    transport::Clock::time_point last_power_read{};

    void read_power(const transport::InputReport& report) {
        if (report.received - last_power_read < std::chrono::milliseconds(kPowerReadMs)) {
            return;
        }
        last_power_read = report.received;
        if (const auto state = proto::parse_usb_report(report.bytes)) {
            std::lock_guard lock(stats_mutex);
            if (state->power) {
                counters.power = state->power;
                counters.headset_state = state->headset_state;
            }
            if (state->battery_mv) {
                counters.battery_mv = state->battery_mv;
            }
        }
    }

    InputHandler input_handler;  // set before start()

    void on_input(const transport::InputReport& report) {
        if (input_handler) {
            input_handler(report);
        }
        read_power(report);
        std::array<std::uint8_t, kUsbReportSize> usb{};  // HID reports are exactly 64 bytes
        std::copy_n(report.bytes.begin(), std::min(report.bytes.size(), usb.size()), usb.begin());
        if (usb[0] == proto::report_id::kPro && directinput_axes && !sdl_reads_pro_report) {
            invert_vertical_axes(usb);
        }
        device.push_input_report(usb, report.received);
        ++reports;
    }

    void handle_command(const Bytes& command) {
        if (command.size() < proto::kCommandHeaderSize) {
            return;
        }
        const auto decision = proto::check_host_command(command);
        if (!decision.allowed()) {
            count(&Stats::commands_blocked);
            log("blocked " + command_name(command) + ": " + decision.reason);
            device.push_command_response(usb_emu::generic_ack(command));
            return;
        }
        if (command[0] == proto::cmd::kInit && command[3] == proto::sub::kInitSelectReport) {
            // USB-only: over Bluetooth each report has its own characteristic.
            const std::uint8_t id = command.size() > 8 ? command[8] : proto::report_id::kPro;
            const bool was_sdl = sdl_reads_pro_report.exchange(id == proto::report_id::kPro);
            if (was_sdl != (id == proto::report_id::kPro) && directinput_axes) {
                log(id == proto::report_id::kPro ? "report 0x09 now raw for the SDL client that selected it"
                                                 : "report 0x09 vertical axes corrected for DirectInput again");
            }
            if (controller.switch_input_report(id)) {
                report_id = id;
                char text[48];
                std::snprintf(text, sizeof(text), "input report 0x%02X selected by the host", id);
                log(text);
            } else {
                log("cannot switch the input report: " + controller.last_error());
            }
            answer_locally(command);
            return;
        }
        if (command[0] == proto::cmd::kInit && command[3] == proto::sub::kInitUsb) {
            answer_locally(command);  // USB-only: Bluetooth inputs already flow
            return;
        }
        if (is_flash_read(command)) {
            const auto it = flash_cache.find(proto::read_u32le(command, 12));
            if (it != flash_cache.end()) {
                serve_cached(command, it->second);
                return;
            }
        } else if (is_firmware_info(command) && firmware_info) {
            serve_cached(command, *firmware_info);
            return;
        }
        Bytes forwarded = command;
        proto::set_transport(forwarded, proto::Transport::Bluetooth);
        const auto sent_at = std::chrono::steady_clock::now();
        if (auto response = controller.command(forwarded, kForwardDeadlineMs)) {
            proto::set_transport(*response, proto::Transport::Usb);
            if (is_flash_read(command)) {
                flash_cache[proto::read_u32le(command, 12)] = *response;
            }
            count(&Stats::commands_forwarded);  // before the answer, like the others
            device.push_command_response(*response);
            if (trace) {
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - sent_at).count();
                log(command_name(command) + " forwarded, answered in " + std::to_string(ms) + " ms");
            }
            return;
        }
        count(&Stats::commands_unanswered);
        log("no Bluetooth answer to " + command_name(command) + " within " + std::to_string(kForwardDeadlineMs) +
            " ms (" + controller.last_error() + "), answered from the capture");
        device.push_command_response(usb_emu::canned_response(command).value_or(usb_emu::generic_ack(command)));
    }

    void serve_cached(const Bytes& command, Bytes response) {
        response[2] = command[2];  // the host's transport byte
        count(&Stats::commands_cached);  // before the answer: whoever sees it sees the count too
        device.push_command_response(response);
        if (trace) {
            log(command_name(command) + " served from the cache");
        }
    }

    // Reads the start-up blocks and the firmware info over Bluetooth, before the virtual
    // device is exposed.
    void prefetch() {
        for (const std::uint32_t address : kPrefetchedBlocks) {
            const auto request = proto::make_read_flash_block(proto::Transport::Bluetooth, address);
            if (auto response = controller.command(request.view(), kPrefetchTimeoutMs)) {
                proto::set_transport(*response, proto::Transport::Usb);
                flash_cache[address] = std::move(*response);
            }
        }
        const auto info = proto::make_firmware_info(proto::Transport::Bluetooth);
        if (auto response = controller.command(info.view(), kPrefetchTimeoutMs)) {
            proto::set_transport(*response, proto::Transport::Usb);
            firmware_info = std::move(*response);
        }
        char text[64];
        std::snprintf(text, sizeof(text), "cache: %zu/%zu flash blocks, firmware info %s", flash_cache.size(),
                      std::size(kPrefetchedBlocks), firmware_info ? "yes" : "no");
        log(text);
        std::lock_guard lock(stats_mutex);
        counters.left_stick = cached_stick(proto::flash::kUserLeftStick, proto::flash::kFactoryLeftStick);
        counters.right_stick = cached_stick(proto::flash::kUserRightStick, proto::flash::kFactoryRightStick);
        counters.left_stick_user = cached_user_stick(proto::flash::kUserLeftStick);
        counters.right_stick_user = cached_user_stick(proto::flash::kUserRightStick);
        if (firmware_info) {
            counters.firmware = proto::parse_firmware_info_response(*firmware_info);
        }
        if (const auto it = flash_cache.find(proto::flash::kFactoryInfo); it != flash_cache.end()) {
            if (const auto block = proto::parse_flash_block_response(it->second)) {
                counters.serial = proto::parse_serial_number(*block);
            }
        }
    }

    bool cached_user_stick(std::uint32_t user) const {
        const auto it = flash_cache.find(user);
        const auto block = it == flash_cache.end() ? std::nullopt : proto::parse_flash_block_response(it->second);
        return block && proto::parse_user_stick_block(*block).has_value();
    }

    // A stick's calibration from the cached blocks: the user's when it has one, the factory's otherwise.
    std::optional<proto::StickCalibration> cached_stick(std::uint32_t user, std::uint32_t factory) const {
        const auto block = [&](std::uint32_t address) -> std::optional<proto::ByteSpan> {
            const auto it = flash_cache.find(address);
            return it == flash_cache.end() ? std::nullopt : proto::parse_flash_block_response(it->second);
        };
        if (const auto b = block(user)) {
            if (const auto c = proto::parse_user_stick_block(*b)) {
                return c;
            }
        }
        if (const auto b = block(factory)) {
            return proto::parse_factory_stick_block(*b);
        }
        return std::nullopt;
    }

    // The console's headset sequence (or 18/04 00), on the command thread. The answers stay here.
    bool send_own(const char* what, const proto::CommandBuffer& request) {
        if (!controller.connected()) {
            return false;  // gone: nothing to switch, and no timeout to wait for
        }
        const auto response = controller.command(request.view(), kPrefetchTimeoutMs);
        log(std::string("headset ") + what + (response ? ": ok" : ": no answer"));
        return response.has_value();
    }

    void apply_headset(bool open) {
        if (open == headset_on) {
            return;
        }
        HeadsetHandler handler;
        {
            std::lock_guard lock(stats_mutex);
            handler = headset_handler;
        }
        const auto bt = proto::Transport::Bluetooth;
        if (open) {
            const bool ok = send_own("18/04 01 (output on)", proto::make_headset_output(bt, true)) &&
                            send_own("18/03 07 (Stable)", proto::make_headset_mode(bt, proto::HeadsetMode::Stable)) &&
                            send_own("17/02 (48 kHz, 2, 240)", proto::make_headset_stream_format(bt));
            if (!ok) {
                log("headset: the controller did not accept the sequence, no sound");
                return;
            }
            audio_off = false;
            headset_on = true;
            set_headset_stat(true);
            if (handler) {
                handler(true);
            }
            return;
        }
        headset_on = false;
        set_headset_stat(false);
        if (handler) {
            handler(false);
        }
        switch_audio_off_if_unused();
    }

    // 18/04 00 silences the controller's whole audio, the microphone included (27/11/2026: no
    // microphone packet after it): sent only once both the headphones and the microphone are
    // closed, and undone with 18/04 01 when the microphone opens again.
    void switch_audio_off_if_unused() {
        if (!headset_on && !microphone_on && !audio_off && !usb_audio) {
            send_own("18/04 00 (audio off)", proto::make_headset_output(proto::Transport::Bluetooth, false));
            audio_off = true;
        }
    }

    void apply_microphone(bool open) {
        if (open == microphone_on) {
            return;
        }
        if (open) {
            if (audio_off && send_own("18/04 01 (audio on, for the microphone)",
                                      proto::make_headset_output(proto::Transport::Bluetooth, true))) {
                audio_off = false;
            }
            assembler = proto::MicAssembler{};
            const bool ok = controller.set_microphone([this](const proto::HeadsetReport& report) {
                if (const auto packet = assembler.feed(report)) {
                    MicrophoneHandler handler;
                    {
                        std::lock_guard lock(stats_mutex);
                        handler = microphone_handler;
                        ++counters.microphone_packets;
                        counters.microphone_orphans = assembler.orphans();
                    }
                    if (handler) {
                        handler(*packet);
                    }
                }
            });
            log(ok ? "microphone: on" : "microphone: not available (" + controller.last_error() + ")");
            if (!ok) {
                return;
            }
        } else {
            controller.set_microphone({});
            log("microphone: off");
        }
        microphone_on = open;
        {
            std::lock_guard lock(stats_mutex);
            counters.microphone = open;
        }
        if (!open) {
            switch_audio_off_if_unused();
        }
    }

    void apply_usb_audio(bool usb) {
        usb_audio = usb;
        if (usb && audio_off && send_own("18/04 01 (audio on, played over USB)",
                                         proto::make_headset_output(proto::Transport::Bluetooth, true))) {
            audio_off = false;
        } else if (!usb) {
            switch_audio_off_if_unused();
        }
    }

    void set_headset_stat(bool on) {
        std::lock_guard lock(stats_mutex);
        counters.headset = on;
    }

    void answer_locally(const Bytes& command) {
        count(&Stats::commands_local);
        if (trace) {
            log(command_name(command) + " answered locally (USB only)");
        }
        device.push_command_response(usb_emu::canned_response(command).value_or(usb_emu::generic_ack(command)));
    }

    void command_loop() {
        std::unique_lock lock(mutex);
        while (running) {
            wake.wait(lock, [this] {
                return !running || !commands.empty() || headset_request.has_value() || microphone_request.has_value() ||
                       usb_audio_request.has_value() || identify_request.has_value() || player_leds_request.has_value() ||
                       power_off_request ||
                       rumble_test_request;
            });
            while (running && !commands.empty()) {
                Bytes command = std::move(commands.front());
                commands.pop_front();
                lock.unlock();
                handle_command(command);
                lock.lock();
            }
            if (running && usb_audio_request) {  // before the streams: no 18/04 00 when they close
                const bool usb = *usb_audio_request;
                usb_audio_request.reset();
                lock.unlock();
                apply_usb_audio(usb);
                lock.lock();
            }
            if (running && headset_request) {
                const bool open = *headset_request;
                headset_request.reset();
                lock.unlock();
                apply_headset(open);
                lock.lock();
            }
            if (running && microphone_request) {
                const bool open = *microphone_request;
                microphone_request.reset();
                lock.unlock();
                apply_microphone(open);
                lock.lock();
            }
            if (running && identify_request) {
                const std::uint8_t leds = *identify_request;
                identify_request.reset();
                lock.unlock();
                apply_identify(leds);
                lock.lock();
            }
            if (running && rumble_test_request) {
                rumble_test_request = false;
                lock.unlock();
                apply_rumble_test();
                lock.lock();
            }
            if (running && player_leds_request) {
                const std::uint8_t leds = *player_leds_request;
                player_leds_request.reset();
                lock.unlock();
                if (controller.connected()) {
                    (void)controller.command(proto::make_player_leds(proto::Transport::Bluetooth, leds).view(),
                                             kPrefetchTimeoutMs);
                }
                lock.lock();
            }
            if (running && power_off_request) {
                power_off_request = false;
                lock.unlock();
                if (controller.connected()) {
                    const auto response = controller.command(proto::make_power_off(proto::Transport::Bluetooth).view(),
                                                             kPrefetchTimeoutMs);
                    log(std::string("06/02 (power off) sent") + (response ? ", answered" : ", no answer"));
                }
                lock.lock();
            }
        }
    }

    // Each motor alone for 0.4 s, left first.
    void apply_rumble_test() {
        proto::HdRumble on;
        on.high_amp = on.low_amp = proto::scale_rumble_amplitude(0x8000);
        const proto::HdRumble off;
        for (const bool left : {true, false}) {
            for (int t = 0; t < 40 && controller.connected(); ++t) {  // the controller wants it refreshed
                controller.rumble(left ? on : off, left ? off : on);
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            controller.rumble(off, off);
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
        log("rumble test: left motor, then right motor");
    }

    // LEDs all on and a buzz, then off, three times; the player LEDs back.
    void apply_identify(std::uint8_t player_leds) {
        const auto bt = proto::Transport::Bluetooth;
        proto::HdRumble on;
        on.high_amp = on.low_amp = proto::scale_rumble_amplitude(0x8000);
        const proto::HdRumble off;
        for (int i = 0; i < 3 && controller.connected(); ++i) {
            (void)controller.command(proto::make_player_leds(bt, 0x0F).view(), kPrefetchTimeoutMs);
            for (int t = 0; t < 15; ++t) {  // the controller wants the rumble refreshed
                controller.rumble(on, on);
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            controller.rumble(off, off);
            (void)controller.command(proto::make_player_leds(bt, 0x00).view(), kPrefetchTimeoutMs);
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
        }
        (void)controller.command(proto::make_player_leds(bt, player_leds).view(), kPrefetchTimeoutMs);
        log("identify: LEDs blinked, three buzzes");
    }

    void rumble_loop() {
        std::unique_lock lock(mutex);
        while (running) {
            wake.wait(lock, [this] { return !running || rumble_report.has_value(); });
            if (!running) {
                break;
            }
            Bytes report = std::move(*rumble_report);
            rumble_report.reset();
            lock.unlock();
            if (controller.rumble_report(report)) {
                count(&Stats::rumble);
            }
            lock.lock();
        }
    }
};

Bridge::Bridge(transport::Transport& controller, usb_emu::Switch2Device& device)
    : impl_(std::make_unique<Impl>(controller, device)) {}

Bridge::~Bridge() { stop(); }

bool Bridge::start(std::string& error) {
    {
        std::lock_guard lock(impl_->mutex);
        if (impl_->running) {
            return true;
        }
        impl_->running = true;
    }
    auto* impl = impl_.get();
    impl->prefetch();
    impl->device.on_command([impl](protocol::ByteSpan command) {
        {
            std::lock_guard lock(impl->mutex);
            impl->commands.emplace_back(command.begin(), command.end());
        }
        impl->wake.notify_all();
    });
    impl->device.on_output_report([impl](protocol::ByteSpan report) {
        {
            std::lock_guard lock(impl->mutex);
            impl->rumble_report.emplace(report.begin(), report.end());
        }
        impl->wake.notify_all();
    });
    impl->device.on_audio_stream([impl](usb_emu::AudioStream stream, bool active) {
        {
            std::lock_guard lock(impl->mutex);
            if (stream == usb_emu::AudioStream::Headphones) {
                impl->host_headphones = active;
                impl->headset_request = impl->host_headphones || impl->headset_ready;
            } else {
                impl->microphone_request = active;
            }
        }
        impl->wake.notify_all();
    });
    impl->command_thread = std::thread([impl] { impl->command_loop(); });
    impl->rumble_thread = std::thread([impl] { impl->rumble_loop(); });
    if (!impl->controller.start([impl](const transport::InputReport& report) { impl->on_input(report); })) {
        error = "cannot start the controller's input reports: " + impl->controller.last_error();
        stop();
        return false;
    }
    return true;
}

void Bridge::stop() {
    {
        std::lock_guard lock(impl_->mutex);
        if (!impl_->running) {
            return;
        }
        impl_->running = false;
    }
    impl_->wake.notify_all();
    impl_->controller.stop();
    impl_->device.on_command(nullptr);
    impl_->device.on_output_report(nullptr);
    impl_->device.on_audio_stream(nullptr);
    if (impl_->command_thread.joinable()) {
        impl_->command_thread.join();
    }
    if (impl_->headset_on) {  // the command thread is over: tell the app, turn the output off
        impl_->apply_headset(false);
    }
    if (impl_->microphone_on) {
        impl_->apply_microphone(false);
    }
    if (impl_->rumble_thread.joinable()) {
        impl_->rumble_thread.join();
    }
}

void Bridge::set_trace(bool enabled) { impl_->trace = enabled; }

void Bridge::set_directinput_vertical_axes(bool enabled) { impl_->directinput_axes = enabled; }

void Bridge::on_headset(HeadsetHandler handler) {
    std::lock_guard lock(impl_->stats_mutex);
    impl_->headset_handler = std::move(handler);
}

void Bridge::set_headset_ready(bool ready) {
    {
        std::lock_guard lock(impl_->mutex);
        if (impl_->headset_ready == ready) {
            return;
        }
        impl_->headset_ready = ready;
        impl_->headset_request = impl_->host_headphones || impl_->headset_ready;
    }
    impl_->wake.notify_all();
}

void Bridge::set_usb_audio(bool usb) {
    {
        std::lock_guard lock(impl_->mutex);
        impl_->usb_audio_request = usb;
    }
    impl_->wake.notify_all();
}

void Bridge::on_input(InputHandler handler) { impl_->input_handler = std::move(handler); }

void Bridge::identify(std::uint8_t player_leds) {
    {
        std::lock_guard lock(impl_->mutex);
        impl_->identify_request = player_leds;
    }
    impl_->wake.notify_all();
}

void Bridge::test_rumble() {
    {
        std::lock_guard lock(impl_->mutex);
        impl_->rumble_test_request = true;
    }
    impl_->wake.notify_all();
}

void Bridge::set_player_leds(std::uint8_t leds) {
    {
        std::lock_guard lock(impl_->mutex);
        impl_->player_leds_request = leds;
    }
    impl_->wake.notify_all();
}

void Bridge::power_off() {
    {
        std::lock_guard lock(impl_->mutex);
        impl_->power_off_request = true;
    }
    impl_->wake.notify_all();
}

void Bridge::on_microphone(MicrophoneHandler handler) {
    std::lock_guard lock(impl_->stats_mutex);
    impl_->microphone_handler = std::move(handler);
}

void Bridge::on_log(LogHandler handler) {
    std::lock_guard lock(impl_->stats_mutex);
    impl_->log_handler = std::move(handler);
}

Bridge::Stats Bridge::stats() const {
    std::lock_guard lock(impl_->stats_mutex);
    Stats s = impl_->counters;
    s.reports = impl_->reports.load();
    s.report_id = impl_->report_id.load();
    s.vertical_axes_corrected = impl_->directinput_axes.load() && !impl_->sdl_reads_pro_report.load() &&
                                s.report_id == protocol::report_id::kPro;
    return s;
}

}  // namespace pad2link::bridge
