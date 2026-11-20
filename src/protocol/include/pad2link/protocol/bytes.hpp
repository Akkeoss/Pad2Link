// Little-endian and packed-field helpers. Callers are responsible for bounds checks
// (every parser validates the span length before calling these).
#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace pad2link::protocol {

using ByteSpan = std::span<const std::uint8_t>;
using MutableByteSpan = std::span<std::uint8_t>;

[[nodiscard]] constexpr std::uint16_t read_u16le(ByteSpan d, std::size_t off) noexcept {
    return static_cast<std::uint16_t>(d[off] | (d[off + 1] << 8));
}

[[nodiscard]] constexpr std::int16_t read_i16le(ByteSpan d, std::size_t off) noexcept {
    return static_cast<std::int16_t>(read_u16le(d, off));
}

[[nodiscard]] constexpr std::uint32_t read_u32le(ByteSpan d, std::size_t off) noexcept {
    return static_cast<std::uint32_t>(d[off]) | (static_cast<std::uint32_t>(d[off + 1]) << 8) |
           (static_cast<std::uint32_t>(d[off + 2]) << 16) | (static_cast<std::uint32_t>(d[off + 3]) << 24);
}

[[nodiscard]] constexpr float read_f32le(ByteSpan d, std::size_t off) noexcept {
    return std::bit_cast<float>(read_u32le(d, off));
}

constexpr void write_u32le(MutableByteSpan d, std::size_t off, std::uint32_t v) noexcept {
    d[off] = static_cast<std::uint8_t>(v);
    d[off + 1] = static_cast<std::uint8_t>(v >> 8);
    d[off + 2] = static_cast<std::uint8_t>(v >> 16);
    d[off + 3] = static_cast<std::uint8_t>(v >> 24);
}

// Two 12-bit values packed in 3 bytes: a = b0 | (b1 & 0x0F) << 8, b = (b1 >> 4) | b2 << 4.
struct Packed12Pair {
    std::uint16_t first;
    std::uint16_t second;
};

[[nodiscard]] constexpr Packed12Pair unpack_12bit_pair(ByteSpan d, std::size_t off) noexcept {
    return {
        static_cast<std::uint16_t>(d[off] | ((d[off + 1] & 0x0F) << 8)),
        static_cast<std::uint16_t>((d[off + 1] >> 4) | (d[off + 2] << 4)),
    };
}

}  // namespace pad2link::protocol
