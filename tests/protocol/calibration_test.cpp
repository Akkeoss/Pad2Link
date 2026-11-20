#include <gtest/gtest.h>

#include <bit>
#include <cstring>

#include "pad2link/protocol/calibration.hpp"
#include "pad2link/protocol/ids.hpp"
#include "test_util.hpp"

using namespace pad2link::protocol;
using pad2link::test::Bytes;

namespace {

// Factory calibration example from ndeadly's memory_layout.md (0x130A8).
const Bytes kExampleStick = {0xB3, 0x67, 0x83, 0x2E, 0x66, 0x5E, 0x3A, 0x06, 0x5F};

void put_f32(Bytes& block, std::size_t offset, float value) {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    for (std::size_t i = 0; i < 4; ++i) {
        block[offset + i] = static_cast<std::uint8_t>(bits >> (8 * i));
    }
}

}  // namespace

TEST(StickCalibration, ParsesPackedValues) {
    const auto cal = parse_stick_calibration(kExampleStick);
    ASSERT_TRUE(cal.has_value());
    EXPECT_EQ(cal->x.neutral, 0x7B3);
    EXPECT_EQ(cal->y.neutral, 0x836);
    EXPECT_EQ(cal->x.max, 0x62E);
    EXPECT_EQ(cal->y.max, 0x5E6);
    EXPECT_EQ(cal->x.min, 0x63A);
    EXPECT_EQ(cal->y.min, 0x5F0);
    EXPECT_FALSE(parse_stick_calibration(Bytes(8, 0)).has_value());
}

TEST(StickCalibration, MapsToUnitRange) {
    const AxisCalibration cal{2000, 1500, 1600};
    EXPECT_FLOAT_EQ(apply_axis_calibration(cal, 2000), 0.0f);
    EXPECT_FLOAT_EQ(apply_axis_calibration(cal, 3500), 1.0f);
    EXPECT_FLOAT_EQ(apply_axis_calibration(cal, 400), -1.0f);
    EXPECT_FLOAT_EQ(apply_axis_calibration(cal, 2750), 0.5f);
    EXPECT_FLOAT_EQ(apply_axis_calibration(cal, 4095), 1.0f);  // clamped
    EXPECT_FLOAT_EQ(apply_axis_calibration(cal, 0), -1.0f);    // clamped

    const AxisCalibration missing{};
    EXPECT_FLOAT_EQ(apply_axis_calibration(missing, 2048), 0.0f);
    EXPECT_FLOAT_EQ(apply_axis_calibration(missing, 0), -1.0f);
}

TEST(StickCalibration, FactoryAndUserBlocks) {
    Bytes factory(flash::kBlockSize, 0);
    std::copy(kExampleStick.begin(), kExampleStick.end(), factory.begin() + flash::kStickCalibrationOffset);
    ASSERT_TRUE(parse_factory_stick_block(factory).has_value());
    EXPECT_EQ(parse_factory_stick_block(factory)->x.neutral, 0x7B3);

    Bytes user(flash::kBlockSize, 0xFF);
    EXPECT_FALSE(parse_user_stick_block(user).has_value());  // erased flash, no magic
    user[0] = flash::kUserCalibrationMagic0;
    user[1] = flash::kUserCalibrationMagic1;
    std::copy(kExampleStick.begin(), kExampleStick.end(), user.begin() + 2);
    ASSERT_TRUE(parse_user_stick_block(user).has_value());
    EXPECT_EQ(parse_user_stick_block(user)->y.min, 0x5F0);
}

TEST(ImuBias, ReadsFloatsAtSdlOffsets) {
    Bytes gyro(flash::kBlockSize, 0);
    put_f32(gyro, 4, 0.25f);
    put_f32(gyro, 8, -0.5f);
    put_f32(gyro, 12, 1.5f);
    const auto g = parse_gyro_bias_block(gyro);
    ASSERT_TRUE(g.has_value());
    EXPECT_FLOAT_EQ((*g)[0], 0.25f);
    EXPECT_FLOAT_EQ((*g)[1], -0.5f);
    EXPECT_FLOAT_EQ((*g)[2], 1.5f);

    Bytes accel(flash::kBlockSize, 0);
    put_f32(accel, 12, 9.81f);
    put_f32(accel, 16, -0.1f);
    put_f32(accel, 20, 0.0f);
    const auto a = parse_accel_bias_block(accel);
    ASSERT_TRUE(a.has_value());
    EXPECT_FLOAT_EQ((*a)[0], 9.81f);
    EXPECT_FLOAT_EQ((*a)[1], -0.1f);

    EXPECT_FALSE(parse_gyro_bias_block(Bytes(15, 0)).has_value());
    EXPECT_FALSE(parse_accel_bias_block(Bytes(23, 0)).has_value());
}

TEST(SerialNumber, ParsesPrintableAscii) {
    // Example from ndeadly's memory_layout.md (0x13002).
    Bytes block(flash::kBlockSize, 0);
    const Bytes serial = {0x48, 0x45, 0x4A, 0x37, 0x31, 0x30, 0x30, 0x31, 0x31, 0x32, 0x31, 0x32, 0x34, 0x37, 0x00, 0x00};
    std::copy(serial.begin(), serial.end(), block.begin() + 2);
    const auto parsed = parse_serial_number(block);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_STREQ(parsed->data(), "HEJ71001121247");

    Bytes garbage(flash::kBlockSize, 0xFF);
    EXPECT_FALSE(parse_serial_number(garbage).has_value());
    EXPECT_FALSE(parse_serial_number(Bytes(flash::kBlockSize, 0)).has_value());
}
