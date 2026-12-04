#include "pad2link/session_win/usb_session.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <thread>
#include <utility>

#include "pad2link/protocol/commands.hpp"
#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/motion.hpp"
#include "pad2link/session_win/usb_presence.hpp"
#include "pad2link/transport/setup.hpp"
#include "pad2link/usb_win/usb_transport.hpp"

namespace pad2link::session_win {

namespace proto = pad2link::protocol;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

namespace {

std::string narrow(const std::wstring& text) {  // ASCII IDs
    std::string out;
    out.reserve(text.size());
    for (const wchar_t c : text) {
        out += static_cast<char>(c);
    }
    return out;
}

}  // namespace

struct UsbSession::Impl {
    mutable std::mutex mutex;  // status, handlers, report state
    UsbSessionStatus current;
    LogHandler log_handler;
    StatusHandler status_handler;
    InputHandler input_handler;  // set before run()
    bool identify_request = false;
    bool rumble_test_request = false;
    std::uint8_t player_leds = proto::kPlayerLedPatterns[0];  // under `mutex`
    bool player_request = false;
    Clock::time_point last_report{};
    Clock::time_point last_parse{};
    bool changed = false;  // something to publish (set by the report thread)
    // Report 0x09's motion clock (format 30) and when it last moved: it stops when the controller
    // switches its IMU off.
    std::uint16_t motion_tick = 0;
    Clock::time_point motion_moved{};

    std::unique_ptr<transport::Transport> usb;
    std::wstring instance;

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

    void publish() {
        UsbSessionStatus copy;
        StatusHandler handler;
        {
            std::lock_guard lock(mutex);
            changed = false;
            copy = current;
            handler = status_handler;
        }
        if (handler) {
            handler(copy);
        }
    }

    // Input reports (HID thread): battery and jack, read every 250 ms at most.
    void on_report(const transport::InputReport& report) {
        if (input_handler) {
            input_handler(report);
        }
        const auto now = Clock::now();
        std::lock_guard lock(mutex);
        last_report = now;
        if (!report.bytes.empty() && report.bytes[0] != current.report_id) {
            current.report_id = report.bytes[0];
            changed = true;
        }
        const auto& b = report.bytes;
        if (b.size() > 17 && b[0] == proto::report_id::kPro && b[15] == proto::kMotionFormatUsb) {
            const auto tick = static_cast<std::uint16_t>(b[16] | ((b[17] & 0x0F) << 8));
            if (tick != motion_tick) {
                motion_tick = tick;
                motion_moved = now;
            }
        }
        if (now - last_parse < 250ms) {
            return;
        }
        last_parse = now;
        if (const auto state = proto::parse_usb_report(report.bytes)) {
            const auto before_power = current.power;
            const auto before_jack = current.headset_state;
            if (state->power) {
                current.power = state->power;
                current.headset_state = state->headset_state;
            }
            if (state->battery_mv) {
                current.battery_mv = state->battery_mv;
            }
            const auto same_power = [](const std::optional<proto::PowerInfo>& lhs, const std::optional<proto::PowerInfo>& rhs) {
                return lhs.has_value() == rhs.has_value() &&
                       (!lhs || (lhs->battery_level == rhs->battery_level && lhs->charging == rhs->charging));
            };
            if (!same_power(before_power, current.power) || before_jack != current.headset_state) {
                changed = true;
            }
        }
    }

    // The start-up over the command interface, held only for it. False when another program
    // (Steam) holds the interface: that program does the start-up itself.
    bool start_up() {
        if (!usb->acquire_commands()) {
            return false;
        }
        const auto init = transport::initialize_usb(*usb, leds());
        const auto info = transport::read_device_info(*usb);  // read-only: the sticks' calibration
        usb->release_commands();
        {
            std::lock_guard lock(mutex);
            current.left_stick = info.left_stick;
            current.right_stick = info.right_stick;
            current.left_stick_user = info.left_stick_user;
            current.right_stick_user = info.right_stick_user;
            current.firmware = info.firmware;
            current.serial = info.serial;
            changed = true;
        }
        log("USB start-up: " + std::to_string(init.answered) + "/" + std::to_string(init.sent) +
            " commands answered (the controller leaves Bluetooth)");
        return true;
    }

    void open(const std::wstring& id) {
        for (const auto& paths : usb_win::enumerate_controllers()) {
            if (_wcsicmp(paths.device_instance.c_str(), id.c_str()) != 0) {
                continue;  // the virtual controller has the same IDs
            }
            std::string error;
            usb = usb_win::open_usb_transport(paths, error);
            if (!usb) {
                log("USB: cannot open the controller: " + error);
                return;
            }
            instance = id;
            log("controller plugged over USB (" + narrow(id) + ")");
            // Plugged before the start-up: the Bluetooth link drops during it, and the daemon
            // must know the cable takes over (no detour through the user's devices).
            {
                std::lock_guard lock(mutex);
                current = UsbSessionStatus{};
                current.plugged = true;
                last_report = Clock::now();
                motion_moved = last_report;
            }
            publish();
            if (!start_up()) {
                log("USB: command interface busy (Steam?): it does the start-up itself");
            }
            usb->start([this](const transport::InputReport& r) { on_report(r); });
            return;
        }
    }

    [[nodiscard]] std::uint8_t leds() const {
        std::lock_guard lock(mutex);
        return player_leds;
    }

    // The player number's LEDs, when the command interface is free.
    void apply_player() {
        if (usb->acquire_commands()) {
            (void)usb->command(proto::make_player_leds(proto::Transport::Usb, leds()).view(), 500);
            usb->release_commands();
        }
    }

    // LEDs all on and a buzz, then off, three times; the player's LEDs back. The rumble goes over the
    // shared HID interface, the LEDs only with the command interface (not while Steam holds it).
    void identify() {
        const bool commands = usb->acquire_commands();
        proto::HdRumble on;
        on.high_amp = on.low_amp = proto::scale_rumble_amplitude(0x8000);
        const proto::HdRumble off;
        for (int i = 0; i < 3; ++i) {
            if (commands) {
                (void)usb->command(proto::make_player_leds(proto::Transport::Usb, 0x0F).view(), 500);
            }
            for (int t = 0; t < 15; ++t) {
                usb->rumble(on, on);
                std::this_thread::sleep_for(10ms);
            }
            usb->rumble(off, off);
            if (commands) {
                (void)usb->command(proto::make_player_leds(proto::Transport::Usb, 0x00).view(), 500);
            }
            std::this_thread::sleep_for(150ms);
        }
        if (commands) {
            (void)usb->command(proto::make_player_leds(proto::Transport::Usb, leds()).view(), 500);
            usb->release_commands();
        }
        log(commands ? "identify: LEDs blinked, three buzzes" : "identify: three buzzes (the command interface is busy: no LEDs)");
    }

    // Each motor alone for 0.4 s, left first (over the shared HID interface).
    void test_rumble() {
        proto::HdRumble on;
        on.high_amp = on.low_amp = proto::scale_rumble_amplitude(0x8000);
        const proto::HdRumble off;
        for (const bool left : {true, false}) {
            for (int t = 0; t < 40; ++t) {
                usb->rumble(left ? on : off, left ? off : on);
                std::this_thread::sleep_for(10ms);
            }
            usb->rumble(off, off);
            std::this_thread::sleep_for(250ms);
        }
        log("rumble test: left motor, then right motor");
    }

    void close() {
        if (usb) {
            usb->stop();
            usb.reset();
            log("controller unplugged from USB");
        }
        instance.clear();
        {
            std::lock_guard lock(mutex);
            current = UsbSessionStatus{};
        }
        publish();
    }
};

UsbSession::UsbSession() : impl_(std::make_unique<Impl>()) {}

UsbSession::~UsbSession() {
    if (impl_->usb) {
        impl_->usb->stop();
    }
}

void UsbSession::on_log(LogHandler handler) {
    std::lock_guard lock(impl_->mutex);
    impl_->log_handler = std::move(handler);
}

void UsbSession::on_status(StatusHandler handler) {
    std::lock_guard lock(impl_->mutex);
    impl_->status_handler = std::move(handler);
}

bool UsbSession::test_rumble() {
    std::lock_guard lock(impl_->mutex);
    if (!impl_->current.plugged) {
        return false;
    }
    impl_->rumble_test_request = true;
    return true;
}

void UsbSession::set_player(int player) {
    std::lock_guard lock(impl_->mutex);
    impl_->player_leds = proto::kPlayerLedPatterns[static_cast<std::size_t>(std::clamp(player, 1, 8) - 1)];
    impl_->player_request = impl_->current.plugged;
}

bool UsbSession::identify() {
    std::lock_guard lock(impl_->mutex);
    if (!impl_->current.plugged) {
        return false;
    }
    impl_->identify_request = true;
    return true;
}

void UsbSession::on_input(InputHandler handler) {
    std::lock_guard lock(impl_->mutex);
    impl_->input_handler = std::move(handler);
}

void UsbSession::run(const std::function<bool()>& stopping) {
    auto& d = *impl_;
    auto next_presence = Clock::now();
    auto next_steam_check = Clock::now() + 2s;
    auto next_feature_check = Clock::now();
    while (!stopping()) {
        std::this_thread::sleep_for(250ms);
        const auto now = Clock::now();
        if (now >= next_presence) {  // about 1 ms of PnP queries once a second
            next_presence = now + 1s;
            const auto id = physical_controller_instance();
            if (!id.empty() && !d.usb) {
                d.open(id);
            } else if (d.usb && (id.empty() || _wcsicmp(id.c_str(), d.instance.c_str()) != 0)) {
                d.close();
            }
        }
        if (!d.usb) {
            continue;
        }
        bool identify = false, rumble_test = false, player = false;
        {
            std::lock_guard lock(d.mutex);
            identify = std::exchange(d.identify_request, false);
            rumble_test = std::exchange(d.rumble_test_request, false);
            player = std::exchange(d.player_request, false);
        }
        if (player) {
            d.apply_player();
        }
        if (identify) {
            d.identify();
        }
        if (rumble_test) {
            d.test_rumble();
        }
        bool ready = false, publish = false, motion_stopped = false;
        std::uint8_t report_id = 0;
        {
            std::lock_guard lock(d.mutex);
            ready = now - d.last_report < 1s;
            motion_stopped = now - d.motion_moved > 1s;
            if (ready != d.current.ready) {
                d.current.ready = ready;
                d.changed = true;
            }
            publish = d.changed;
            report_id = d.current.report_id;
        }
        if (publish) {
            d.publish();
        }
        // The controller switched its IMU and rumble off (when it left Bluetooth after the
        // start-up): on again, unless Steam holds the controller (it does its own start-up).
        if (ready && report_id == proto::report_id::kPro && motion_stopped && now >= next_feature_check) {
            next_feature_check = now + 5s;
            if (!steam_running() && d.usb->acquire_commands()) {
                const auto result = transport::enable_usb_features(*d.usb);
                d.usb->release_commands();
                d.log("USB: IMU and rumble off, switched on again (" + std::to_string(result.answered) + "/" +
                      std::to_string(result.sent) + " commands answered)");
            }
        }
        // Steam leaves report 0x05 behind: once it lets the command interface go, 0x09 again
        // (not before Steam is closed: it may let the interface go for a moment while it still
        // reads report 0x05).
        if (now >= next_steam_check) {
            next_steam_check = now + 3s;
            if (report_id == proto::report_id::kUnified && !steam_running() && d.usb->acquire_commands()) {
                const bool ok = d.usb->switch_input_report(proto::report_id::kPro);
                d.usb->release_commands();
                d.log(ok ? "USB: report 0x09 selected again (Steam let the controller go)"
                         : "USB: could not select report 0x09 again");
            }
        }
    }
    if (d.usb) {
        d.usb->stop();
        d.usb.reset();
    }
}

UsbSessionStatus UsbSession::status() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->current;
}

}  // namespace pad2link::session_win
