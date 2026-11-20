// HD rumble (output report 0x02).
//
// Encoding ported from SDL (src/joystick/hidapi/SDL_hidapi_switch2.c, zlib license,
// (C) Sam Lantinga; code contributed by Valve). Altered: rewritten in C++, separate
// left/right motors.
//
// Report layout: [0] report ID (0x02 over USB, 0x00 over Bluetooth)
//                [0x01..0x10] left motor block, [0x11..0x20] right motor block
// Motor block:   [0] 0x50 | sequence, [1..5] encoded frequencies/amplitudes, rest 0.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "pad2link/protocol/bytes.hpp"
#include "pad2link/protocol/report.hpp"

namespace pad2link::protocol {

inline constexpr std::uint16_t kRumbleDefaultHighFreq = 0x187;
inline constexpr std::uint16_t kRumbleDefaultLowFreq = 0x112;
inline constexpr std::uint16_t kRumbleMaxAmplitude = 29000;  // SDL clamps to protect the motors
inline constexpr std::size_t kRumbleReportSizeUsb = 64;
inline constexpr std::size_t kRumbleReportMinSize = 0x21;
inline constexpr unsigned kRumbleIntervalMs = 12;

struct HdRumble {
    std::uint16_t high_freq = kRumbleDefaultHighFreq;
    std::uint16_t high_amp = 0;
    std::uint16_t low_freq = kRumbleDefaultLowFreq;
    std::uint16_t low_amp = 0;
};

[[nodiscard]] std::array<std::uint8_t, 5> encode_hd_rumble(const HdRumble& rumble) noexcept;

// Scales a 0..65535 amplitude (SDL/XInput style) to the safe 0..kRumbleMaxAmplitude range.
[[nodiscard]] std::uint16_t scale_rumble_amplitude(std::uint16_t amplitude) noexcept;

// Writes a full report into `out` (zero-filled). Returns the size written, 0 if `out` is
// shorter than kRumbleReportMinSize.
std::size_t build_pro_rumble_report(MutableByteSpan out, Framing framing, std::uint8_t sequence,
                                    const HdRumble& left, const HdRumble& right) noexcept;

}  // namespace pad2link::protocol
