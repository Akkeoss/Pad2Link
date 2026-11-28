#include <gtest/gtest.h>

#include <cmath>

#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/motion.hpp"
#include "pad2link/protocol/report.hpp"
#include "test_util.hpp"

using namespace pad2link::protocol;
using pad2link::test::Bytes;

namespace {

std::uint32_t packed(float c) { return static_cast<std::uint32_t>(std::lround((static_cast<double>(c) + 1.0) / 2.0 * 0x1FFFFFF)); }

// Report 0x09 with a format 30 motion block: the quaternion (1, x, y, z) before normalisation
// (index 3: the first component implied), the sample clock and the accelerometer.
InputState format30(std::uint16_t tick, float x, float y, float z, std::int32_t accel_up = 0) {
    InputState s;
    s.report_id = report_id::kPro;
    s.motion_format = kMotionFormatUsb;
    auto& d = s.motion;
    d[0] = static_cast<std::uint8_t>(tick);
    d[1] = static_cast<std::uint8_t>((tick >> 8) & 0x0F);
    d[4] = 3;
    const auto c1 = packed(x), c2 = packed(y), c3 = packed(z);
    d[5] = static_cast<std::uint8_t>(c1 << 1);
    d[6] = static_cast<std::uint8_t>(c1 >> 7);
    d[7] = static_cast<std::uint8_t>(c1 >> 15);
    d[8] = static_cast<std::uint8_t>((c1 >> 23) & 0x03);
    d[9] = static_cast<std::uint8_t>(c2);
    d[10] = static_cast<std::uint8_t>(c2 >> 8);
    d[11] = static_cast<std::uint8_t>(c2 >> 16);
    d[12] = static_cast<std::uint8_t>(((c2 >> 24) & 0x01) | ((c3 & 0x01) << 7));
    d[13] = static_cast<std::uint8_t>(c3 >> 1);
    d[14] = static_cast<std::uint8_t>(c3 >> 9);
    d[15] = static_cast<std::uint8_t>(c3 >> 17);
    for (std::size_t i = 0; i < 4; ++i) {  // raw y (the third accelerometer value) is SDL's up
        d[0x18 + i] = static_cast<std::uint8_t>(static_cast<std::uint32_t>(accel_up) >> (8 * i));
    }
    return s;
}

}  // namespace

TEST(Motion, ImuBlockInSdlAxes) {
    ImuRaw imu;
    imu.accel = {0, 0, 4096};       // 1 G on the raw third axis: up
    imu.gyro = {16384, -8192, 0};   // half scale on raw x, a quarter on raw -z
    const auto m = motion_from_imu(imu);
    EXPECT_NEAR(m.accel_g[0], 0.0f, 1e-3f);
    EXPECT_NEAR(m.accel_g[1], 1.0f, 1e-3f);
    EXPECT_NEAR(m.accel_g[2], 0.0f, 1e-3f);
    EXPECT_NEAR(m.gyro_dps[0], 1000.0f, 0.1f);
    EXPECT_NEAR(m.gyro_dps[1], 0.0f, 0.1f);
    EXPECT_NEAR(m.gyro_dps[2], 500.0f, 0.1f);
}

TEST(Motion, GyroBiasIsSubtractedInRawAxes) {
    ImuRaw imu;
    const std::array<float, 3> bias = {0.1f, 0.0f, -0.2f};  // rad/s, raw order
    const auto m = motion_from_imu(imu, &bias);
    EXPECT_NEAR(m.gyro_dps[0], -5.73f, 0.01f);
    EXPECT_NEAR(m.gyro_dps[1], 11.46f, 0.01f);
    EXPECT_NEAR(m.gyro_dps[2], 0.0f, 0.01f);
}

TEST(Motion, QuaternionStepGivesTheRate) {
    QuaternionMotion decoder;
    const auto first = decoder.feed(format30(100, 0, 0, 0, 1 << 28));
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->gyro_dps, (std::array<float, 3>{0, 0, 0}));
    EXPECT_NEAR(first->accel_g[1], 1.0f, 1e-3f);
    // 1 degree around the quaternion's last axis (SDL's x, pitch) in 8 ticks (10 ms): 100 dps.
    const float half = 0.5f * 3.14159265f / 180.0f;
    const auto second = decoder.feed(format30(108, 0, 0, std::tan(half)));
    ASSERT_TRUE(second.has_value());
    EXPECT_NEAR(second->gyro_dps[0], 100.0f, 0.5f);
    EXPECT_NEAR(second->gyro_dps[1], 0.0f, 0.5f);
    EXPECT_NEAR(second->gyro_dps[2], 0.0f, 0.5f);
    // The same sample again keeps the rate; the clock wraps at 12 bits.
    EXPECT_NEAR(decoder.feed(format30(108, 0, 0, std::tan(half)))->gyro_dps[0], 100.0f, 0.5f);
    decoder.reset();
    (void)decoder.feed(format30(4090, 0, 0, 0));
    const auto wrapped = decoder.feed(format30(2, std::tan(half), 0, 0));  // 8 ticks later, around x
    ASSERT_TRUE(wrapped.has_value());
    EXPECT_NEAR(wrapped->gyro_dps[1], -100.0f, 0.5f);  // the quaternion's x is SDL's -yaw
}

TEST(Motion, OtherFormatsAreNotDecoded) {
    QuaternionMotion decoder;
    auto s = format30(1, 0, 0, 0);
    s.motion_format = kMotionFormatBluetooth;
    EXPECT_FALSE(decoder.feed(s).has_value());
    s.motion_format = kMotionFormatUsb;
    s.report_id = report_id::kUnified;
    EXPECT_FALSE(decoder.feed(s).has_value());
}

TEST(Motion, CapturedUsbReports) {
    // Two consecutive reports 0x09 from fixtures/usb/20261120-111942/reports_imu.jsonl, lying
    // almost flat: about 1 G up.
    const Bytes a = pad2link::test::to_bytes(
        "09 7d 1f 00 00 00 b6 47 87 78 38 81 38 00 00 1e 63 48 00 0c 00 cc 29 a9 01 c7 01 d9 00 06 2d 6b 3e 7d f2 00 18 74 "
        "63 fe 60 2a a1 10 00 01 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
    const Bytes b = pad2link::test::to_bytes(
        "09 80 1f 00 00 00 b7 47 87 77 38 81 38 00 00 1e 6d 48 00 0c 00 c2 6b a9 01 ca 23 d9 80 16 2a 6b 86 64 db 00 72 f8 "
        "8d fe 20 6c d1 10 00 01 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
    QuaternionMotion decoder;
    const auto first = decoder.feed(*parse_usb_report(a));
    ASSERT_TRUE(first.has_value());
    EXPECT_NEAR(first->accel_g[0], 0.059f, 0.01f);
    EXPECT_NEAR(first->accel_g[1], 1.039f, 0.01f);
    EXPECT_NEAR(first->accel_g[2], 0.101f, 0.01f);
    const auto second = decoder.feed(*parse_usb_report(b));
    ASSERT_TRUE(second.has_value());
    for (const float rate : second->gyro_dps) {
        EXPECT_TRUE(std::isfinite(rate));
        EXPECT_LT(std::fabs(rate), 50.0f);  // held still
    }
}
