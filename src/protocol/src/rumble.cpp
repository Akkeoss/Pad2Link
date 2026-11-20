// HD rumble encoding ported from SDL_hidapi_switch2.c (zlib license).
// Altered source: rewritten in C++ for Pad2Link.
#include "pad2link/protocol/rumble.hpp"

#include <algorithm>

#include "pad2link/protocol/ids.hpp"

namespace pad2link::protocol {

std::array<std::uint8_t, 5> encode_hd_rumble(const HdRumble& r) noexcept {
    return {
        static_cast<std::uint8_t>(r.high_freq & 0xFF),
        static_cast<std::uint8_t>(((r.high_amp >> 4) & 0xFC) | ((r.high_freq >> 8) & 0x03)),
        static_cast<std::uint8_t>((r.high_amp >> 12) | (r.low_freq << 4)),
        static_cast<std::uint8_t>((r.low_amp & 0xC0) | ((r.low_freq >> 4) & 0x3F)),
        static_cast<std::uint8_t>(r.low_amp >> 8),
    };
}

std::uint16_t scale_rumble_amplitude(std::uint16_t amplitude) noexcept {
    return static_cast<std::uint16_t>(static_cast<std::uint32_t>(amplitude) * kRumbleMaxAmplitude / 0xFFFFu);
}

std::size_t build_pro_rumble_report(MutableByteSpan out, Framing framing, std::uint8_t sequence,
                                    const HdRumble& left, const HdRumble& right) noexcept {
    if (out.size() < kRumbleReportMinSize) {
        return 0;
    }
    std::fill(out.begin(), out.end(), std::uint8_t{0});
    out[0] = framing == Framing::WithReportId ? report_id::kRumbleOutput : std::uint8_t{0x00};

    const auto write_block = [&](std::size_t offset, const HdRumble& motor) {
        out[offset] = static_cast<std::uint8_t>(0x50 | (sequence & 0x0F));
        const auto encoded = encode_hd_rumble(motor);
        std::copy(encoded.begin(), encoded.end(), out.begin() + static_cast<std::ptrdiff_t>(offset + 1));
    };
    write_block(0x01, left);
    write_block(0x11, right);
    return out.size();
}

}  // namespace pad2link::protocol
