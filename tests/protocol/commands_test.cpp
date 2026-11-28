// Expected byte sequences come from SDL_hidapi_switch2.c (USB) and ndeadly's research
// captures (Bluetooth).
#include <gtest/gtest.h>

#include <array>

#include "pad2link/protocol/commands.hpp"
#include "pad2link/protocol/safety.hpp"
#include "test_util.hpp"

using namespace pad2link::protocol;
using pad2link::test::Bytes;
using pad2link::test::to_bytes;

TEST(Commands, FeatureMaskBluetoothMatchesConsoleInit) {
    EXPECT_EQ(to_bytes(make_set_feature_mask(Transport::Bluetooth, feature::kBluetoothDefault)),
              (Bytes{0x0c, 0x91, 0x01, 0x02, 0x00, 0x04, 0x00, 0x00, 0x2f, 0x00, 0x00, 0x00}));
    EXPECT_EQ(to_bytes(make_enable_features(Transport::Bluetooth, feature::kBluetoothDefault)),
              (Bytes{0x0c, 0x91, 0x01, 0x04, 0x00, 0x04, 0x00, 0x00, 0x2f, 0x00, 0x00, 0x00}));
}

TEST(Commands, UsbInitSequenceMatchesSdl) {
    const auto seq = make_usb_init_sequence();
    const std::array<Bytes, kUsbInitCommandCount> expected = {{
        {0x07, 0x91, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00},
        {0x0c, 0x91, 0x00, 0x02, 0x00, 0x04, 0x00, 0x00, 0x27, 0x00, 0x00, 0x00},
        {0x11, 0x91, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00},
        {0x0a, 0x91, 0x00, 0x08, 0x00, 0x14, 0x00, 0x00, 0x01, 0xff, 0xff, 0xff, 0xff, 0xff,
         0xff, 0xff, 0xff, 0x35, 0x00, 0x46, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x0c, 0x91, 0x00, 0x04, 0x00, 0x04, 0x00, 0x00, 0x27, 0x00, 0x00, 0x00},
        {0x01, 0x91, 0x00, 0x0c, 0x00, 0x00, 0x00, 0x00},
        {0x01, 0x91, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00},
        {0x08, 0x91, 0x00, 0x02, 0x00, 0x04, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00},
    }};
    for (std::size_t i = 0; i < kUsbInitCommandCount; ++i) {
        EXPECT_EQ(to_bytes(seq[i]), expected[i]) << "init command #" << i;
    }
}

TEST(Commands, SelectReportAndStartUsbOutputMatchSdl) {
    EXPECT_EQ(to_bytes(make_select_input_report(Transport::Usb, report_id::kPro)),
              (Bytes{0x03, 0x91, 0x00, 0x0a, 0x00, 0x04, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00}));
    EXPECT_EQ(to_bytes(make_usb_start_hid_output()),
              (Bytes{0x03, 0x91, 0x00, 0x0d, 0x00, 0x08, 0x00, 0x00, 0x01, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}));
}

TEST(Commands, PlayerLeds) {
    EXPECT_EQ(to_bytes(make_player_leds(Transport::Bluetooth, 0x01)),
              (Bytes{0x09, 0x91, 0x01, 0x07, 0x00, 0x08, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}));
    // Only the 4 LED bits are kept.
    EXPECT_EQ(make_player_leds(Transport::Usb, 0xFF).view()[8], 0x0F);
}

TEST(Commands, PowerOffMatchesTheConsoles) {
    // ndeadly's capture: 06 91 00 02 00 0C 00 00, then twelve zero bytes.
    Bytes expected = {0x06, 0x91, 0x00, 0x02, 0x00, 0x0C, 0x00, 0x00};
    expected.resize(8 + 12, 0x00);
    EXPECT_EQ(to_bytes(make_power_off(Transport::Usb)), expected);
    EXPECT_TRUE(check_host_command(make_power_off(Transport::Bluetooth).view()).allowed());
}

TEST(Commands, VibrationSampleMatchesResearch) {
    EXPECT_EQ(to_bytes(make_play_vibration_sample(Transport::Bluetooth, 0x03)),
              (Bytes{0x0a, 0x91, 0x01, 0x02, 0x00, 0x04, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00}));
}

TEST(Commands, HeadsetOutputSequenceMatchesTheConsole) {
    // The console's bytes (switch2-pico, decrypted capture), as sent by Pad2Link on 27/11/2026.
    EXPECT_EQ(to_bytes(make_headset_output(Transport::Bluetooth, true)),
              (Bytes{0x18, 0x91, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x01}));
    EXPECT_EQ(make_headset_output(Transport::Bluetooth, false).view()[8], 0x00);
    EXPECT_EQ(to_bytes(make_headset_mode(Transport::Bluetooth, HeadsetMode::Stable)),
              (Bytes{0x18, 0x91, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x07}));
    EXPECT_EQ(make_headset_mode(Transport::Bluetooth, HeadsetMode::LowLatency).view()[8], 0x02);
    EXPECT_EQ(to_bytes(make_headset_stream_format(Transport::Bluetooth)),
              (Bytes{0x17, 0x91, 0x01, 0x02, 0x00, 0x07, 0x00, 0x00, 0x80, 0xBB, 0x00, 0x00, 0x02, 0xF0, 0x00}));
}

TEST(Commands, HeadsetOutputSequencePassesTheSafetyCheck) {
    for (const auto& c : {make_headset_output(Transport::Bluetooth, true),
                          make_headset_mode(Transport::Bluetooth, HeadsetMode::Stable),
                          make_headset_stream_format(Transport::Bluetooth)}) {
        EXPECT_TRUE(check_host_command(c.view()).allowed());
    }
}

TEST(Commands, ReadFlashBlockMatchesSdl) {
    EXPECT_EQ(to_bytes(make_read_flash_block(Transport::Usb, flash::kFactoryLeftStick)),
              (Bytes{0x02, 0x91, 0x00, 0x01, 0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x30, 0x01, 0x00}));
}

TEST(Commands, ReadMemoryMatchesResearchAndEnforcesLimits) {
    EXPECT_EQ(to_bytes(make_read_memory(Transport::Bluetooth, 0x13000, 0x40)),
              (Bytes{0x02, 0x91, 0x01, 0x04, 0x00, 0x08, 0x00, 0x00, 0x40, 0x7e, 0x00, 0x00, 0x00, 0x30, 0x01, 0x00}));
    EXPECT_FALSE(make_read_memory(Transport::Bluetooth, 0x13000, 0x50).ok());
    EXPECT_TRUE(make_read_memory(Transport::Usb, 0x13000, 0x50).ok());
    EXPECT_FALSE(make_read_memory(Transport::Usb, 0x13000, 0x00).ok());
}

TEST(Commands, FirmwareInfoRequest) {
    EXPECT_EQ(to_bytes(make_firmware_info(Transport::Bluetooth)), (Bytes{0x10, 0x91, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00}));
}

TEST(Command, BuildRejectsOversizedPayloadOrSmallBuffer) {
    std::array<std::uint8_t, kMaxCommandPayload + 1> big{};
    EXPECT_FALSE(make_command(0x01, 0x01, Transport::Usb, big).ok());

    std::array<std::uint8_t, 4> payload{};
    std::array<std::uint8_t, kCommandHeaderSize + 3> small{};
    EXPECT_EQ(build_command(small, 0x01, 0x01, Transport::Usb, payload), 0u);
}

TEST(Command, SetTransportRewritesOnlyTheTransportByte) {
    auto command = make_set_feature_mask(Transport::Usb, 0x27);
    ASSERT_TRUE(set_transport(std::span(command.bytes).first(command.size), Transport::Bluetooth));
    EXPECT_EQ(to_bytes(command), to_bytes(make_set_feature_mask(Transport::Bluetooth, 0x27)));

    std::array<std::uint8_t, 4> too_short{};
    EXPECT_FALSE(set_transport(too_short, Transport::Bluetooth));
}

TEST(Command, ParseResponse) {
    const Bytes response = {0x10, 0x01, 0x01, 0x01, 0x10, 0x78, 0x00, 0x00, 0xAA, 0xBB};
    const auto parsed = parse_response(response);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->header.command, cmd::kFirmwareInfo);
    EXPECT_EQ(parsed->header.length_or_ack, 0x78);
    EXPECT_EQ(parsed->payload.size(), 2u);

    const Bytes request = {0x10, 0x91, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00};
    EXPECT_FALSE(parse_response(request).has_value());
    EXPECT_FALSE(parse_response(Bytes{0x10, 0x01}).has_value());
}

TEST(Responses, FirmwareInfoExampleFromResearch) {
    const Bytes response = {0x10, 0x01, 0x01, 0x01, 0x10, 0x78, 0x00, 0x00, 0x01, 0x00,
                            0x0e, 0x01, 0x0c, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff};
    const auto info = parse_firmware_info_response(response);
    ASSERT_TRUE(info.has_value());
    EXPECT_EQ(info->firmware, (Version{1, 0, 14}));
    EXPECT_EQ(info->controller_type, static_cast<std::uint8_t>(ControllerType::JoyConRight));
    EXPECT_EQ(info->bluetooth_patch, (Version{12, 0, 0}));
    EXPECT_FALSE(info->dsp.has_value());
    EXPECT_FALSE(info->supports_bluetooth_headset());

    FirmwareInfo updated;
    updated.firmware = {2, 0, 0};
    EXPECT_TRUE(updated.supports_bluetooth_headset());
}

TEST(Responses, FlashBlockData) {
    Bytes response(kCommandHeaderSize + 8 + flash::kBlockSize, 0);
    response[0] = cmd::kFlash;
    response[1] = kDirDeviceToHost;
    response[16] = 0x5A;
    response.back() = 0xA5;
    const auto data = parse_flash_block_response(response);
    ASSERT_TRUE(data.has_value());
    ASSERT_EQ(data->size(), flash::kBlockSize);
    EXPECT_EQ((*data)[0], 0x5A);
    EXPECT_EQ((*data)[flash::kBlockSize - 1], 0xA5);

    response.pop_back();
    EXPECT_FALSE(parse_flash_block_response(response).has_value());
}
