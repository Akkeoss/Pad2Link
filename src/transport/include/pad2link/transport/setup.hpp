// Controller setup on top of any Transport: identification, calibration and the USB start-up
// sequence. Portable (no OS headers): unit-tested on Linux with a fake transport fed with
// responses captured from a real controller.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "pad2link/protocol/calibration.hpp"
#include "pad2link/protocol/commands.hpp"
#include "pad2link/transport/transport.hpp"

namespace pad2link::transport {

struct DeviceInfo {
    std::optional<protocol::FirmwareInfo> firmware;
    std::optional<protocol::SerialNumber> serial;
    // User calibration when the controller has one, factory calibration otherwise.
    std::optional<protocol::StickCalibration> left_stick;
    std::optional<protocol::StickCalibration> right_stick;
    bool left_stick_user = false;
    bool right_stick_user = false;
    std::optional<std::array<float, 3>> gyro_bias;
    std::optional<std::array<float, 3>> accel_bias;
};

// True if `response` answers `request` (same command and subcommand). The status byte is not
// checked: some commands (01/01, 08/02) answer with 0x04 instead of 0x01 and still work.
[[nodiscard]] bool is_response_to(protocol::ByteSpan response, protocol::ByteSpan request) noexcept;

// Reads firmware version, serial number and calibration. Read-only commands only.
[[nodiscard]] DeviceInfo read_device_info(Transport& transport);

struct InitResult {
    std::size_t sent = 0;
    std::size_t answered = 0;

    [[nodiscard]] bool complete() const noexcept { return sent != 0 && sent == answered; }
};

// SDL's USB start-up sequence, report 0x09 selection, HID output start, then player LEDs
// (protocol::kPlayerLedPatterns). Afterwards the controller streams input reports on the HID
// interface and accepts rumble, even once the command interface is released.
InitResult initialize_usb(Transport& transport, std::uint8_t player_leds);

// Bluetooth start-up, in the order the console uses after connecting (ndeadly's capture,
// pairing excluded): 07/01, feature mask 0x2F set, rumble setup (0A/08), feature mask enabled,
// player LEDs. Input reports flow once their characteristic notifications are enabled.
InitResult initialize_ble(Transport& transport, std::uint8_t player_leds);

// Selects the input report streamed by the controller: 0x09 (Pro) or 0x05 (unified, with IMU).
bool select_input_report(Transport& transport, std::uint8_t report_id);

}  // namespace pad2link::transport
