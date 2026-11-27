// FIFO of 48 kHz stereo 16-bit PCM between a producer on its own clock (the host's headphone
// stream on the virtual controller, one 192-byte packet per ms) and the 20 ms headset stream to
// the controller. The delay stays bounded: reading starts once `start_frames` 20 ms frames are
// buffered, an empty FIFO pauses reading until then again (an underrun), and the excess beyond
// `max_frames` is dropped down to `target_frames` (clock drift, stalls). Thread-safe. Portable.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>

#include "pad2link/protocol/bytes.hpp"

namespace pad2link::bridge {

class PcmFifo {
public:
    static constexpr std::size_t kFramePairs = 960;  // stereo sample pairs per 20 ms
    static constexpr std::size_t kPairsPerMs = 48;

    explicit PcmFifo(std::size_t start_frames = 2, std::size_t target_frames = 3, std::size_t max_frames = 6) noexcept
        : start_(start_frames * kFramePairs), target_(target_frames * kFramePairs), max_(max_frames * kFramePairs) {}

    // Interleaved little-endian 16-bit samples (left, right, ...). A trailing odd byte is dropped.
    void push(protocol::ByteSpan pcm);

    // One 20 ms frame (kFramePairs pairs, 2 * kFramePairs values); false when not ready.
    bool read_frame(std::int16_t* out);

    void clear();

    [[nodiscard]] double buffered_ms() const;
    [[nodiscard]] std::uint64_t underruns() const;
    [[nodiscard]] std::uint64_t dropped_ms() const;

private:
    const std::size_t start_, target_, max_;  // in pairs
    mutable std::mutex mutex_;
    std::deque<std::int16_t> samples_;  // 2 per pair
    bool playing_ = false;
    std::uint64_t underruns_ = 0, dropped_pairs_ = 0;
};

}  // namespace pad2link::bridge
