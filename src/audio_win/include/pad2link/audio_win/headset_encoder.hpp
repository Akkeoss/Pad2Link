// Opus encoder in the format the controller's jack plays (see protocol/headset_audio.hpp):
// 48 kHz stereo, CELT only, fullband, 20 ms, 96 kbit/s CBR -> 240-byte packets, TOC 0xFC.
#pragma once

#include <cstdint>
#include <optional>

#include "pad2link/protocol/headset_audio.hpp"

struct OpusEncoder;

namespace pad2link::audio_win {

class HeadsetEncoder {
public:
    HeadsetEncoder();
    ~HeadsetEncoder();
    HeadsetEncoder(const HeadsetEncoder&) = delete;
    HeadsetEncoder& operator=(const HeadsetEncoder&) = delete;

    [[nodiscard]] bool ok() const noexcept { return encoder_ != nullptr; }

    // `pcm`: 960 interleaved stereo sample pairs. Nothing if libopus returns anything but a
    // 240-byte stereo CELT packet (the controller would not play it).
    [[nodiscard]] std::optional<protocol::HeadsetOutPacket> encode(const std::int16_t* pcm) noexcept;

private:
    OpusEncoder* encoder_ = nullptr;
};

}  // namespace pad2link::audio_win
