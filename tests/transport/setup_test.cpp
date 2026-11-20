// Controller setup against a fake transport. Responses come from the first USB capture of the
// real controller (fixtures/usb/20261120-111059/init_log.json, firmware 1.1.5).
#include <gtest/gtest.h>

#include <cstdint>
#include <map>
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
    (void)transport::initialize_ble(t, 0x01);
    (void)transport::select_input_report(t, 0x05);
    ASSERT_FALSE(t.sent.empty());
    for (const auto& command : t.sent) {
        const auto decision = proto::check_host_command(command);
        EXPECT_TRUE(decision.allowed()) << "blocked: " << decision.reason << " (command 0x" << std::hex
                                        << int{command[0]} << "/" << int{command[3]} << ")";
    }
}
