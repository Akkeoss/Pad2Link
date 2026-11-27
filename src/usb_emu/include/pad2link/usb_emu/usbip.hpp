// USB/IP protocol, version 1.1.1 (Linux Documentation/usb/usbip_protocol.rst), the wire
// format spoken by usbip-win2's client driver. Every field is big-endian.
//
// Two phases on one TCP connection:
//   1. operations: OP_REQ_DEVLIST / OP_REP_DEVLIST, OP_REQ_IMPORT / OP_REP_IMPORT
//   2. after a successful import, URB traffic: USBIP_CMD_SUBMIT / USBIP_RET_SUBMIT and
//      USBIP_CMD_UNLINK / USBIP_RET_UNLINK, each with a 48-byte header.
// Portable: no OS headers.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "pad2link/protocol/bytes.hpp"

namespace pad2link::usb_emu {

using protocol::ByteSpan;

inline constexpr std::uint16_t kUsbipVersion = 0x0111;
inline constexpr std::uint16_t kOpReqDevlist = 0x8005;
inline constexpr std::uint16_t kOpRepDevlist = 0x0005;
inline constexpr std::uint16_t kOpReqImport = 0x8003;
inline constexpr std::uint16_t kOpRepImport = 0x0003;

inline constexpr std::uint32_t kCmdSubmit = 0x00000001;
inline constexpr std::uint32_t kCmdUnlink = 0x00000002;
inline constexpr std::uint32_t kRetSubmit = 0x00000003;
inline constexpr std::uint32_t kRetUnlink = 0x00000004;

inline constexpr std::size_t kOpHeaderSize = 8;
inline constexpr std::size_t kBusIdSize = 32;
inline constexpr std::size_t kPathSize = 256;
inline constexpr std::size_t kUrbHeaderSize = 48;

inline constexpr std::uint32_t kDirOut = 0;
inline constexpr std::uint32_t kDirIn = 1;

// Linux USB speeds as carried by the protocol.
enum class UsbSpeed : std::uint32_t { Low = 1, Full = 2, High = 3, Super = 5 };

// URB completion statuses (negative Linux errno values).
inline constexpr std::int32_t kStatusOk = 0;
inline constexpr std::int32_t kStatusStall = -32;       // -EPIPE
inline constexpr std::int32_t kStatusUnlinked = -104;   // -ECONNRESET
inline constexpr std::int32_t kStatusShutdown = -108;   // -ESHUTDOWN

struct OpHeader {
    std::uint16_t version = 0;
    std::uint16_t code = 0;
    std::uint32_t status = 0;
};

[[nodiscard]] std::optional<OpHeader> parse_op_header(ByteSpan in) noexcept;

// Everything OP_REP_DEVLIST and OP_REP_IMPORT say about the exported device.
struct ExportedDevice {
    std::string path;    // sysfs-like path, informative
    std::string bus_id;  // e.g. "1-1", what the client passes to attach -b
    std::uint32_t bus_number = 1;
    std::uint32_t device_number = 1;
    UsbSpeed speed = UsbSpeed::High;
    std::uint16_t vendor_id = 0;
    std::uint16_t product_id = 0;
    std::uint16_t bcd_device = 0;
    std::uint8_t device_class = 0;
    std::uint8_t device_subclass = 0;
    std::uint8_t device_protocol = 0;
    std::uint8_t configuration_value = 1;
    std::uint8_t configuration_count = 1;
    struct Interface {
        std::uint8_t interface_class = 0;
        std::uint8_t interface_subclass = 0;
        std::uint8_t interface_protocol = 0;
    };
    std::vector<Interface> interfaces;

    [[nodiscard]] std::uint32_t devid() const noexcept { return (bus_number << 16) | device_number; }
};

[[nodiscard]] std::vector<std::uint8_t> encode_devlist_reply(const std::vector<ExportedDevice>& devices);
// OP_REQ_IMPORT carries the bus ID right after the header.
[[nodiscard]] std::optional<std::string> parse_import_request_bus_id(ByteSpan body) noexcept;
// `device` == nullptr encodes a failed import (status 1, header only).
[[nodiscard]] std::vector<std::uint8_t> encode_import_reply(const ExportedDevice* device);

struct SetupPacket {
    std::uint8_t request_type = 0;
    std::uint8_t request = 0;
    std::uint16_t value = 0;
    std::uint16_t index = 0;
    std::uint16_t length = 0;

    [[nodiscard]] bool device_to_host() const noexcept { return (request_type & 0x80) != 0; }
};

[[nodiscard]] SetupPacket parse_setup(const std::array<std::uint8_t, 8>& raw) noexcept;  // little-endian fields

struct CmdSubmit {
    std::uint32_t seqnum = 0;
    std::uint32_t devid = 0;
    std::uint32_t direction = kDirOut;
    std::uint32_t endpoint = 0;  // number only (0-15), direction is separate
    std::uint32_t transfer_flags = 0;
    std::int32_t transfer_buffer_length = 0;
    std::int32_t start_frame = 0;
    std::int32_t number_of_packets = 0;
    std::int32_t interval = 0;
    std::array<std::uint8_t, 8> setup{};
};

struct CmdUnlink {
    std::uint32_t seqnum = 0;
    std::uint32_t devid = 0;
    std::uint32_t unlink_seqnum = 0;
};

// Parses a 48-byte URB header. The caller then reads the OUT payload of a submit
// (transfer_buffer_length bytes when direction == kDirOut) and any isochronous descriptors.
struct UrbCommand {
    std::uint32_t command = 0;
    CmdSubmit submit;  // valid when command == kCmdSubmit
    CmdUnlink unlink;  // valid when command == kCmdUnlink
};

[[nodiscard]] std::optional<UrbCommand> parse_urb_header(ByteSpan header) noexcept;

// RET_SUBMIT header followed by `data` (IN transfers only; empty for OUT).
[[nodiscard]] std::vector<std::uint8_t> encode_ret_submit(std::uint32_t seqnum, std::int32_t status,
                                                          std::int32_t actual_length, ByteSpan data);

// Isochronous packet descriptor: 16 bytes, big-endian, after the payload of an isochronous
// CMD_SUBMIT (number_of_packets of them) and of its RET_SUBMIT.
inline constexpr std::size_t kIsoPacketDescriptorSize = 16;

struct IsoPacket {
    std::uint32_t offset = 0;  // in the transfer buffer
    std::uint32_t length = 0;
    std::uint32_t actual_length = 0;
    std::int32_t status = 0;
};

// `raw` holds whole descriptors (a trailing partial one is ignored).
[[nodiscard]] std::vector<IsoPacket> parse_iso_packets(ByteSpan raw);

// RET_SUBMIT of an isochronous URB: header (actual_length = sum of the packets' actual lengths,
// error_count = packets with a non-zero status), then `data`, then the descriptors. For IN,
// `data` holds the packets' bytes packed one after the other (actual_length each), as the Linux
// usbip host sends them; the client spreads them back to their offsets. Empty for OUT.
[[nodiscard]] std::vector<std::uint8_t> encode_ret_submit_iso(std::uint32_t seqnum, std::int32_t status,
                                                              std::int32_t start_frame,
                                                              const std::vector<IsoPacket>& packets, ByteSpan data);
[[nodiscard]] std::vector<std::uint8_t> encode_ret_unlink(std::uint32_t seqnum, std::int32_t status);

}  // namespace pad2link::usb_emu
