#include "pad2link/protocol/command.hpp"

#include <algorithm>

namespace pad2link::protocol {

std::size_t build_command(MutableByteSpan out, std::uint8_t command, std::uint8_t subcommand, Transport transport,
                          ByteSpan payload) noexcept {
    if (payload.size() > kMaxCommandPayload) {
        return 0;
    }
    const std::size_t total = kCommandHeaderSize + payload.size();
    if (out.size() < total) {
        return 0;
    }
    out[0] = command;
    out[1] = kDirHostToDevice;
    out[2] = static_cast<std::uint8_t>(transport);
    out[3] = subcommand;
    out[4] = 0x00;
    out[5] = static_cast<std::uint8_t>(payload.size());
    out[6] = 0x00;
    out[7] = 0x00;
    std::copy(payload.begin(), payload.end(), out.begin() + kCommandHeaderSize);
    return total;
}

CommandBuffer make_command(std::uint8_t command, std::uint8_t subcommand, Transport transport,
                           ByteSpan payload) noexcept {
    CommandBuffer buffer;
    buffer.size = build_command(buffer.bytes, command, subcommand, transport, payload);
    return buffer;
}

std::optional<CommandHeader> parse_header(ByteSpan in) noexcept {
    if (in.size() < kCommandHeaderSize) {
        return std::nullopt;
    }
    return CommandHeader{in[0], in[1], in[2], in[3], in[4], in[5]};
}

std::optional<Response> parse_response(ByteSpan in) noexcept {
    const auto header = parse_header(in);
    if (!header || header->direction != kDirDeviceToHost) {
        return std::nullopt;
    }
    return Response{*header, in.subspan(kCommandHeaderSize)};
}

bool set_transport(MutableByteSpan command, Transport transport) noexcept {
    if (command.size() < kCommandHeaderSize) {
        return false;
    }
    command[2] = static_cast<std::uint8_t>(transport);
    return true;
}

}  // namespace pad2link::protocol
