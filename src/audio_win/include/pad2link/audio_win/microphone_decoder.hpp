// Opus decoder for the headset microphone over Bluetooth (see protocol/headset_audio.hpp):
// 100-byte packets, 48 kHz mono CELT, 20 ms -> 960 samples.
#pragma once

#include <cstdint>

#include "pad2link/protocol/headset_audio.hpp"

struct OpusDecoder;

namespace pad2link::audio_win {

class MicrophoneDecoder {
public:
    static constexpr int kFrameSamples = 960;

    MicrophoneDecoder();
    ~MicrophoneDecoder();
    MicrophoneDecoder(const MicrophoneDecoder&) = delete;
    MicrophoneDecoder& operator=(const MicrophoneDecoder&) = delete;

    [[nodiscard]] bool ok() const noexcept { return decoder_ != nullptr; }

    // One packet into kFrameSamples mono samples. False on a decoding error.
    bool decode(const protocol::MicPacket& packet, std::int16_t* out) noexcept;

    // kFrameSamples samples standing in for a lost packet (Opus packet loss concealment).
    bool conceal(std::int16_t* out) noexcept;

private:
    OpusDecoder* decoder_ = nullptr;
};

}  // namespace pad2link::audio_win
