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

HeadsetOutPacket headset_idle_packet() noexcept {
    HeadsetOutPacket packet{};
    packet[0] = kHeadsetOutToc;
    packet[1] = 0xFF;
    packet[2] = 0xFE;
    return packet;
}

bool is_headset_out_packet(ByteSpan packet) noexcept {
    return packet.size() == kHeadsetOutPacketSize && packet[0] == kHeadsetOutToc;
}

HeadsetOutWrites split_headset_packet(const HeadsetOutPacket& packet) noexcept {
    HeadsetOutWrites writes{};
    const auto half = static_cast<std::uint8_t>(kHeadsetOutHalfSize);
    writes.first[0] = 0x00;
    writes.first[1] = 0x04;
    writes.first[2] = half;
    writes.second[0] = 0x00;
    writes.second[1] = 0x02;
    writes.second[2] = half;
    std::copy(packet.begin(), packet.begin() + kHeadsetOutHalfSize, writes.first.begin() + 3);
    std::copy(packet.begin() + kHeadsetOutHalfSize, packet.end(), writes.second.begin() + 3);
    return writes;
}

}  // namespace pad2link::protocol
