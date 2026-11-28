// Controller setup against a fake transport. Responses come from the first USB capture of the
// real controller (fixtures/usb/20261120-111059/init_log.json, firmware 1.1.5).
#include <gtest/gtest.h>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "pad2link/protocol/bytes.hpp"
#include "pad2link/protocol/commands.hpp"
#include "pad2link/protocol/safety.hpp"
#include "pad2link/transport/setup.hpp"

namespace proto = pad2link::protocol;
namespace transport = pad2link::transport;

namespace {

std::vector<std::uint8_t> hex(const std::string& text) {
    std::vector<std::uint8_t> out;
    std::string digits;
    for (const char c : text) {
        if (c != ' ') {
            digits.push_back(c);
        }
    }
    for (std::size_t i = 0; i + 1 < digits.size(); i += 2) {
        out.push_back(static_cast<std::uint8_t>(std::stoul(digits.substr(i, 2), nullptr, 16)));
    }
    return out;
}

// Flash block response: 0x10-byte header followed by the 0x40 data bytes (all 0xFF here).
std::vector<std::uint8_t> flash_response(const std::string& header, const std::string& data) {
    auto bytes = hex(header + data);
    bytes.resize(0x50, 0xFF);
    return bytes;
}

class FakeTransport final : public transport::Transport {
public:
    std::vector<std::vector<std::uint8_t>> sent;
    std::map<std::pair<std::uint8_t, std::uint8_t>, std::vector<std::uint8_t>> responses;  // (command, subcommand)
    std::map<std::uint32_t, std::vector<std::uint8_t>> flash;                               // address -> response
    std::optional<std::pair<std::uint8_t, std::uint8_t>> silent;                            // never answered
    bool commands = true;

    proto::Transport kind() const noexcept override { return proto::Transport::Usb; }
    bool acquire_commands() override { return commands; }
    void release_commands() override {}
    bool has_commands() const noexcept override { return commands; }

    std::optional<std::vector<std::uint8_t>> command(proto::ByteSpan request, unsigned /*timeout_ms*/) override {
        sent.emplace_back(request.begin(), request.end());
        if (!commands || request.size() < 8) {
            return std::nullopt;
        }
        const auto key = std::make_pair(request[0], request[3]);
        if (silent && *silent == key) {
            return std::nullopt;
        }
        if (key == std::make_pair<std::uint8_t, std::uint8_t>(0x02, 0x01)) {
            const auto it = flash.find(proto::read_u32le(request, 12));
            return it != flash.end() ? std::optional(it->second) : std::nullopt;
        }
        if (const auto it = responses.find(key); it != responses.end()) {
            return it->second;
        }
        // Generic acknowledgement: same command and subcommand, device->host.
        return std::vector<std::uint8_t>{request[0], 0x01, 0x00, request[3], 0x00, 0xF8, 0x00, 0x00};
    }

    bool rumble(const proto::HdRumble&, const proto::HdRumble&) override { return true; }
    bool rumble_report(proto::ByteSpan) override { return true; }
    bool switch_input_report(std::uint8_t) override { return true; }
    bool start(transport::ReportHandler) override { return true; }
    void stop() override {}
    bool connected() const noexcept override { return true; }
    std::string last_error() const override { return {}; }
};

void load_real_controller(FakeTransport& t) {
    t.responses[{0x10, 0x01}] = hex("10 01 00 01 00 f8 00 00 01 01 05 02 0c 00 00 00 ff ff ff ff");
    t.flash[0x013040] = flash_response("02 01 00 01 00 f8 00 00 40 00 00 00 40 30 01 00",
                                       "5b 80 e3 41 5d 74 13 bc 8e 4e 7b bb 02 5d a3 bb");
    t.flash[0x013080] = flash_response(
        "02 01 00 01 00 f8 00 00 40 00 00 00 80 30 01 00",
        "01 ad d9 9a 55 56 65 a0 00 0a a0 00 0a e2 20 0e e2 20 0e 9a ad d9 9a ad d9 0a a5 50 0a a5 50 2f "
        "f6 62 2f f6 62 0a ff ff b9 87 85 61 d6 5f 3b 46 62");
    t.flash[0x013100] = flash_response("02 01 00 01 00 f8 00 00 40 00 00 00 00 31 01 00",
                                       "00 00 00 00 00 00 00 00 00 00 00 00 30 f4 cc 3d a4 0e 75 3d 42 24 20 41");
    // No user calibration on this controller: the user blocks are erased (all 0xFF).
    t.flash[0x1FC040] = flash_response("02 01 00 01 00 f8 00 00 40 00 00 00 40 c0 1f 00", "");
    t.flash[0x1FC080] = flash_response("02 01 00 01 00 f8 00 00 40 00 00 00 80 c0 1f 00", "");
}

}  // namespace

TEST(Setup, RecognisesResponsesBySubcommand) {
    const auto request = proto::make_firmware_info(proto::Transport::Usb);
    EXPECT_TRUE(transport::is_response_to(hex("10 01 00 01 00 f8 00 00"), request.view()));
    EXPECT_TRUE(transport::is_response_to(hex("10 04 00 01 00 f8 00 00"), request.view()));  // status 0x04
    EXPECT_FALSE(transport::is_response_to(hex("10 01 00 02 00 f8 00 00"), request.view()));
    EXPECT_FALSE(transport::is_response_to(hex("10 01 00"), request.view()));
}

TEST(Setup, InitializeUsbSendsSdlSequenceThenReportSelectionAndLeds) {
    FakeTransport t;
    const auto result = transport::initialize_usb(t, proto::kPlayerLedPatterns[0]);

    std::vector<proto::CommandBuffer> expected;
    for (const auto& command : proto::make_usb_init_sequence()) {
        expected.push_back(command);
    }
    expected.push_back(proto::make_select_input_report(proto::Transport::Usb, 0x09));
    expected.push_back(proto::make_usb_start_hid_output());
    expected.push_back(proto::make_player_leds(proto::Transport::Usb, 0x01));

    ASSERT_EQ(t.sent.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto view = expected[i].view();
        EXPECT_EQ(t.sent[i], std::vector<std::uint8_t>(view.begin(), view.end())) << "command " << i;
    }
    EXPECT_TRUE(result.complete());
    EXPECT_EQ(result.answered, expected.size());
}

TEST(Setup, InitializeUsbCountsUnansweredCommands) {
    FakeTransport t;
    t.silent = std::make_pair<std::uint8_t, std::uint8_t>(0x11, 0x01);
    const auto result = transport::initialize_usb(t, 0x01);
    EXPECT_FALSE(result.complete());
    EXPECT_EQ(result.answered + 1, result.sent);
}

TEST(Setup, InitializeUsbWithoutCommandAccessAnswersNothing) {
    FakeTransport t;
    t.commands = false;
    const auto result = transport::initialize_usb(t, 0x01);
    EXPECT_EQ(result.answered, 0u);
    EXPECT_FALSE(result.complete());
}

TEST(Setup, EnableUsbFeaturesSendsTheFeaturesPartOfTheStartUp) {
    FakeTransport t;
    const auto result = transport::enable_usb_features(t);
    ASSERT_EQ(t.sent.size(), 3u);
    const std::vector<std::pair<std::uint8_t, std::uint8_t>> expected = {{0x0C, 0x02}, {0x0A, 0x08}, {0x0C, 0x04}};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(t.sent[i][0], expected[i].first) << "command " << i;
        EXPECT_EQ(t.sent[i][3], expected[i].second) << "command " << i;
        EXPECT_EQ(t.sent[i][2], 0x00) << "command " << i;  // USB transport byte
    }
    EXPECT_EQ(t.sent[0][8], 0x27);  // buttons, sticks, IMU, rumble
    EXPECT_EQ(t.sent[2][8], 0x27);
    EXPECT_TRUE(result.complete());
}

TEST(Setup, InitializeBleFollowsTheConsoleOrder) {
    FakeTransport t;
    const auto result = transport::initialize_ble(t, 0x03);
    ASSERT_EQ(t.sent.size(), 5u);
    // Command and subcommand of each request, and the Bluetooth transport byte everywhere.
    const std::vector<std::pair<std::uint8_t, std::uint8_t>> expected = {
        {0x07, 0x01}, {0x0C, 0x02}, {0x0A, 0x08}, {0x0C, 0x04}, {0x09, 0x07}};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(t.sent[i][0], expected[i].first) << "command " << i;
        EXPECT_EQ(t.sent[i][3], expected[i].second) << "command " << i;
        EXPECT_EQ(t.sent[i][2], 0x01) << "command " << i;
    }
    EXPECT_EQ(t.sent[1][8], 0x2F);  // feature mask
    EXPECT_EQ(t.sent[3][8], 0x2F);
    EXPECT_EQ(t.sent[4][8], 0x03);  // player 2 LEDs
    EXPECT_EQ(t.sent[2], hex("0a 91 01 08 00 14 00 00 01 ff ff ff ff ff ff ff ff 35 00 46 00 00 00 00 00 00 00 00"));
    EXPECT_TRUE(result.complete());
}

TEST(Setup, PairingSendsTheFourStepsInOrder) {
    FakeTransport t;
    const proto::BdAddr host{0xB4, 0x8C, 0x9D, 0x2D, 0x3D, 0xB6};
    const proto::Key128 a1{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    const proto::Key128 a2{16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1};
    // The controller answers 15/04 with its fixed key half and 15/02 with the confirmation.
    auto keys = hex("15 01 01 04 00 f8 00 00 00");
    keys.insert(keys.end(), proto::kControllerKeyB1.begin(), proto::kControllerKeyB1.end());
    t.responses[{0x15, 0x04}] = keys;
    const auto b2 = proto::compute_confirmation(proto::derive_ltk(a1), a2);
    auto confirmation = hex("15 01 01 02 00 f8 00 00 00");
    confirmation.insert(confirmation.end(), b2.begin(), b2.end());
    t.responses[{0x15, 0x02}] = confirmation;

    const auto result = transport::pair_with_host(t, host, a1, a2);
    ASSERT_EQ(t.sent.size(), 4u);
    EXPECT_EQ(t.sent[0][3], 0x01);
    EXPECT_EQ(t.sent[1][3], 0x04);
    EXPECT_EQ(t.sent[2][3], 0x02);
    EXPECT_EQ(t.sent[3][3], 0x03);
    // 15/01 carries the host address twice, reversed.
    EXPECT_EQ(std::vector<std::uint8_t>(t.sent[0].begin() + 10, t.sent[0].begin() + 16),
              hex("b6 3d 2d 9d 8c b4"));
    EXPECT_TRUE(result.complete());
    EXPECT_TRUE(result.b1_matches);
    EXPECT_TRUE(result.b2_matches);
    EXPECT_EQ(result.ltk, proto::derive_ltk(a1));
}

TEST(Setup, PairingStopsAtTheFirstUnansweredStep) {
    FakeTransport t;
    t.silent = std::make_pair<std::uint8_t, std::uint8_t>(0x15, 0x04);
    const auto result = transport::pair_with_host(t, proto::BdAddr{}, proto::Key128{}, proto::Key128{});
    EXPECT_TRUE(result.addresses);
    EXPECT_FALSE(result.keys);
    EXPECT_FALSE(result.finalized);
    EXPECT_EQ(t.sent.size(), 2u);  // nothing after the unanswered key exchange
}

TEST(Setup, ReadPairingInfoReadsTwoBlocks) {
    FakeTransport t;
    t.flash[0x1FA000] = flash_response("02 01 00 01 00 f8 00 00 40 00 00 00 00 a0 1f 00", "01 02");
    t.flash[0x1FA040] = flash_response("02 01 00 01 00 f8 00 00 40 00 00 00 40 a0 1f 00", "03");
    const auto zone = transport::read_pairing_info(t);
    ASSERT_TRUE(zone.has_value());
    ASSERT_EQ(zone->size(), 0x80u);
    EXPECT_EQ((*zone)[0], 0x01);
    EXPECT_EQ((*zone)[0x40], 0x03);
    EXPECT_FALSE(transport::read_pairing_info(*std::make_unique<FakeTransport>()).has_value());
}

TEST(Setup, ReadPairingZoneStopsAtTheFirstUnansweredBlock) {
    FakeTransport t;
    t.flash[0x1FA000] = flash_response("02 01 00 01 00 f8 00 00 40 00 00 00 00 a0 1f 00", "01");
    t.flash[0x1FA040] = flash_response("02 01 00 01 00 f8 00 00 40 00 00 00 40 a0 1f 00", "02");
    const auto zone = transport::read_pairing_zone(t, 8);
    ASSERT_TRUE(zone.has_value());
    EXPECT_EQ(zone->size(), 0x80u);  // the third block is not answered
    EXPECT_EQ((*zone)[0x40], 0x02);
}

TEST(Setup, ReadFlashReadsConsecutiveBlocksAndReportsProgress) {
    FakeTransport t;
    t.flash[0x175000] = flash_response("02 01 00 01 00 f8 00 00 40 00 00 00 00 50 17 00", "44 53 50 48");
    t.flash[0x175040] = flash_response("02 01 00 01 00 f8 00 00 40 00 00 00 40 50 17 00", "aa");
    std::size_t last = 0;
    const auto data = transport::read_flash(t, 0x175000, 2, [&last](std::size_t blocks) { last = blocks; });
    ASSERT_TRUE(data.has_value());
    ASSERT_EQ(data->size(), 0x80u);
    EXPECT_EQ((*data)[0], 0x44);  // "DSPH"
    EXPECT_EQ((*data)[0x40], 0xAA);
    EXPECT_EQ(last, 2u);
    EXPECT_FALSE(transport::read_flash(t, 0x100000, 1).has_value());
}

TEST(Setup, ReadDeviceInfoParsesRealResponses) {
    FakeTransport t;
    load_real_controller(t);
    const auto info = transport::read_device_info(t);

    ASSERT_TRUE(info.firmware.has_value());
    EXPECT_EQ(info.firmware->firmware, (proto::Version{1, 1, 5}));
    EXPECT_EQ(info.firmware->controller_type, static_cast<std::uint8_t>(proto::ControllerType::Pro));
    EXPECT_FALSE(info.firmware->supports_bluetooth_headset());

    ASSERT_TRUE(info.gyro_bias.has_value());
    ASSERT_TRUE(info.accel_bias.has_value());

    // No user calibration: falls back to the factory one.
    ASSERT_TRUE(info.left_stick.has_value());
    EXPECT_FALSE(info.left_stick_user);
    EXPECT_TRUE(info.left_stick->x.valid());
    EXPECT_TRUE(info.left_stick->y.valid());
    EXPECT_FALSE(info.right_stick.has_value());  // factory right block not in the fake
    EXPECT_FALSE(info.serial.has_value());       // factory info block not in the fake
}

TEST(Setup, EverySetupCommandPassesTheSafetyPolicy) {
    FakeTransport t;
    load_real_controller(t);
    (void)transport::read_device_info(t);
    (void)transport::initialize_usb(t, 0x01);
    (void)transport::enable_usb_features(t);
    (void)transport::initialize_ble(t, 0x01);
    (void)transport::select_input_report(t, 0x05);
    ASSERT_FALSE(t.sent.empty());
    for (const auto& command : t.sent) {
        const auto decision = proto::check_host_command(command);
        EXPECT_TRUE(decision.allowed()) << "blocked: " << decision.reason << " (command 0x" << std::hex
                                        << int{command[0]} << "/" << int{command[3]} << ")";
    }
}
