#include "pad2link/protocol/report.hpp"

#include <algorithm>
#include <array>

#include "pad2link/protocol/ids.hpp"

namespace pad2link::protocol {

namespace {

constexpr std::size_t kProMinSize = 0x0F;
constexpr std::size_t kUnifiedMinSize = 0x3C;

// Strips the report ID (USB framing) after checking it matches.
std::optional<ByteSpan> body_of(ByteSpan data, Framing framing, std::uint8_t expected_id) noexcept {
    if (framing == Framing::WithoutReportId) {
        return data;
    }
    if (data.empty() || data[0] != expected_id) {
        return std::nullopt;
    }
    return data.subspan(1);
}

void parse_sticks(ByteSpan d, std::size_t left_off, std::size_t right_off, InputState& s) noexcept {
    const auto l = unpack_12bit_pair(d, left_off);
    const auto r = unpack_12bit_pair(d, right_off);
    s.left = {l.first, l.second};
    s.right = {r.first, r.second};
}

struct BitMap {
    std::uint8_t mask;
    std::uint32_t button;
};

std::uint32_t map_bits(std::uint8_t value, std::span<const BitMap> table) noexcept {
    std::uint32_t out = 0;
    for (const auto& entry : table) {
        if ((value & entry.mask) != 0) {
            out |= entry.button;
        }
    }
    return out;
}

// Report 0x05 button bytes (from SDL HandleSwitchProUnifiedState). To be confirmed with
// real captures (fixtures/).
constexpr std::array<BitMap, 6> kUnifiedByte0 = {{
    {0x01, button::kY}, {0x02, button::kX}, {0x04, button::kB},
    {0x08, button::kA}, {0x40, button::kR}, {0x80, button::kZR},
}};
constexpr std::array<BitMap, 7> kUnifiedByte1 = {{
    {0x01, button::kMinus}, {0x02, button::kPlus}, {0x04, button::kRightStick}, {0x08, button::kLeftStick},
    {0x10, button::kHome}, {0x20, button::kCapture}, {0x40, button::kC},
}};
constexpr std::array<BitMap, 6> kUnifiedByte2 = {{
    {0x01, button::kDown}, {0x02, button::kRight}, {0x04, button::kLeft},
    {0x08, button::kUp}, {0x40, button::kL}, {0x80, button::kZL},
}};
constexpr std::array<BitMap, 2> kUnifiedByte3 = {{
    {0x01, button::kGR}, {0x02, button::kGL},
}};

}  // namespace

const char* button_name(std::uint32_t bit) noexcept {
    switch (bit) {
        case button::kB: return "B";
        case button::kA: return "A";
        case button::kY: return "Y";
        case button::kX: return "X";
        case button::kR: return "R";
        case button::kZR: return "ZR";
        case button::kPlus: return "+";
        case button::kRightStick: return "RS";
        case button::kDown: return "Down";
        case button::kRight: return "Right";
        case button::kLeft: return "Left";
        case button::kUp: return "Up";
        case button::kL: return "L";
        case button::kZL: return "ZL";
        case button::kMinus: return "-";
        case button::kLeftStick: return "LS";
        case button::kHome: return "Home";
        case button::kCapture: return "Capture";
        case button::kGR: return "GR";
        case button::kGL: return "GL";
        case button::kC: return "C";
        default: return "?";
    }
}

std::optional<InputState> parse_pro_report(ByteSpan data, Framing framing) noexcept {
    const auto body = body_of(data, framing, report_id::kPro);
    if (!body || body->size() < kProMinSize) {
        return std::nullopt;
    }
    const ByteSpan d = *body;
    InputState s;
    s.report_id = report_id::kPro;
    s.counter = d[0x00];

    const std::uint8_t power = d[0x01];
    s.power = PowerInfo{
        static_cast<std::uint8_t>((power >> 2) & 0x0F),
        (power & 0x02) != 0,
        (power & 0x01) != 0,
    };

    // Bytes 0x02..0x04 already use the canonical bit order.
    s.buttons = (static_cast<std::uint32_t>(d[0x02]) | (static_cast<std::uint32_t>(d[0x03]) << 8) |
                 (static_cast<std::uint32_t>(d[0x04]) << 16)) &
                button::kAll;
    parse_sticks(d, 0x05, 0x08, s);
    s.headset_state = d[0x0D];
    s.motion_format = d[0x0E];

    if (d.size() >= 0x0F + kMotionBlockSize) {
        const auto motion = d.subspan(0x0F, kMotionBlockSize);
        std::copy(motion.begin(), motion.end(), s.motion.begin());
    }
    return s;
}

std::uint8_t battery_percent_from_level(std::uint8_t level) noexcept {
    return static_cast<std::uint8_t>((std::min<unsigned>(level, 9) * 100 + 4) / 9);
}

std::uint8_t battery_percent_from_mv(std::uint16_t millivolts) noexcept {
    // (mV, %) points of a typical single-cell Li-ion discharge curve.
    constexpr std::array<std::array<std::uint16_t, 2>, 11> kCurve = {{{3300, 0},
                                                                      {3400, 5},
                                                                      {3550, 10},
                                                                      {3650, 20},
                                                                      {3700, 30},
                                                                      {3750, 40},
                                                                      {3800, 50},
                                                                      {3900, 65},
                                                                      {4000, 80},
                                                                      {4100, 90},
                                                                      {4200, 100}}};
    if (millivolts <= kCurve.front()[0]) {
        return 0;
    }
    for (std::size_t i = 1; i < kCurve.size(); ++i) {
        if (millivolts <= kCurve[i][0]) {
            const auto [v0, p0] = kCurve[i - 1];
            const auto [v1, p1] = kCurve[i];
            return static_cast<std::uint8_t>(p0 + (static_cast<unsigned>(millivolts - v0) * (p1 - p0)) / (v1 - v0));
        }
    }
    return 100;
}

std::optional<InputState> parse_unified_report(ByteSpan data, Framing framing) noexcept {
    const auto body = body_of(data, framing, report_id::kUnified);
    if (!body || body->size() < kUnifiedMinSize) {
        return std::nullopt;
    }
    const ByteSpan d = *body;
    InputState s;
    s.report_id = report_id::kUnified;
    s.counter = read_u32le(d, 0x00);
    s.buttons = map_bits(d[0x04], kUnifiedByte0) | map_bits(d[0x05], kUnifiedByte1) |
                map_bits(d[0x06], kUnifiedByte2) | map_bits(d[0x07], kUnifiedByte3);
    parse_sticks(d, 0x0A, 0x0D, s);
    s.battery_mv = read_u16le(d, 0x1F);

    ImuRaw imu;
    imu.timestamp_us = read_u32le(d, 0x2A);
    for (std::size_t axis = 0; axis < 3; ++axis) {
        imu.accel[axis] = read_i16le(d, 0x30 + 2 * axis);
        imu.gyro[axis] = read_i16le(d, 0x36 + 2 * axis);
    }
    s.imu = imu;
    return s;
}

std::optional<InputState> parse_usb_report(ByteSpan data) noexcept {
    if (data.empty()) {
        return std::nullopt;
    }
    switch (data[0]) {
        case report_id::kPro: return parse_pro_report(data, Framing::WithReportId);
        case report_id::kUnified: return parse_unified_report(data, Framing::WithReportId);
        default: return std::nullopt;
    }
}

std::optional<HeadsetReport> parse_pro_headset_report(ByteSpan data) noexcept {
    constexpr std::size_t kAudioStateOffset = 0x0D;
    constexpr std::size_t kAudioLengthOffset = 0x0E;
    constexpr std::size_t kAudioOffset = 0x0F;
    constexpr std::size_t kInserted = 2 + kHeadsetAudioChunkSize;  // 0x34
    if (data.size() < kAudioOffset + kHeadsetAudioChunkSize) {
        return std::nullopt;
    }

    HeadsetReport out;
    // Common part (0x00..0x0C) has the same layout as report 0x09.
    const auto common = parse_pro_report(data.first(kProMinSize), Framing::WithoutReportId);
    if (!common) {
        return std::nullopt;
    }
    out.state = *common;
    out.state.headset_state = data[kAudioStateOffset];
    out.state.motion_format = 0;
    out.state.motion = {};

    // The original 0x0E.. part (motion) follows the inserted block, when present.
    const std::size_t motion_format_offset = 0x0E + kInserted;
    if (data.size() > motion_format_offset) {
        out.state.motion_format = data[motion_format_offset];
        if (data.size() >= motion_format_offset + 1 + kMotionBlockSize) {
            const auto motion = data.subspan(motion_format_offset + 1, kMotionBlockSize);
            std::copy(motion.begin(), motion.end(), out.state.motion.begin());
        }
    }

    out.audio_length = std::min<std::uint8_t>(data[kAudioLengthOffset], kHeadsetAudioChunkSize);
    const auto audio = data.subspan(kAudioOffset, out.audio_length);
    std::copy(audio.begin(), audio.end(), out.audio.begin());
    return out;
}

}  // namespace pad2link::protocol
