// Command framing shared by USB (bulk endpoint 0x02/0x82) and Bluetooth LE (command
// characteristic). Only the transport byte differs between the two.
//
//   offset 0  command id
//          1  direction (0x91 host->device, 0x01 device->host)
//          2  transport (0x00 USB, 0x01 Bluetooth)
//          3  subcommand
//          4  unknown (0)
//          5  request: payload length / response: ack
//          6-7 reserved (0)
//          8+ payload
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "pad2link/protocol/bytes.hpp"
#include "pad2link/protocol/ids.hpp"

namespace pad2link::protocol {

inline constexpr std::size_t kCommandHeaderSize = 8;
inline constexpr std::size_t kMaxCommandPayload = 0x80;

struct CommandHeader {
    std::uint8_t command = 0;
    std::uint8_t direction = 0;
    std::uint8_t transport = 0;
    std::uint8_t subcommand = 0;
    std::uint8_t unknown = 0;
    std::uint8_t length_or_ack = 0;
};

// Fixed-capacity command buffer (no heap). size == 0 means "build failed".
struct CommandBuffer {
    static constexpr std::size_t kCapacity = kCommandHeaderSize + kMaxCommandPayload;
    std::array<std::uint8_t, kCapacity> bytes{};
    std::size_t size = 0;

    [[nodiscard]] ByteSpan view() const noexcept { return {bytes.data(), size}; }
    [[nodiscard]] bool ok() const noexcept { return size != 0; }
};

// Writes header + payload into `out`. Returns the number of bytes written, or 0 if the
// payload is too large or `out` too small.
[[nodiscard]] std::size_t build_command(MutableByteSpan out, std::uint8_t command, std::uint8_t subcommand,
                                        Transport transport, ByteSpan payload) noexcept;

[[nodiscard]] CommandBuffer make_command(std::uint8_t command, std::uint8_t subcommand, Transport transport,
                                         ByteSpan payload = {}) noexcept;

[[nodiscard]] std::optional<CommandHeader> parse_header(ByteSpan in) noexcept;

struct Response {
    CommandHeader header;
    ByteSpan payload;  // points into the input buffer
};

// Parses a device->host response. Returns nullopt if too short or not a response.
[[nodiscard]] std::optional<Response> parse_response(ByteSpan in) noexcept;

// Rewrites the transport byte of an already framed command (USB <-> Bluetooth bridging).
bool set_transport(MutableByteSpan command, Transport transport) noexcept;

}  // namespace pad2link::protocol
