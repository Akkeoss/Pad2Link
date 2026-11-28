#include "pad2link/protocol/motion.hpp"

#include <cmath>

#include "pad2link/protocol/ids.hpp"

namespace pad2link::protocol {

namespace {

constexpr float kDegreesPerRadian = 57.2957795f;
constexpr float kGyroDpsPerLsb = 2000.0f / 32767.0f;
constexpr float kAccelGPerLsb16 = 8.0f / 32767.0f;
constexpr double kAccelGPerLsb32 = 8.0 / 2147483647.0;
constexpr float kTickSeconds = 0.00125f;
constexpr int kMaxTicks = 400;  // 0.5 s: beyond, the previous quaternion is too old to use

// Raw axis order (x, -z, y) to SDL's (x, y, z).
constexpr std::array<float, 3> to_sdl(float x, float minus_z, float y) noexcept { return {x, y, -minus_z}; }

// An int32 accelerometer value, in g.
float accel32(const std::array<std::uint8_t, kMotionBlockSize>& d, std::size_t off) noexcept {
    const auto raw = static_cast<std::int32_t>(read_u32le(ByteSpan(d.data(), d.size()), off));
    return static_cast<float>(static_cast<double>(raw) * kAccelGPerLsb32);
}

}  // namespace

Motion motion_from_imu(const ImuRaw& imu, const std::array<float, 3>* gyro_bias) noexcept {
    std::array<float, 3> gyro{};
    std::array<float, 3> accel{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
        gyro[axis] = imu.gyro[axis] * kGyroDpsPerLsb - (gyro_bias != nullptr ? (*gyro_bias)[axis] * kDegreesPerRadian : 0.0f);
        accel[axis] = imu.accel[axis] * kAccelGPerLsb16;
    }
    return Motion{to_sdl(gyro[0], gyro[1], gyro[2]), to_sdl(accel[0], accel[1], accel[2])};
}

std::optional<Motion> QuaternionMotion::feed(const InputState& state) noexcept {
    if (state.report_id != report_id::kPro || state.motion_format != kMotionFormatUsb) {
        reset();
        return std::nullopt;
    }
    const auto& d = state.motion;
    const auto tick = static_cast<std::uint16_t>(d[0] | ((d[1] & 0x0F) << 8));

    // The quaternion: which component is implied, then the three packed ones (SDL's layout).
    static constexpr std::size_t kOrder[4][4] = {{1, 2, 3, 0}, {2, 3, 0, 1}, {3, 0, 1, 2}, {0, 1, 2, 3}};
    const std::size_t* order = kOrder[d[4] & 3];
    const auto unit = [](std::uint32_t v) { return static_cast<float>(static_cast<double>(v) / 0x1FFFFFF * 2.0 - 1.0); };
    std::array<float, 4> q{};
    q[order[0]] = 1.0f;
    const auto b = [&d](std::size_t i) { return static_cast<std::uint32_t>(d[i]); };
    q[order[1]] = unit((b(5) >> 1) | (b(6) << 7) | (b(7) << 15) | ((b(8) & 0x03) << 23));
    q[order[2]] = unit(b(9) | (b(10) << 8) | (b(11) << 16) | ((b(12) & 0x01) << 24));
    q[order[3]] = unit((b(12) >> 7) | (b(13) << 1) | (b(14) << 9) | (b(15) << 17));
    const float sign = q[0] < 0 ? -1.0f : 1.0f;
    const float norm = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);  // >= 1
    for (auto& c : q) {
        c = c * sign / norm;
    }

    Motion motion;
    motion.accel_g = to_sdl(accel32(d, 0x10), accel32(d, 0x14), accel32(d, 0x18));
    const int ticks = has_last_ ? (tick - last_tick_) & 0xFFF : 0;
    if (has_last_ && ticks == 0) {  // the same sample again
        motion.gyro_dps = last_rates_;
        return motion;
    }
    if (has_last_ && ticks <= kMaxTicks) {
        // The rotation from the previous orientation to this one (SDL's q * conj(last)), as an
        // angle around an axis, over the time between the two samples.
        const auto& l = last_;
        float w = q[0] * l[0] + q[1] * l[1] + q[2] * l[2] + q[3] * l[3];
        float x = q[1] * l[0] - q[0] * l[1] - q[2] * l[3] + q[3] * l[2];
        float y = -q[0] * l[2] + q[1] * l[3] + q[2] * l[0] - q[3] * l[1];
        float z = -q[0] * l[3] - q[1] * l[2] + q[2] * l[1] + q[3] * l[0];
        if (w < 0) {  // the short way round
            w = -w;
            x = -x;
            y = -y;
            z = -z;
        }
        const float v = std::sqrt(x * x + y * y + z * z);
        const float per_component = v > 1e-9f ? 2.0f * std::atan2(v, w) / v : 2.0f;
        const float k = per_component / (static_cast<float>(ticks) * kTickSeconds) * kDegreesPerRadian;
        motion.gyro_dps = {z * k, -x * k, y * k};  // SDL's axes for this quaternion
    }
    last_ = q;
    last_tick_ = tick;
    last_rates_ = motion.gyro_dps;
    has_last_ = true;
    return motion;
}

}  // namespace pad2link::protocol
