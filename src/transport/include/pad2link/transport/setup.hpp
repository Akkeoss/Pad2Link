// Controller setup on top of any Transport: identification, calibration and the USB start-up
// sequence. Portable (no OS headers): unit-tested on Linux with a fake transport fed with
// responses captured from a real controller.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "pad2link/protocol/calibration.hpp"
#include "pad2link/protocol/commands.hpp"
#include "pad2link/protocol/pairing.hpp"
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

// The features part of the USB start-up again: feature mask, rumble setup (0A/08), feature mask
// enabled. Some seconds after the start-up, when it leaves Bluetooth, the controller switches its
// IMU and rumble off (28/11/2026): report 0x09's motion clock stops and the motors stay still.
InitResult enable_usb_features(Transport& transport);

// Bluetooth start-up, in the order the console uses after connecting (ndeadly's capture,
// pairing excluded): 07/01, feature mask 0x2F set, rumble setup (0A/08), feature mask enabled,
// player LEDs. Input reports flow once their characteristic notifications are enabled.
InitResult initialize_ble(Transport& transport, std::uint8_t player_leds);

// Pairing zone (0x1FA000, two 0x40-byte flash blocks). Read-only; nullopt if unanswered.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> read_pairing_info(Transport& transport);

// `block_count` consecutive 0x40-byte flash blocks from `address` (read command 02/01, read-only);
// stops at the first unanswered block (the result may be shorter), nullopt if none answered.
// `progress` gets the number of blocks read so far.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> read_flash(Transport& transport, std::uint32_t address,
                                                                 std::size_t block_count,
                                                                 const std::function<void(std::size_t)>& progress = {});

// `block_count` consecutive 0x40-byte blocks of the pairing zone, from 0x1FA000. Read-only;
// stops at the first unanswered block (the result may be shorter), nullopt if none answered.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> read_pairing_zone(Transport& transport,
                                                                        std::size_t block_count);

struct PairingResult {
    bool addresses = false;   // 15/01 answered
    bool keys = false;        // 15/04 answered
    bool b1_matches = false;  // its answer contains the documented fixed key half B1
    bool confirmed = false;   // 15/02 answered
    bool b2_matches = false;  // its answer contains B2 = AES(LTK, A2) as computed here
    bool finalized = false;   // 15/03 answered
    protocol::Key128 ltk{};

    [[nodiscard]] bool complete() const noexcept { return addresses && keys && confirmed && finalized; }
};

// Nintendo pairing (command 0x15) with `host`, over Bluetooth: afterwards the controller
// advertises reconnections to this host when a button is pressed. `a1` and `a2` are random
// 16-byte values chosen by the caller. WRITES the host address and key to the controller's
// pairing zone: only with the user's consent. Stops at the first unanswered step.
PairingResult pair_with_host(Transport& transport, const protocol::BdAddr& host, const protocol::Key128& a1,
                             const protocol::Key128& a2);

// Selects the input report streamed by the controller: 0x09 (Pro) or 0x05 (unified, with IMU).
bool select_input_report(Transport& transport, std::uint8_t report_id);

}  // namespace pad2link::transport
