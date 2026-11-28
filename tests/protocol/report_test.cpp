#include <gtest/gtest.h>

#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/report.hpp"
#include "test_util.hpp"

using namespace pad2link::protocol;
using pad2link::test::Bytes;

namespace {

// Report 0x09, Bluetooth framing (63 bytes).
Bytes make_pro_frame() {
    Bytes d(63, 0);
    d[0x00] = 0x42;                     // counter
    d[0x01] = (7 << 2) | 0x02 | 0x01;   // battery 7/9, charging, external power
    d[0x02] = 0x02;                     // A
    d[0x03] = 0x20;                     // ZL
    d[0x04] = 0x08 | 0x10;              // GL, C
    d[0x05] = 0x23; d[0x06] = 0xC1; d[0x07] = 0xAB;  // left  x=0x123 y=0xABC
    d[0x08] = 0xFF; d[0x09] = 0x0F; d[0x0A] = 0x00;  // right x=0xFFF y=0x000
    d[0x0D] = 0x07;                     // headset with microphone
    d[0x0E] = 40;                       // Bluetooth motion format
    d[0x0F] = 0x99;                     // first motion byte
    return d;
}

}  // namespace

TEST(ProReport, ParsesBluetoothFrame) {
    const auto s = parse_pro_report(make_pro_frame(), Framing::WithoutReportId);
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(s->report_id, report_id::kPro);
    EXPECT_EQ(s->counter, 0x42u);
    EXPECT_EQ(s->buttons, button::kA | button::kZL | button::kGL | button::kC);
    EXPECT_EQ(s->left.x, 0x123);
    EXPECT_EQ(s->left.y, 0xABC);
    EXPECT_EQ(s->right.x, 0xFFF);
    EXPECT_EQ(s->right.y, 0x000);
    ASSERT_TRUE(s->power.has_value());
    EXPECT_EQ(s->power->battery_level, 7);
    EXPECT_TRUE(s->power->charging);
    EXPECT_TRUE(s->power->external_power);
    EXPECT_TRUE(headset_connected(s->headset_state));
    EXPECT_TRUE(headset_has_microphone(s->headset_state));
    EXPECT_EQ(s->motion_format, 40);
    EXPECT_EQ(s->motion[0], 0x99);
    EXPECT_FALSE(s->imu.has_value());
}

TEST(ProReport, UsbFramingNeedsMatchingReportId) {
    Bytes usb = make_pro_frame();
    usb.insert(usb.begin(), report_id::kPro);
    const auto s = parse_pro_report(usb, Framing::WithReportId);
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(s->buttons, button::kA | button::kZL | button::kGL | button::kC);

    usb[0] = report_id::kUnified;
    EXPECT_FALSE(parse_pro_report(usb, Framing::WithReportId).has_value());
}

TEST(ProReport, RejectsShortFrames) {
    EXPECT_FALSE(parse_pro_report(Bytes(0x0E, 0), Framing::WithoutReportId).has_value());
    EXPECT_FALSE(parse_pro_report(Bytes{}, Framing::WithReportId).has_value());
    // Without the motion block the state is still usable.
    EXPECT_TRUE(parse_pro_report(Bytes(0x0F, 0), Framing::WithoutReportId).has_value());
}

TEST(UnifiedReport, ParsesButtonsSticksBatteryAndImu) {
    Bytes d(64, 0);
    d[0x00] = 0x04; d[0x01] = 0x03; d[0x02] = 0x02; d[0x03] = 0x01;  // counter 0x01020304
    d[0x04] = 0x08 | 0x80;  // A, ZR
    d[0x05] = 0x40 | 0x10;  // C, Home
    d[0x06] = 0x08 | 0x80;  // Up, ZL
    d[0x07] = 0x02;         // GL
    d[0x0A] = 0x00; d[0x0B] = 0xF8; d[0x0C] = 0x7F;  // left x=0x800 y=0x7FF
    d[0x1F] = 0x0A; d[0x20] = 0x0F;                  // 3850 mV
    d[0x2A] = 0x40; d[0x2B] = 0x42; d[0x2C] = 0x0F; d[0x2D] = 0x00;  // 1'000'000 us
    d[0x30] = 0xFF; d[0x31] = 0xFF;                  // accel[0] = -1
    d[0x3A] = 0xD2; d[0x3B] = 0x04;                  // gyro[2] = 1234

    const auto s = parse_unified_report(d, Framing::WithoutReportId);
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(s->report_id, report_id::kUnified);
    EXPECT_EQ(s->counter, 0x01020304u);
    EXPECT_EQ(s->buttons, button::kA | button::kZR | button::kC | button::kHome | button::kUp | button::kZL | button::kGL);
    EXPECT_EQ(s->left.x, 0x800);
    EXPECT_EQ(s->left.y, 0x7FF);
    ASSERT_TRUE(s->battery_mv.has_value());
    EXPECT_EQ(*s->battery_mv, 3850);
    ASSERT_TRUE(s->imu.has_value());
    EXPECT_EQ(s->imu->timestamp_us, 1'000'000u);
    EXPECT_EQ(s->imu->accel[0], -1);
    EXPECT_EQ(s->imu->gyro[2], 1234);
    EXPECT_FALSE(s->power.has_value());

    EXPECT_FALSE(parse_unified_report(Bytes(0x3B, 0), Framing::WithoutReportId).has_value());
}

TEST(UsbReport, DispatchesOnReportId) {
    Bytes pro = make_pro_frame();
    pro.insert(pro.begin(), report_id::kPro);
    ASSERT_TRUE(parse_usb_report(pro).has_value());
    EXPECT_EQ(parse_usb_report(pro)->report_id, report_id::kPro);

    Bytes unified(65, 0);
    unified[0] = report_id::kUnified;
    ASSERT_TRUE(parse_usb_report(unified).has_value());
    EXPECT_EQ(parse_usb_report(unified)->report_id, report_id::kUnified);

    EXPECT_FALSE(parse_usb_report(Bytes{0x30, 0x00}).has_value());
}

TEST(HeadsetReport, ExtractsAudioChunkAndShiftedMotion) {
    Bytes d(112, 0);
    d[0x02] = 0x01;  // B
    d[0x0D] = 0x0F;  // headset with mic
    d[0x0E] = 0x32;  // audio length
    for (std::size_t i = 0; i < kHeadsetAudioChunkSize; ++i) {
        d[0x0F + i] = static_cast<std::uint8_t>(i + 1);
    }
    d[0x41] = 40;  // motion format, shifted by 0x33 (length and audio)

    const auto r = parse_pro_headset_report(d);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->state.buttons, button::kB);
    EXPECT_TRUE(headset_has_microphone(r->state.headset_state));
    EXPECT_EQ(r->audio_length, kHeadsetAudioChunkSize);
    EXPECT_EQ(r->audio.front(), 1);
    EXPECT_EQ(r->audio.back(), kHeadsetAudioChunkSize);
    EXPECT_EQ(r->state.motion_format, 40);

    EXPECT_FALSE(parse_pro_headset_report(Bytes(0x40, 0)).has_value());
}

TEST(Buttons, Names) {
    EXPECT_STREQ(button_name(button::kGL), "GL");
    EXPECT_STREQ(button_name(button::kC), "C");
    EXPECT_STREQ(button_name(button::kCapture), "Capture");
    EXPECT_STREQ(button_name(0), "?");
}

TEST(Battery, PercentFromLevelAndVoltage) {
    EXPECT_EQ(battery_percent_from_level(0), 0);
    EXPECT_EQ(battery_percent_from_level(9), 100);
    EXPECT_EQ(battery_percent_from_level(6), 67);
    EXPECT_EQ(battery_percent_from_level(15), 100);  // 4-bit field: clamped
    EXPECT_EQ(battery_percent_from_mv(3000), 0);
    EXPECT_EQ(battery_percent_from_mv(3800), 50);
    EXPECT_EQ(battery_percent_from_mv(3850), 57);  // between 3.80 V (50 %) and 3.90 V (65 %)
    EXPECT_EQ(battery_percent_from_mv(4250), 100);
}

TEST(HeadsetState, OnlyTheJackBitsCount) {
    EXPECT_FALSE(headset_connected(0x00));
    EXPECT_TRUE(headset_connected(0x05));
    EXPECT_FALSE(headset_connected(0x04));  // audio on, nothing in the jack
    EXPECT_FALSE(headset_connected(0x64));
    EXPECT_FALSE(headset_has_microphone(0x0D));  // headphones, first chunk
    EXPECT_TRUE(headset_has_microphone(0x0F));
    EXPECT_TRUE(headset_has_microphone(0x77));  // while the headset plays
    EXPECT_TRUE(headset_connected(0x65));
    EXPECT_FALSE(headset_has_microphone(0x65));
}
