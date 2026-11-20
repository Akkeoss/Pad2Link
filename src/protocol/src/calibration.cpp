// Stick calibration parsing and mapping ported from SDL_hidapi_switch2.c (zlib license).
// Altered source: rewritten in C++ for Pad2Link.
#include "pad2link/protocol/calibration.hpp"

#include <algorithm>

#include "pad2link/protocol/ids.hpp"

namespace pad2link::protocol {

std::optional<StickCalibration> parse_stick_calibration(ByteSpan data) noexcept {
    if (data.size() < kStickCalibrationSize) {
        return std::nullopt;
    }
    const auto neutral = unpack_12bit_pair(data, 0);
    const auto max = unpack_12bit_pair(data, 3);
    const auto min = unpack_12bit_pair(data, 6);
    return StickCalibration{
        {neutral.first, max.first, min.first},
        {neutral.second, max.second, min.second},
    };
}

std::optional<StickCalibration> parse_factory_stick_block(ByteSpan block) noexcept {
    if (block.size() < flash::kStickCalibrationOffset + kStickCalibrationSize) {
        return std::nullopt;
    }
    return parse_stick_calibration(block.subspan(flash::kStickCalibrationOffset));
}

std::optional<StickCalibration> parse_user_stick_block(ByteSpan block) noexcept {
    if (block.size() < 2 + kStickCalibrationSize || block[0] != flash::kUserCalibrationMagic0 ||
        block[1] != flash::kUserCalibrationMagic1) {
        return std::nullopt;
    }
    return parse_stick_calibration(block.subspan(2));
}

float apply_axis_calibration(const AxisCalibration& cal, std::uint16_t raw) noexcept {
    float value = static_cast<float>(raw);
    if (cal.valid()) {
        value -= static_cast<float>(cal.neutral);
        value /= value < 0.0f ? static_cast<float>(cal.min) : static_cast<float>(cal.max);
    } else {
        value = value / 4096.0f * 2.0f - 1.0f;
    }
    return std::clamp(value, -1.0f, 1.0f);
}

std::optional<std::array<float, 3>> parse_gyro_bias_block(ByteSpan block) noexcept {
    if (block.size() < 16) {
        return std::nullopt;
    }
    return std::array<float, 3>{read_f32le(block, 4), read_f32le(block, 8), read_f32le(block, 12)};
}

std::optional<std::array<float, 3>> parse_accel_bias_block(ByteSpan block) noexcept {
    if (block.size() < 24) {
        return std::nullopt;
    }
    return std::array<float, 3>{read_f32le(block, 12), read_f32le(block, 16), read_f32le(block, 20)};
}

std::optional<SerialNumber> parse_serial_number(ByteSpan block) noexcept {
    constexpr std::size_t kOffset = 2;
    constexpr std::size_t kLength = 16;
    if (block.size() < kOffset + kLength) {
        return std::nullopt;
    }
    SerialNumber serial{};
    std::size_t n = 0;
    for (; n < kLength; ++n) {
        const std::uint8_t c = block[kOffset + n];
        if (c == 0) {
            break;
        }
        if (c < 0x20 || c > 0x7E) {
            return std::nullopt;  // not printable ASCII: block is not a factory info block
        }
        serial[n] = static_cast<char>(c);
    }
    if (n == 0) {
        return std::nullopt;
    }
    return serial;
}

}  // namespace pad2link::protocol
