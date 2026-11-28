// Input report parsing.
//
// Over USB every report starts with its report ID. Over Bluetooth LE the ID is omitted
// (the characteristic tells which report it is), otherwise the bytes are identical.
// All offsets below are given WITHOUT the report ID (Bluetooth framing).
//
// Report 0x09 ("Pro"):  0x00 counter, 0x01 power, 0x02-0x04 buttons, 0x05-0x0A sticks,
//                        0x0C NFC, 0x0D headset state, 0x0E motion format, 0x0F.. motion.
// Report 0x05 (unified): 0x00 counter u32, 0x04-0x07 buttons, 0x0A-0x0F sticks,
//                        0x1F battery mV, 0x2A IMU timestamp, 0x30 accel, 0x36 gyro.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "pad2link/protocol/bytes.hpp"

namespace pad2link::protocol {

// Canonical button bits used throughout Pad2Link (same bit order as report 0x09).
namespace button {
inline constexpr std::uint32_t kB = 1u << 0;
inline constexpr std::uint32_t kA = 1u << 1;
inline constexpr std::uint32_t kY = 1u << 2;
inline constexpr std::uint32_t kX = 1u << 3;
inline constexpr std::uint32_t kR = 1u << 4;
inline constexpr std::uint32_t kZR = 1u << 5;
inline constexpr std::uint32_t kPlus = 1u << 6;
inline constexpr std::uint32_t kRightStick = 1u << 7;
inline constexpr std::uint32_t kDown = 1u << 8;
inline constexpr std::uint32_t kRight = 1u << 9;
inline constexpr std::uint32_t kLeft = 1u << 10;
inline constexpr std::uint32_t kUp = 1u << 11;
inline constexpr std::uint32_t kL = 1u << 12;
inline constexpr std::uint32_t kZL = 1u << 13;
inline constexpr std::uint32_t kMinus = 1u << 14;
inline constexpr std::uint32_t kLeftStick = 1u << 15;
inline constexpr std::uint32_t kHome = 1u << 16;
inline constexpr std::uint32_t kCapture = 1u << 17;
inline constexpr std::uint32_t kGR = 1u << 18;
inline constexpr std::uint32_t kGL = 1u << 19;
inline constexpr std::uint32_t kC = 1u << 20;

inline constexpr std::uint32_t kAll = (1u << 21) - 1;
}  // namespace button

// Short label for a single button bit ("A", "ZL", "GL", ...), or "?" if unknown.
[[nodiscard]] const char* button_name(std::uint32_t bit) noexcept;

enum class Framing : std::uint8_t {
    WithReportId,     // USB
    WithoutReportId,  // Bluetooth LE
};

struct StickRaw {
    std::uint16_t x = 0;  // 12-bit, uncalibrated
    std::uint16_t y = 0;
};

struct PowerInfo {
    std::uint8_t battery_level = 0;  // 0..9
    bool charging = false;
    bool external_power = false;
};

// Battery charge estimates, in percent. From the 0..9 level of report 0x09 (steps of about 11 %),
// or from the cell voltage of report 0x05 (typical Li-ion discharge curve, 3.30 V empty, 4.20 V
// full; approximate, and high while charging).
[[nodiscard]] std::uint8_t battery_percent_from_level(std::uint8_t level) noexcept;
[[nodiscard]] std::uint8_t battery_percent_from_mv(std::uint16_t millivolts) noexcept;

struct ImuRaw {
    std::uint32_t timestamp_us = 0;
    std::array<std::int16_t, 3> accel{};  // +-8 G full scale (raw axis order of the report)
    std::array<std::int16_t, 3> gyro{};   // +-2000 dps full scale
};

inline constexpr std::size_t kMotionBlockSize = 0x28;
inline constexpr std::size_t kHeadsetAudioChunkSize = 0x32;

struct InputState {
    std::uint8_t report_id = 0;
    std::uint32_t counter = 0;
    std::uint32_t buttons = 0;  // button:: bits
    StickRaw left;
    StickRaw right;

    std::optional<PowerInfo> power;        // report 0x09
    std::optional<std::uint16_t> battery_mv;  // report 0x05
    std::uint8_t headset_state = 0;        // 0 none, 0x05/0x0D headphones, 0x07/0x0F headset + mic

    // Report 0x09 motion block (format 30 = USB quaternion, 40 = Bluetooth, undocumented).
    std::uint8_t motion_format = 0;
    std::array<std::uint8_t, kMotionBlockSize> motion{};

    std::optional<ImuRaw> imu;  // report 0x05 only (documented IMU block)

    [[nodiscard]] bool pressed(std::uint32_t bit) const noexcept { return (buttons & bit) != 0; }
};

// Headset state byte: bit 0 = something in the jack, bit 1 = with a microphone (0x05 headphones,
// 0x07 headset with microphone). Bit 2 also appears without anything in the jack while the audio
// is on (27/11/2026: "plugged" with no headset), bit 3 marks the first audio chunk in the headset
// report, and the high nibble counts while the headset plays (probably the playback buffer:
// 0x67, 0x77...).
[[nodiscard]] constexpr bool headset_connected(std::uint8_t headset_state) noexcept { return (headset_state & 0x01) != 0; }
[[nodiscard]] constexpr bool headset_has_microphone(std::uint8_t headset_state) noexcept {
    return (headset_state & 0x03) == 0x03;
}

// Report 0x09. Needs at least 0x0F bytes (Bluetooth framing); the motion block is copied
// when present.
[[nodiscard]] std::optional<InputState> parse_pro_report(ByteSpan data, Framing framing) noexcept;

// Report 0x05. Needs at least 0x3C bytes (Bluetooth framing).
[[nodiscard]] std::optional<InputState> parse_unified_report(ByteSpan data, Framing framing) noexcept;

// USB: dispatches on the leading report ID (0x05 or 0x09).
[[nodiscard]] std::optional<InputState> parse_usb_report(ByteSpan data) noexcept;

// Bluetooth headset report (characteristic ...c0f9, firmware >= 2.0.0): report 0x09 with the
// audio inserted after its headset state (0x0D, bit 3 set on a packet's first chunk): length at
// 0x0E, 0x32 bytes of Opus audio from 0x0F, then report 0x09 from its 0x0E on (motion format at
// 0x41: 28/11/2026, the motion format 40 read as the jack state when 0x34 bytes were removed).
// Two consecutive chunks form one 100-byte Opus packet (48 kHz, mono, 20 ms).
inline constexpr std::size_t kHeadsetAudioInsertOffset = 0x0E;
inline constexpr std::size_t kHeadsetAudioInsertSize = 1 + kHeadsetAudioChunkSize;  // length + audio
struct HeadsetReport {
    InputState state;
    std::uint8_t audio_length = 0;
    std::array<std::uint8_t, kHeadsetAudioChunkSize> audio{};
};

[[nodiscard]] std::optional<HeadsetReport> parse_pro_headset_report(ByteSpan data) noexcept;

}  // namespace pad2link::protocol
