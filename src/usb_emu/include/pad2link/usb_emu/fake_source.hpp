// Fake controller behind the virtual device, to test the USB side without Bluetooth (step 5):
// answers commands with the real controller's captured responses, follows the report selection
// (03/0A), and streams input reports every 4 ms (like the real one over USB) with the A button
// pressed half a second every two seconds so that joy.cpl and Steam show something happening.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <thread>

#include "pad2link/usb_emu/switch2_device.hpp"

namespace pad2link::usb_emu {

class FakeSource {
public:
    explicit FakeSource(Switch2Device& device);
    ~FakeSource();
    FakeSource(const FakeSource&) = delete;
    FakeSource& operator=(const FakeSource&) = delete;

    void start();
    void stop();

    [[nodiscard]] std::size_t commands() const noexcept { return commands_.load(); }
    [[nodiscard]] std::size_t unknown_commands() const noexcept { return unknown_commands_.load(); }
    [[nodiscard]] std::size_t rumble_reports() const noexcept { return rumble_reports_.load(); }
    [[nodiscard]] std::uint8_t report_id() const noexcept { return report_id_.load(); }

private:
    void answer(protocol::ByteSpan command);
    void run();

    Switch2Device& device_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<std::uint8_t> report_id_{0x09};
    std::atomic<std::size_t> commands_{0};
    std::atomic<std::size_t> unknown_commands_{0};
    std::atomic<std::size_t> rumble_reports_{0};
};

}  // namespace pad2link::usb_emu
