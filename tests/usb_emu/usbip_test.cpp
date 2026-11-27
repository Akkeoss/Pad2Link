// USB/IP wire format, checked against the layouts of Documentation/usb/usbip_protocol.rst.
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <vector>

#include "pad2link/usb_emu/usbip.hpp"

using namespace pad2link::usb_emu;

namespace {

ExportedDevice sample_device() {
    ExportedDevice d;
    d.path = "/sys/devices/pad2link/1-1";
    d.bus_id = "1-1";
    d.vendor_id = 0x057E;
    d.product_id = 0x2069;
    d.bcd_device = 0x0101;
    d.device_class = 0xEF;
    d.device_subclass = 0x02;
    d.device_protocol = 0x01;
    d.interfaces = {{0x03, 0x00, 0x00}, {0xFF, 0x00, 0x00}};
    return d;
}

std::uint32_t be32(const std::vector<std::uint8_t>& d, std::size_t off) {
    return (std::uint32_t{d[off]} << 24) | (std::uint32_t{d[off + 1]} << 16) | (std::uint32_t{d[off + 2]} << 8) |
           d[off + 3];
}

}  // namespace

TEST(Usbip, DevlistReplyLayout) {
    const auto reply = encode_devlist_reply({sample_device()});
    // header 8 + count 4 + device 312 + 2 interfaces * 4
    ASSERT_EQ(reply.size(), 8u + 4u + 312u + 8u);
    EXPECT_EQ(reply[0], 0x01);  // version 0x0111
    EXPECT_EQ(reply[1], 0x11);
    EXPECT_EQ(reply[2], 0x00);  // OP_REP_DEVLIST 0x0005
    EXPECT_EQ(reply[3], 0x05);
    EXPECT_EQ(be32(reply, 8), 1u);  // one device
    const std::size_t dev = 12;
    EXPECT_EQ(reply[dev + 256], '1');  // bus id after the 256-byte path
    EXPECT_EQ(be32(reply, dev + 288), 1u);   // bus number
    EXPECT_EQ(be32(reply, dev + 296), 3u);   // speed: high
    EXPECT_EQ(reply[dev + 300], 0x05);       // idVendor 0x057E big-endian
    EXPECT_EQ(reply[dev + 301], 0x7E);
    EXPECT_EQ(reply[dev + 302], 0x20);       // idProduct 0x2069
    EXPECT_EQ(reply[dev + 303], 0x69);
    EXPECT_EQ(reply[dev + 311], 2);          // bNumInterfaces
    EXPECT_EQ(reply[dev + 312], 0x03);       // first interface class (HID)
    EXPECT_EQ(reply[dev + 316], 0xFF);       // second interface class (vendor)
}

TEST(Usbip, ImportReply) {
    const auto device = sample_device();
    const auto ok = encode_import_reply(&device);
    ASSERT_EQ(ok.size(), 8u + 312u);
    EXPECT_EQ(be32(ok, 4), 0u);
    const auto failed = encode_import_reply(nullptr);
    ASSERT_EQ(failed.size(), 8u);
    EXPECT_EQ(be32(failed, 4), 1u);
    EXPECT_EQ(device.devid(), 0x00010001u);
}

TEST(Usbip, ParsesImportBusId) {
    std::array<std::uint8_t, 32> body{};
    body[0] = '1';
    body[1] = '-';
    body[2] = '1';
    EXPECT_EQ(parse_import_request_bus_id(body), std::string("1-1"));
    EXPECT_FALSE(parse_import_request_bus_id(ByteSpan(body.data(), 10)).has_value());
}

TEST(Usbip, ParsesSubmitHeader) {
    // CMD_SUBMIT, seq 7, devid 0x10001, IN, ep 0, flags 0x200, length 18, setup GET_DESCRIPTOR(device)
    const std::vector<std::uint8_t> header = {
        0, 0, 0, 1, 0, 0, 0, 7, 0, 1, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 18,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x80, 0x06, 0x00, 0x01, 0x00, 0x00, 0x12, 0x00};
    const auto cmd = parse_urb_header(header);
    ASSERT_TRUE(cmd.has_value());
    EXPECT_EQ(cmd->command, kCmdSubmit);
    EXPECT_EQ(cmd->submit.seqnum, 7u);
    EXPECT_EQ(cmd->submit.devid, 0x10001u);
    EXPECT_EQ(cmd->submit.direction, kDirIn);
    EXPECT_EQ(cmd->submit.endpoint, 0u);
    EXPECT_EQ(cmd->submit.transfer_buffer_length, 18);
    const auto setup = parse_setup(cmd->submit.setup);
    EXPECT_EQ(setup.request_type, 0x80);
    EXPECT_EQ(setup.request, 0x06);
    EXPECT_EQ(setup.value, 0x0100);
    EXPECT_EQ(setup.length, 18);
    EXPECT_TRUE(setup.device_to_host());
}

TEST(Usbip, ParsesUnlinkHeader) {
    std::vector<std::uint8_t> header(48, 0);
    header[3] = 2;    // CMD_UNLINK
    header[7] = 9;    // seqnum
    header[23] = 5;   // unlink seqnum
    const auto cmd = parse_urb_header(header);
    ASSERT_TRUE(cmd.has_value());
    EXPECT_EQ(cmd->command, kCmdUnlink);
    EXPECT_EQ(cmd->unlink.seqnum, 9u);
    EXPECT_EQ(cmd->unlink.unlink_seqnum, 5u);
    EXPECT_FALSE(parse_urb_header(std::vector<std::uint8_t>(20, 0)).has_value());
}

TEST(Usbip, RetSubmitAndUnlinkLayouts) {
    const std::vector<std::uint8_t> data = {0x12, 0x01};
    const auto ret = encode_ret_submit(7, kStatusOk, 2, data);
    ASSERT_EQ(ret.size(), 48u + 2u);
    EXPECT_EQ(be32(ret, 0), kRetSubmit);
    EXPECT_EQ(be32(ret, 4), 7u);
    EXPECT_EQ(be32(ret, 20), 0u);   // status
    EXPECT_EQ(be32(ret, 24), 2u);   // actual length
    EXPECT_EQ(ret[48], 0x12);
    const auto stall = encode_ret_submit(8, kStatusStall, 0, {});
    EXPECT_EQ(static_cast<std::int32_t>(be32(stall, 20)), -32);
    const auto unlink = encode_ret_unlink(9, kStatusUnlinked);
    ASSERT_EQ(unlink.size(), 48u);
    EXPECT_EQ(be32(unlink, 0), kRetUnlink);
    EXPECT_EQ(static_cast<std::int32_t>(be32(unlink, 20)), -104);
}

TEST(Usbip, IsoPacketDescriptorsRoundTrip) {
    // Two descriptors as a client sends them: offset, length, actual_length, status (big-endian).
    std::vector<std::uint8_t> raw(2 * kIsoPacketDescriptorSize, 0);
    raw[7] = 192;                   // packet 0: offset 0, length 192
    raw[16 + 2] = 0x00, raw[16 + 3] = 192;  // packet 1: offset 192
    raw[16 + 7] = 192;              // length 192
    raw.push_back(0xAA);            // trailing partial descriptor: ignored
    const auto packets = parse_iso_packets(raw);
    ASSERT_EQ(packets.size(), 2u);
    EXPECT_EQ(packets[0].offset, 0u);
    EXPECT_EQ(packets[0].length, 192u);
    EXPECT_EQ(packets[1].offset, 192u);
    EXPECT_EQ(packets[1].length, 192u);
}

TEST(Usbip, RetSubmitIsoCarriesPackedDataThenDescriptors) {
    std::vector<IsoPacket> packets = {{0, 192, 192, 0}, {192, 192, 100, 0}, {384, 192, 0, -18}};
    const std::vector<std::uint8_t> data(292, 0x5A);  // IN: 192 + 100 bytes packed
    const auto ret = encode_ret_submit_iso(11, kStatusOk, 1234, packets, data);
    ASSERT_EQ(ret.size(), 48u + 292u + 3u * 16u);
    EXPECT_EQ(be32(ret, 0), kRetSubmit);
    EXPECT_EQ(be32(ret, 4), 11u);
    EXPECT_EQ(be32(ret, 24), 292u);   // actual length: sum of the packets
    EXPECT_EQ(be32(ret, 28), 1234u);  // start frame
    EXPECT_EQ(be32(ret, 32), 3u);     // number of packets
    EXPECT_EQ(be32(ret, 36), 1u);     // error count
    EXPECT_EQ(ret[48], 0x5A);
    const std::size_t d = 48 + 292;
    EXPECT_EQ(be32(ret, d + 16 + 0), 192u);  // packet 1 offset
    EXPECT_EQ(be32(ret, d + 16 + 8), 100u);  // packet 1 actual length
    EXPECT_EQ(static_cast<std::int32_t>(be32(ret, d + 32 + 12)), -18);
}
