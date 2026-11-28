// Builders for the commands Pad2Link sends. Byte layouts are checked against SDL and
// ndeadly's captures in tests/protocol/commands_test.cpp.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "pad2link/protocol/command.hpp"

namespace pad2link::protocol {

[[nodiscard]] CommandBuffer make_set_feature_mask(Transport transport, std::uint8_t mask) noexcept;   // 0C/02
[[nodiscard]] CommandBuffer make_enable_features(Transport transport, std::uint8_t mask) noexcept;    // 0C/04
[[nodiscard]] CommandBuffer make_select_input_report(Transport transport, std::uint8_t report) noexcept;  // 03/0A
[[nodiscard]] CommandBuffer make_usb_start_hid_output() noexcept;                                     // 03/0D (USB)
[[nodiscard]] CommandBuffer make_player_leds(Transport transport, std::uint8_t mask) noexcept;        // 09/07
[[nodiscard]] CommandBuffer make_play_vibration_sample(Transport transport, std::uint8_t sample) noexcept;  // 0A/02
[[nodiscard]] CommandBuffer make_power_off(Transport transport) noexcept;  // 06/02, twelve zero bytes: switches it off
[[nodiscard]] CommandBuffer make_read_flash_block(Transport transport, std::uint32_t address) noexcept;     // 02/01
// Variable-length read (02/04). Fails (size == 0) if `length` exceeds the transport limit.
[[nodiscard]] CommandBuffer make_read_memory(Transport transport, std::uint32_t address, std::uint8_t length) noexcept;
[[nodiscard]] CommandBuffer make_firmware_info(Transport transport) noexcept;  // 10/01

// Headset output over Bluetooth: the console's sequence before the stream (switch2-pico, from a
// decrypted console capture; validated by Pad2Link on 27/11/2026). 18/04 01 turns the jack
// output on (00 mutes it), 18/03 sets the audio mode, 17/02 announces the stream (48000 Hz,
// 2 channels, 240-byte packets).
enum class HeadsetMode : std::uint8_t {
    Stable = 0x07,      // about 155 ms of buffering (console default)
    LowLatency = 0x02,  // about 68 ms
};
[[nodiscard]] CommandBuffer make_headset_output(Transport transport, bool on) noexcept;            // 18/04
[[nodiscard]] CommandBuffer make_headset_mode(Transport transport, HeadsetMode mode) noexcept;     // 18/03
[[nodiscard]] CommandBuffer make_headset_stream_format(Transport transport) noexcept;               // 17/02

// Player LED patterns used by SDL for player 1..8 (bit 0 = leftmost LED).
inline constexpr std::array<std::uint8_t, 8> kPlayerLedPatterns = {0x1, 0x3, 0x7, 0xF, 0x9, 0x5, 0xD, 0x6};

// The USB initialisation sequence sent by SDL before the HID reports start
// (followed by make_select_input_report(Usb, 0x09) and make_usb_start_hid_output()).
inline constexpr std::size_t kUsbInitCommandCount = 8;
[[nodiscard]] std::array<CommandBuffer, kUsbInitCommandCount> make_usb_init_sequence() noexcept;

// --- Responses ----------------------------------------------------------------------------

// Response to make_read_flash_block: the 0x40 data bytes (points into `response`).
[[nodiscard]] std::optional<ByteSpan> parse_flash_block_response(ByteSpan response) noexcept;

struct Version {
    std::uint8_t major = 0;
    std::uint8_t minor = 0;
    std::uint8_t micro = 0;

    friend constexpr auto operator<=>(const Version&, const Version&) = default;
};

enum class ControllerType : std::uint8_t {
    JoyConLeft = 0x00,
    JoyConRight = 0x01,
    Pro = 0x02,
    GameCube = 0x03,
};

struct FirmwareInfo {
    Version firmware;
    std::uint8_t controller_type = 0xFF;
    Version bluetooth_patch;
    std::optional<Version> dsp;  // only present on updated Pro Controllers

    // Headset audio over Bluetooth needs controller firmware 2.0.0 or newer.
    [[nodiscard]] bool supports_bluetooth_headset() const noexcept { return firmware >= Version{2, 0, 0}; }
};

[[nodiscard]] std::optional<FirmwareInfo> parse_firmware_info_response(ByteSpan response) noexcept;

}  // namespace pad2link::protocol
