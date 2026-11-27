#include "pad2link/audio_win/microphone_decoder.hpp"

#include <opus/opus.h>

namespace pad2link::audio_win {

MicrophoneDecoder::MicrophoneDecoder() {
    int error = OPUS_OK;
    decoder_ = opus_decoder_create(48000, 1, &error);
    if (error != OPUS_OK) {
        decoder_ = nullptr;
    }
}

MicrophoneDecoder::~MicrophoneDecoder() {
    if (decoder_) {
        opus_decoder_destroy(decoder_);
    }
}

bool MicrophoneDecoder::decode(const protocol::MicPacket& packet, std::int16_t* out) noexcept {
    return decoder_ && opus_decode(decoder_, packet.data(), static_cast<opus_int32>(packet.size()), out, kFrameSamples,
                                   0) == kFrameSamples;
}

bool MicrophoneDecoder::conceal(std::int16_t* out) noexcept {
    return decoder_ && opus_decode(decoder_, nullptr, 0, out, kFrameSamples, 0) == kFrameSamples;
}

}  // namespace pad2link::audio_win
