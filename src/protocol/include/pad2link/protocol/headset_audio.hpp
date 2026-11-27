// Headset audio over Bluetooth (firmware >= 2.0.0).
//
// Microphone (controller -> host), in the headset report (characteristic ...c0f9): each report
// carries a 0x32-byte chunk; two consecutive chunks form one 100-byte Opus packet (48 kHz, mono,
// 20 ms, TOC 0xF8). Bit 3 of the headset state byte marks the first chunk.
// Source: jony25/switch2-pro-controller-windows, docs/AUDIO_RESEARCH.md.
//
// Earpiece (host -> controller jack), on characteristic ...2b06: the console's stream, from
// decrypted console captures (notsosaelin/PicoSwitch2, joshbirnholz/switch2-pico), validated by
// Pad2Link on 27/11/2026 (firmware 2.1.11). 48 kHz stereo CELT-only Opus, 20 ms, 96 kbit/s CBR:
// 240-byte packets with TOC 0xFC. Each packet is split into two writes without response, 5 ms
// apart: 00 04 78 + bytes 0..119, then 00 02 78 + bytes 120..239. (An odd second byte drives
// the actuators instead of the jack.) The stream starts after the commands of commands.hpp
// (make_headset_output, make_headset_mode, make_headset_stream_format).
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

// --- Earpiece ---------------------------------------------------------------------------------

inline constexpr std::uint32_t kHeadsetOutSampleRate = 48000;
inline constexpr std::size_t kHeadsetOutChannels = 2;
inline constexpr std::size_t kHeadsetOutFrameSamples = 960;  // per channel: 20 ms
inline constexpr std::uint32_t kHeadsetOutBitrate = 96000;   // CBR: 240 bytes per 20 ms
inline constexpr std::size_t kHeadsetOutPacketSize = 240;
inline constexpr std::uint8_t kHeadsetOutToc = 0xFC;  // CELT fullband 20 ms, stereo, one frame
inline constexpr std::size_t kHeadsetOutHalfSize = kHeadsetOutPacketSize / 2;
inline constexpr std::size_t kHeadsetOutWriteSize = 3 + kHeadsetOutHalfSize;  // 123 bytes
inline constexpr unsigned kHeadsetOutPeriodMs = 20;
inline constexpr unsigned kHeadsetOutSecondHalfDelayMs = 5;

using HeadsetOutPacket = std::array<std::uint8_t, kHeadsetOutPacketSize>;
using HeadsetOutWrite = std::array<std::uint8_t, kHeadsetOutWriteSize>;

struct HeadsetOutWrites {
    HeadsetOutWrite first;   // 00 04 78 + bytes 0..119
    HeadsetOutWrite second;  // 00 02 78 + bytes 120..239, 5 ms later
};

// Silence (FC FF FE then zeros, a valid CELT packet): sent before the audio and whenever no PCM
// is ready, so that the stream never stops.
[[nodiscard]] HeadsetOutPacket headset_idle_packet() noexcept;

// True for a packet the controller plays: 240 bytes starting with TOC 0xFC.
[[nodiscard]] bool is_headset_out_packet(ByteSpan packet) noexcept;

[[nodiscard]] HeadsetOutWrites split_headset_packet(const HeadsetOutPacket& packet) noexcept;

}  // namespace pad2link::protocol
