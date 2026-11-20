// The virtual controller must answer like the real one (descriptors from the USB capture).
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "pad2link/usb_emu/canned.hpp"
#include "pad2link/usb_emu/switch2_device.hpp"

using namespace pad2link::usb_emu;

namespace {

ControlResult get(Switch2Device& device, std::uint8_t request_type, std::uint8_t request, std::uint16_t value,
                  std::uint16_t index, std::uint16_t length) {
    return device.control(SetupPacket{request_type, request, value, index, length}, {});
}

bool contains_utf16(const std::vector<std::uint8_t>& data, const std::string& text) {
    std::vector<std::uint8_t> needle;
    for (const char c : text) {
        needle.push_back(static_cast<std::uint8_t>(c));
        needle.push_back(0);
    }
    return std::search(data.begin(), data.end(), needle.begin(), needle.end()) != data.end();
}

}  // namespace

TEST(Switch2Device, ExportsTheRealIdentity) {
    Switch2Device device;
    const auto& e = device.exported();
    EXPECT_EQ(e.vendor_id, 0x057E);
    EXPECT_EQ(e.product_id, 0x2069);
    EXPECT_EQ(e.bcd_device, 0x0101);
    EXPECT_EQ(e.device_class, 0xEF);  // miscellaneous / interface association
    ASSERT_EQ(e.interfaces.size(), 2u);
    EXPECT_EQ(e.interfaces[0].interface_class, 0x03);  // HID
    EXPECT_EQ(e.interfaces[1].interface_class, 0xFF);  // vendor bulk (WinUSB)
    EXPECT_EQ(e.speed, UsbSpeed::Full);
}

TEST(Switch2Device, StandardDescriptors) {
    Switch2Device device;
    const auto full = get(device, 0x80, 0x06, 0x0100, 0, 18);
    ASSERT_FALSE(full.stall);
    ASSERT_EQ(full.data.size(), 18u);
    EXPECT_EQ(full.data[0], 0x12);
    EXPECT_EQ(full.data[8], 0x7E);
    EXPECT_EQ(get(device, 0x80, 0x06, 0x0100, 0, 8).data.size(), 8u);  // first request of enumeration

    const auto header = get(device, 0x80, 0x06, 0x0200, 0, 9);
    ASSERT_EQ(header.data.size(), 9u);
    EXPECT_EQ(header.data[2], 0x50);  // wTotalLength 80
    EXPECT_EQ(get(device, 0x80, 0x06, 0x0200, 0, 255).data.size(), 80u);

    EXPECT_EQ(get(device, 0x80, 0x06, 0x0300, 0, 255).data, (std::vector<std::uint8_t>{0x04, 0x03, 0x09, 0x04}));
    EXPECT_TRUE(contains_utf16(get(device, 0x80, 0x06, 0x0302, 0x0409, 255).data, "Pro Controller"));
    EXPECT_TRUE(contains_utf16(get(device, 0x80, 0x06, 0x0301, 0x0409, 255).data, "Nintendo"));
    EXPECT_EQ(get(device, 0x80, 0x06, 0x0600, 0, 10).data.size(), 10u);  // device qualifier
    EXPECT_TRUE(get(device, 0x80, 0x06, 0x0F00, 0, 5).stall);             // no BOS
}

TEST(Switch2Device, HidDescriptors) {
    Switch2Device device;
    const auto report = get(device, 0x81, 0x06, 0x2200, 0, 255);
    ASSERT_EQ(report.data.size(), 97u);
    EXPECT_EQ(report.data[0], 0x05);  // Usage Page (Generic Desktop)
    const auto hid = get(device, 0x81, 0x06, 0x2100, 0, 9);
    ASSERT_EQ(hid.data.size(), 9u);
    EXPECT_EQ(hid.data[1], 0x21);
    EXPECT_FALSE(get(device, 0x21, 0x0A, 0, 0, 0).stall);  // SET_IDLE
}

TEST(Switch2Device, MsOsDescriptorsBindWinUsbToInterface1) {
    Switch2Device device;
    const auto ms = get(device, 0x80, 0x06, 0x03EE, 0, 255);
    ASSERT_EQ(ms.data.size(), 18u);
    EXPECT_TRUE(contains_utf16(ms.data, "MSFT100"));
    EXPECT_EQ(ms.data[16], 0x01);  // vendor code

    const auto compat = get(device, 0xC0, 0x01, 0, 0x0004, 64);
    ASSERT_EQ(compat.data.size(), 64u);
    const std::string winusb = "WINUSB";
    EXPECT_NE(std::search(compat.data.begin(), compat.data.end(), winusb.begin(), winusb.end()), compat.data.end());

    const auto properties = get(device, 0xC1, 0x01, 0x0100, 0x0005, 255);
    ASSERT_FALSE(properties.stall);
    EXPECT_EQ(properties.data[0], properties.data.size());  // dwLength (fits in one byte here)
    EXPECT_TRUE(contains_utf16(properties.data, "DeviceInterfaceGUID"));
    EXPECT_TRUE(contains_utf16(properties.data, "{6F13725E-EF0E-4FD3-AE5F-B2DE989EC825}"));
    EXPECT_TRUE(get(device, 0xC0, 0x02, 0, 0x0004, 64).stall);  // unknown vendor code
}

TEST(Switch2Device, InputReportsKeepOnlyTheNewest) {
    Switch2Device device;
    int notified = 0;
    device.on_data_ready([&](std::uint32_t endpoint) { notified += endpoint == 1 ? 1 : 0; });
    for (std::uint8_t i = 1; i <= 3; ++i) {
        const std::vector<std::uint8_t> report(64, i);
        device.push_input_report(report);
    }
    EXPECT_EQ(notified, 3);
    EXPECT_EQ(device.take_in(1, 64)->front(), 2);  // report 1 dropped
    EXPECT_EQ(device.take_in(1, 64)->front(), 3);
    EXPECT_FALSE(device.take_in(1, 64).has_value());
}

TEST(Switch2Device, CommandResponsesAreSplitByTransferSize) {
    Switch2Device device;
    std::vector<std::uint8_t> received;
    device.on_command([&](pad2link::protocol::ByteSpan data) { received.assign(data.begin(), data.end()); });
    const std::vector<std::uint8_t> command = {0x10, 0x91, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00};
    device.out_transfer(2, command);
    EXPECT_EQ(received, command);

    device.push_command_response(std::vector<std::uint8_t>(80, 0xAB));  // flash read: 0x50 bytes
    EXPECT_EQ(device.take_in(2, 64)->size(), 64u);
    EXPECT_EQ(device.take_in(2, 64)->size(), 16u);  // short packet ends the response
    EXPECT_FALSE(device.take_in(2, 64).has_value());
}

TEST(Canned, AnswersCapturedCommandsAndEchoesTheTransport) {
    // 10/01 firmware info, sent over Bluetooth (transport 0x01).
    const std::vector<std::uint8_t> command = {0x10, 0x91, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00};
    const auto response = canned_response(command);
    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)[0], 0x10);
    EXPECT_EQ((*response)[2], 0x01);              // transport echoed
    EXPECT_EQ((*response)[8], 0x01);              // firmware 1.1.5
    EXPECT_EQ((*response)[10], 0x05);
    // Flash reads are matched by address.
    std::vector<std::uint8_t> read = {0x02, 0x91, 0x00, 0x01, 0x00, 0x08, 0x00, 0x00, 0, 0, 0, 0, 0x40, 0x30, 0x01, 0x00};
    EXPECT_TRUE(canned_response(read).has_value());
    read[12] = 0x44;  // 0x013044: never captured
    EXPECT_FALSE(canned_response(read).has_value());
    const auto ack = generic_ack(command);
    EXPECT_EQ(ack.size(), 12u);
    EXPECT_EQ(ack[1], 0x01);
    EXPECT_EQ(ack[5], 0xF8);
}
