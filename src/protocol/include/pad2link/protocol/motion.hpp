// Motion: the gyroscope and the accelerometer in one convention, whatever report carried them.
//
// Axes are SDL's for gamepads: x to the right, y up (out of the face when the controller lies
// flat), z toward the player. The gyro's x is the pitch rate, y the yaw rate and z the roll
// rate, in degrees per second; acceleration is in g (about +1 on y at rest, face up).
//
// Two sources (SDL_hidapi_switch2.c, checked on fixtures/usb/20261120-111942):
//   report 0x05  the documented IMU block: int16 accelerometer (+-8 G) and gyroscope
//                (+-2000 dps), each in the raw axis order (x, -z, y).
//   report 0x09  motion format 30 (over USB): a 12-bit sample clock in 1.25 ms ticks, an
//                orientation quaternion packed as three 25-bit components (the fourth, implied,
//                is the reference: 1 before normalisation) and an int32 accelerometer (+-8 G).
//                The rates are the rotation between two quaternions over the time between them.
//                Format 40 (over Bluetooth) is undocumented: over Bluetooth, report 0x05 is
//                listened to besides report 0x09.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "pad2link/protocol/report.hpp"

namespace pad2link::protocol {

struct Motion {
    std::array<float, 3> gyro_dps{};  // pitch, yaw, roll rates
    std::array<float, 3> accel_g{};
};

inline constexpr std::uint8_t kMotionFormatUsb = 30;
inline constexpr std::uint8_t kMotionFormatBluetooth = 40;  // undocumented

// Report 0x05's IMU block. `gyro_bias`, from flash 0x13040 (radians per second, raw axis order),
// is subtracted when given.
[[nodiscard]] Motion motion_from_imu(const ImuRaw& imu, const std::array<float, 3>* gyro_bias = nullptr) noexcept;

// Report 0x09's motion block in format 30. Each report gives the accelerometer; the rates need
// the previous report's quaternion.
class QuaternionMotion {
public:
    // nullopt for another report or motion format. The rates are zero without a previous sample
    // (or one older than 0.5 s), the previous ones for the same sample again.
    [[nodiscard]] std::optional<Motion> feed(const InputState& state) noexcept;
    void reset() noexcept { has_last_ = false; }

private:
    std::array<float, 4> last_{};
    std::array<float, 3> last_rates_{};
    std::uint16_t last_tick_ = 0;
    bool has_last_ = false;
};

}  // namespace pad2link::protocol
