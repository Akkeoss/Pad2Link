// Microphone audio of the Bluetooth headset report (characteristic ...c0f9, firmware >= 2.0.0).
// Each report carries a 0x32-byte chunk; two consecutive chunks form one 100-byte Opus packet
// (48 kHz, mono, 20 ms, TOC 0xF8). Bit 3 of the headset state byte marks the first chunk.
// Source: jony25/switch2-pro-controller-windows, docs/AUDIO_RESEARCH.md.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "pad2link/protocol/report.hpp"

namespace pad2link::protocol {

inline constexpr std::uint8_t kHeadsetFirstChunk = 0x08;  // in HeadsetReport::state.headset_state
inline constexpr std::size_t kMicPacketSize = 2 * kHeadsetAudioChunkSize;

using MicPacket = std::array<std::uint8_t, kMicPacketSize>;

// Pairs chunks into Opus packets. A first chunk followed by anything but a second chunk is
// dropped (counted in `orphans`).
class MicAssembler {
public:
    [[nodiscard]] std::optional<MicPacket> feed(const HeadsetReport& report) noexcept;

    [[nodiscard]] std::size_t orphans() const noexcept { return orphans_; }

private:
    MicPacket pending_{};
    bool has_first_ = false;
    std::size_t orphans_ = 0;
};

}  // namespace pad2link::protocol
