#include "pad2link/protocol/headset_audio.hpp"

#include <algorithm>

namespace pad2link::protocol {

std::optional<MicPacket> MicAssembler::feed(const HeadsetReport& report) noexcept {
    if (report.audio_length != kHeadsetAudioChunkSize) {
        if (has_first_) {
            ++orphans_;
            has_first_ = false;
        }
        return std::nullopt;
    }
    if ((report.state.headset_state & kHeadsetFirstChunk) != 0) {
        if (has_first_) {
            ++orphans_;  // two first halves in a row: the second half of the previous one was lost
        }
        std::copy(report.audio.begin(), report.audio.end(), pending_.begin());
        has_first_ = true;
        return std::nullopt;
    }
    if (!has_first_) {
        return std::nullopt;  // second half without its first half
    }
    std::copy(report.audio.begin(), report.audio.end(), pending_.begin() + kHeadsetAudioChunkSize);
    has_first_ = false;
    return pending_;
}

}  // namespace pad2link::protocol
