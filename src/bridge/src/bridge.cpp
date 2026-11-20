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
    std::optional<Bytes> rumble_report;  // newest wins
    bool running = false;
    std::thread command_thread;
    std::thread rumble_thread;

    std::map<std::uint32_t, Bytes> flash_cache;  // address -> answer in USB framing
    std::optional<Bytes> firmware_info;          // 10/01 answer in USB framing
    std::atomic<bool> trace{false};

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

    void on_input(const transport::InputReport& report) {
        std::array<std::uint8_t, kUsbReportSize> usb{};  // HID reports are exactly 64 bytes
        std::copy_n(report.bytes.begin(), std::min(report.bytes.size(), usb.size()), usb.begin());
        device.push_input_report(usb);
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
            device.push_command_response(*response);
            count(&Stats::commands_forwarded);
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
        device.push_command_response(response);
        count(&Stats::commands_cached);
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
            wake.wait(lock, [this] { return !running || !commands.empty(); });
            while (running && !commands.empty()) {
                Bytes command = std::move(commands.front());
                commands.pop_front();
                lock.unlock();
                handle_command(command);
                lock.lock();
            }
        }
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
    if (impl_->command_thread.joinable()) {
        impl_->command_thread.join();
    }
    if (impl_->rumble_thread.joinable()) {
        impl_->rumble_thread.join();
    }
}

void Bridge::set_trace(bool enabled) { impl_->trace = enabled; }

void Bridge::on_log(LogHandler handler) {
    std::lock_guard lock(impl_->stats_mutex);
    impl_->log_handler = std::move(handler);
}

Bridge::Stats Bridge::stats() const {
    std::lock_guard lock(impl_->stats_mutex);
    Stats s = impl_->counters;
    s.reports = impl_->reports.load();
    s.report_id = impl_->report_id.load();
    return s;
}

}  // namespace pad2link::bridge
