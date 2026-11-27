#include "pad2link/usb_emu/usbip.hpp"

#include <algorithm>
#include <cstring>

namespace pad2link::usb_emu {

namespace {

class Writer {
public:
    void u8(std::uint8_t v) { out_.push_back(v); }
    void u16(std::uint16_t v) {
        u8(static_cast<std::uint8_t>(v >> 8));
        u8(static_cast<std::uint8_t>(v));
    }
    void u32(std::uint32_t v) {
        u16(static_cast<std::uint16_t>(v >> 16));
        u16(static_cast<std::uint16_t>(v));
    }
    void s32(std::int32_t v) { u32(static_cast<std::uint32_t>(v)); }
    void fixed_string(const std::string& text, std::size_t size) {
        for (std::size_t i = 0; i < size; ++i) {
            u8(i < text.size() ? static_cast<std::uint8_t>(text[i]) : 0);  // zero padded
        }
    }
    void zeros(std::size_t count) { out_.insert(out_.end(), count, 0); }
    void bytes(ByteSpan data) { out_.insert(out_.end(), data.begin(), data.end()); }
    std::vector<std::uint8_t> take() { return std::move(out_); }

private:
    std::vector<std::uint8_t> out_;
};

std::uint16_t be16(ByteSpan d, std::size_t off) noexcept {
    return static_cast<std::uint16_t>((d[off] << 8) | d[off + 1]);
}

std::uint32_t be32(ByteSpan d, std::size_t off) noexcept {
    return (static_cast<std::uint32_t>(be16(d, off)) << 16) | be16(d, off + 2);
}

void write_device(Writer& w, const ExportedDevice& d) {
    w.fixed_string(d.path, kPathSize);
    w.fixed_string(d.bus_id, kBusIdSize);
    w.u32(d.bus_number);
    w.u32(d.device_number);
    w.u32(static_cast<std::uint32_t>(d.speed));
    w.u16(d.vendor_id);
    w.u16(d.product_id);
    w.u16(d.bcd_device);
    w.u8(d.device_class);
    w.u8(d.device_subclass);
    w.u8(d.device_protocol);
    w.u8(d.configuration_value);
    w.u8(d.configuration_count);
    w.u8(static_cast<std::uint8_t>(d.interfaces.size()));
}

}  // namespace

std::optional<OpHeader> parse_op_header(ByteSpan in) noexcept {
    if (in.size() < kOpHeaderSize) {
        return std::nullopt;
    }
    return OpHeader{be16(in, 0), be16(in, 2), be32(in, 4)};
}

std::vector<std::uint8_t> encode_devlist_reply(const std::vector<ExportedDevice>& devices) {
    Writer w;
    w.u16(kUsbipVersion);
    w.u16(kOpRepDevlist);
    w.u32(0);
    w.u32(static_cast<std::uint32_t>(devices.size()));
    for (const auto& d : devices) {
        write_device(w, d);
        for (const auto& itf : d.interfaces) {
            w.u8(itf.interface_class);
            w.u8(itf.interface_subclass);
            w.u8(itf.interface_protocol);
            w.u8(0);  // padding
        }
    }
    return w.take();
}

std::optional<std::string> parse_import_request_bus_id(ByteSpan body) noexcept {
    if (body.size() < kBusIdSize) {
        return std::nullopt;
    }
    std::string id;
    for (std::size_t i = 0; i < kBusIdSize && body[i] != 0; ++i) {
        id.push_back(static_cast<char>(body[i]));
    }
    return id;
}

std::vector<std::uint8_t> encode_import_reply(const ExportedDevice* device) {
    Writer w;
    w.u16(kUsbipVersion);
    w.u16(kOpRepImport);
    w.u32(device != nullptr ? 0 : 1);
    if (device != nullptr) {
        write_device(w, *device);
    }
    return w.take();
}

SetupPacket parse_setup(const std::array<std::uint8_t, 8>& raw) noexcept {
    SetupPacket s;
    s.request_type = raw[0];
    s.request = raw[1];
    s.value = static_cast<std::uint16_t>(raw[2] | (raw[3] << 8));
    s.index = static_cast<std::uint16_t>(raw[4] | (raw[5] << 8));
    s.length = static_cast<std::uint16_t>(raw[6] | (raw[7] << 8));
    return s;
}

std::optional<UrbCommand> parse_urb_header(ByteSpan h) noexcept {
    if (h.size() < kUrbHeaderSize) {
        return std::nullopt;
    }
    UrbCommand cmd;
    cmd.command = be32(h, 0);
    if (cmd.command == kCmdSubmit) {
        auto& s = cmd.submit;
        s.seqnum = be32(h, 4);
        s.devid = be32(h, 8);
        s.direction = be32(h, 12);
        s.endpoint = be32(h, 16);
        s.transfer_flags = be32(h, 20);
        s.transfer_buffer_length = static_cast<std::int32_t>(be32(h, 24));
        s.start_frame = static_cast<std::int32_t>(be32(h, 28));
        s.number_of_packets = static_cast<std::int32_t>(be32(h, 32));
        s.interval = static_cast<std::int32_t>(be32(h, 36));
        std::copy(h.begin() + 40, h.begin() + 48, s.setup.begin());
        return cmd;
    }
    if (cmd.command == kCmdUnlink) {
        cmd.unlink.seqnum = be32(h, 4);
        cmd.unlink.devid = be32(h, 8);
        cmd.unlink.unlink_seqnum = be32(h, 20);
        return cmd;
    }
    return std::nullopt;
}

std::vector<std::uint8_t> encode_ret_submit(std::uint32_t seqnum, std::int32_t status, std::int32_t actual_length,
                                            ByteSpan data) {
    Writer w;
    w.u32(kRetSubmit);
    w.u32(seqnum);
    w.u32(0);  // devid, direction, ep: zero in replies
    w.u32(0);
    w.u32(0);
    w.s32(status);
    w.s32(actual_length);
    w.s32(0);          // start_frame
    w.s32(-1);         // number_of_packets: -1 for non-isochronous transfers (as Linux does)
    w.s32(0);          // error_count
    w.zeros(8);        // padding (setup)
    w.bytes(data);
    return w.take();
}

std::vector<IsoPacket> parse_iso_packets(ByteSpan raw) {
    std::vector<IsoPacket> packets;
    for (std::size_t i = 0; i + kIsoPacketDescriptorSize <= raw.size(); i += kIsoPacketDescriptorSize) {
        packets.push_back({be32(raw, i), be32(raw, i + 4), be32(raw, i + 8), static_cast<std::int32_t>(be32(raw, i + 12))});
    }
    return packets;
}

std::vector<std::uint8_t> encode_ret_submit_iso(std::uint32_t seqnum, std::int32_t status, std::int32_t start_frame,
                                                const std::vector<IsoPacket>& packets, ByteSpan data) {
    std::uint32_t actual = 0;
    std::int32_t errors = 0;
    for (const auto& p : packets) {
        actual += p.actual_length;
        errors += p.status != 0 ? 1 : 0;
    }
    Writer w;
    w.u32(kRetSubmit);
    w.u32(seqnum);
    w.u32(0);  // devid, direction, ep: zero in replies
    w.u32(0);
    w.u32(0);
    w.s32(status);
    w.s32(static_cast<std::int32_t>(actual));
    w.s32(start_frame);
    w.s32(static_cast<std::int32_t>(packets.size()));
    w.s32(errors);
    w.zeros(8);  // padding (setup)
    w.bytes(data);
    for (const auto& p : packets) {
        w.u32(p.offset);
        w.u32(p.length);
        w.u32(p.actual_length);
        w.s32(p.status);
    }
    return w.take();
}

std::vector<std::uint8_t> encode_ret_unlink(std::uint32_t seqnum, std::int32_t status) {
    Writer w;
    w.u32(kRetUnlink);
    w.u32(seqnum);
    w.u32(0);
    w.u32(0);
    w.u32(0);
    w.s32(status);
    w.zeros(24);
    return w.take();
}

}  // namespace pad2link::usb_emu
