#include <gtest/gtest.h>

#include <array>

#include "pad2link/protocol/commands.hpp"
#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/rumble.hpp"
#include "pad2link/protocol/safety.hpp"
#include "test_util.hpp"

using namespace pad2link::protocol;
using pad2link::test::Bytes;

TEST(Rumble, EncodesSdlDefaults) {
    const HdRumble silent{};
    EXPECT_EQ(encode_hd_rumble(silent), (std::array<std::uint8_t, 5>{0x87, 0x01, 0x20, 0x11, 0x00}));

    HdRumble full{};
    full.high_amp = 0xFFFF;
    full.low_amp = 0xFFFF;
    EXPECT_EQ(encode_hd_rumble(full), (std::array<std::uint8_t, 5>{0x87, 0xFD, 0x2F, 0xD1, 0xFF}));
}

TEST(Rumble, ScalesAmplitudeToSafeMaximum) {
    EXPECT_EQ(scale_rumble_amplitude(0xFFFF), kRumbleMaxAmplitude);
    EXPECT_EQ(scale_rumble_amplitude(0), 0);
}

TEST(Rumble, BuildsUsbAndBluetoothReports) {
    HdRumble left{};
    left.low_amp = scale_rumble_amplitude(0x8000);
    HdRumble right{};
    right.high_amp = scale_rumble_amplitude(0x4000);

    std::array<std::uint8_t, kRumbleReportSizeUsb> usb{};
    usb.fill(0xEE);
    ASSERT_EQ(build_pro_rumble_report(usb, Framing::WithReportId, 0x13, left, right), kRumbleReportSizeUsb);
    EXPECT_EQ(usb[0x00], report_id::kRumbleOutput);
    EXPECT_EQ(usb[0x01], 0x53);  // 0x50 | (0x13 & 0x0F)
    EXPECT_EQ(usb[0x11], 0x53);
    const auto l = encode_hd_rumble(left);
    const auto r = encode_hd_rumble(right);
    EXPECT_TRUE(std::equal(l.begin(), l.end(), usb.begin() + 0x02));
    EXPECT_TRUE(std::equal(r.begin(), r.end(), usb.begin() + 0x12));
    EXPECT_EQ(usb[0x07], 0x00);  // zero-filled
    EXPECT_EQ(usb.back(), 0x00);

    std::array<std::uint8_t, kRumbleReportMinSize> ble{};
    ASSERT_EQ(build_pro_rumble_report(ble, Framing::WithoutReportId, 0, left, right), kRumbleReportMinSize);
    EXPECT_EQ(ble[0x00], 0x00);

    std::array<std::uint8_t, kRumbleReportMinSize - 1> small{};
    EXPECT_EQ(build_pro_rumble_report(small, Framing::WithoutReportId, 0, left, right), 0u);
}

TEST(Safety, BlocksDangerousCommands) {
    EXPECT_FALSE(check_host_command(make_command(cmd::kFirmwareUpdate, 0x01, Transport::Usb).view()).allowed());
    EXPECT_FALSE(check_host_command(make_command(cmd::kPairing, 0x01, Transport::Usb).view()).allowed());
    EXPECT_FALSE(check_host_command(make_command(cmd::kFlash, sub::kFlashWriteMemory, Transport::Usb).view()).allowed());
    EXPECT_FALSE(check_host_command(make_command(cmd::kFlash, sub::kFlashEraseSector, Transport::Usb).view()).allowed());
    EXPECT_FALSE(check_host_command(make_command(cmd::kFlash, sub::kFlashWriteBlock, Transport::Usb).view()).allowed());
    EXPECT_FALSE(check_host_command(make_command(cmd::kInit, sub::kInitClearPairingInfo, Transport::Usb).view()).allowed());
    EXPECT_FALSE(check_host_command(make_command(cmd::kInit, sub::kInitStorePairingInfo, Transport::Usb).view()).allowed());
}

TEST(Safety, AllowsWhatSteamNeeds) {
    for (const auto& command : make_usb_init_sequence()) {
        EXPECT_TRUE(check_host_command(command.view()).allowed());
    }
    EXPECT_TRUE(check_host_command(make_read_flash_block(Transport::Usb, flash::kFactoryInfo).view()).allowed());
    EXPECT_TRUE(check_host_command(make_player_leds(Transport::Usb, 0x1).view()).allowed());
    EXPECT_TRUE(check_host_command(make_select_input_report(Transport::Usb, report_id::kPro).view()).allowed());
    EXPECT_TRUE(check_host_command(make_usb_start_hid_output().view()).allowed());
}

TEST(Safety, BlocksMalformedCommands) {
    EXPECT_FALSE(check_host_command(Bytes{0x09, 0x91, 0x00}).allowed());
    // Declared length (4) longer than the actual payload (2).
    EXPECT_FALSE(check_host_command(Bytes{0x0c, 0x91, 0x00, 0x02, 0x00, 0x04, 0x00, 0x00, 0x27, 0x00}).allowed());
    // Device-to-host direction.
    EXPECT_FALSE(check_host_command(Bytes{0x09, 0x01, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00}).allowed());
}
