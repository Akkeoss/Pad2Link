// Factory / user calibration stored in the controller's flash.
//
// Stick calibration logic ported from SDL (src/joystick/hidapi/SDL_hidapi_switch2.c,
// zlib license, (C) Sam Lantinga; code contributed by Valve). Altered: rewritten in C++.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "pad2link/protocol/bytes.hpp"

namespace pad2link::protocol {

// `max` and `min` are ranges relative to `neutral` (not absolute positions).
struct AxisCalibration {
    std::uint16_t neutral = 0;
    std::uint16_t max = 0;
    std::uint16_t min = 0;

    [[nodiscard]] bool valid() const noexcept { return neutral != 0 && max != 0 && min != 0; }
};

struct StickCalibration {
    AxisCalibration x;
    AxisCalibration y;
};

inline constexpr std::size_t kStickCalibrationSize = 9;

// Six packed 12-bit values: x.neutral, y.neutral, x.max, y.max, x.min, y.min.
[[nodiscard]] std::optional<StickCalibration> parse_stick_calibration(ByteSpan data) noexcept;

// Factory block (0x13080 / 0x130C0): calibration at +0x28.
[[nodiscard]] std::optional<StickCalibration> parse_factory_stick_block(ByteSpan block) noexcept;

// User block (0x1FC040 / 0x1FC080): only valid when it starts with the B2 A1 magic.
[[nodiscard]] std::optional<StickCalibration> parse_user_stick_block(ByteSpan block) noexcept;

// Maps a raw 12-bit axis value to [-1, 1]. Falls back to a linear 0..4096 mapping when the
// calibration is missing.
[[nodiscard]] float apply_axis_calibration(const AxisCalibration& cal, std::uint16_t raw) noexcept;

struct ImuBias {
    std::array<float, 3> gyro{};   // from 0x13040 (+4, +8, +12)
    std::array<float, 3> accel{};  // from 0x13100 (+12, +16, +20)
};

[[nodiscard]] std::optional<std::array<float, 3>> parse_gyro_bias_block(ByteSpan block) noexcept;
[[nodiscard]] std::optional<std::array<float, 3>> parse_accel_bias_block(ByteSpan block) noexcept;

// Serial number from the factory info block (0x13000, ASCII at +2, up to 16 chars).
using SerialNumber = std::array<char, 17>;
[[nodiscard]] std::optional<SerialNumber> parse_serial_number(ByteSpan block) noexcept;

}  // namespace pad2link::protocol
