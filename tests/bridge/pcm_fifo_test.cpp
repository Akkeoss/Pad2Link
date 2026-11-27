#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "pad2link/bridge/pcm_fifo.hpp"

using pad2link::bridge::PcmFifo;

namespace {

// `ms` milliseconds of PCM, as the host sends it (192-byte packets); every sample = `value`.
std::vector<std::uint8_t> pcm_ms(std::size_t ms, std::int16_t value) {
    std::vector<std::uint8_t> bytes;
    const auto bits = static_cast<std::uint16_t>(value);
    for (std::size_t i = 0; i < ms * PcmFifo::kPairsPerMs * 2; ++i) {
        bytes.push_back(static_cast<std::uint8_t>(bits & 0xFF));
        bytes.push_back(static_cast<std::uint8_t>(bits >> 8));
    }
    return bytes;
}

}  // namespace

TEST(PcmFifo, StartsOnceTwoFramesAreBuffered) {
    PcmFifo fifo;
    std::vector<std::int16_t> frame(PcmFifo::kFramePairs * 2);
    fifo.push(pcm_ms(39, -2));
    EXPECT_FALSE(fifo.read_frame(frame.data()));
    fifo.push(pcm_ms(1, -2));
    EXPECT_DOUBLE_EQ(fifo.buffered_ms(), 40.0);
    ASSERT_TRUE(fifo.read_frame(frame.data()));
    EXPECT_EQ(frame.front(), -2);
    EXPECT_EQ(frame.back(), -2);
    EXPECT_TRUE(fifo.read_frame(frame.data()));  // still playing: one frame is enough
    EXPECT_FALSE(fifo.read_frame(frame.data()));  // empty: underrun
    EXPECT_EQ(fifo.underruns(), 1u);
    fifo.push(pcm_ms(20, 5));
    EXPECT_FALSE(fifo.read_frame(frame.data()));  // waits for 40 ms again
}

TEST(PcmFifo, DropsTheExcessToKeepTheDelayBounded) {
    PcmFifo fifo;
    std::vector<std::int16_t> frame(PcmFifo::kFramePairs * 2);
    fifo.push(pcm_ms(100, 1));  // the host ran ahead: 100 ms queued
    fifo.push(pcm_ms(30, 2));
    ASSERT_TRUE(fifo.read_frame(frame.data()));
    EXPECT_EQ(fifo.dropped_ms(), 70u);  // down to 60 ms, oldest first
    EXPECT_EQ(frame.front(), 1);        // 30 ms of value 1 were left before the value 2
    EXPECT_DOUBLE_EQ(fifo.buffered_ms(), 40.0);
    fifo.clear();
    EXPECT_DOUBLE_EQ(fifo.buffered_ms(), 0.0);
    EXPECT_EQ(fifo.dropped_ms(), 0u);
}
