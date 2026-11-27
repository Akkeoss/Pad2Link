#include "pad2link/audio_win/headset_encoder.hpp"

#include <opus/opus.h>

namespace pad2link::audio_win {

namespace proto = pad2link::protocol;

HeadsetEncoder::HeadsetEncoder() {
    int error = OPUS_OK;
    // RESTRICTED_LOWDELAY = CELT only, as the controller expects (the console's TOC 0xFC).
    encoder_ = opus_encoder_create(static_cast<opus_int32>(proto::kHeadsetOutSampleRate),
                                   static_cast<int>(proto::kHeadsetOutChannels), OPUS_APPLICATION_RESTRICTED_LOWDELAY,
                                   &error);
    if (error != OPUS_OK || !encoder_) {
        encoder_ = nullptr;
        return;
    }
    const bool configured =
        opus_encoder_ctl(encoder_, OPUS_SET_BITRATE(static_cast<opus_int32>(proto::kHeadsetOutBitrate))) == OPUS_OK &&
        opus_encoder_ctl(encoder_, OPUS_SET_VBR(0)) == OPUS_OK &&
        opus_encoder_ctl(encoder_, OPUS_SET_BANDWIDTH(OPUS_BANDWIDTH_FULLBAND)) == OPUS_OK &&
        opus_encoder_ctl(encoder_, OPUS_SET_COMPLEXITY(5)) == OPUS_OK;
    if (!configured) {
        opus_encoder_destroy(encoder_);
        encoder_ = nullptr;
    }
}

HeadsetEncoder::~HeadsetEncoder() {
    if (encoder_) {
        opus_encoder_destroy(encoder_);
    }
}

std::optional<proto::HeadsetOutPacket> HeadsetEncoder::encode(const std::int16_t* pcm) noexcept {
    if (!encoder_) {
        return std::nullopt;
    }
    proto::HeadsetOutPacket packet{};
    const auto size = opus_encode(encoder_, pcm, static_cast<int>(proto::kHeadsetOutFrameSamples), packet.data(),
                                  static_cast<opus_int32>(packet.size()));
    if (size != static_cast<opus_int32>(packet.size()) ||
        !proto::is_headset_out_packet(proto::ByteSpan(packet.data(), packet.size()))) {
        return std::nullopt;
    }
    return packet;
}

}  // namespace pad2link::audio_win
