#include <gtest/gtest.h>

#include "pad2link/protocol/headset_audio.hpp"

using namespace pad2link::protocol;

namespace {

HeadsetReport chunk(std::uint8_t state, std::uint8_t fill, std::uint8_t length = kHeadsetAudioChunkSize) {
    HeadsetReport r;
    r.state.headset_state = state;
    r.audio_length = length;
    r.audio.fill(fill);
    return r;
}

}  // namespace

TEST(MicAssembler, JoinsAFirstAndASecondChunk) {
    MicAssembler a;
    EXPECT_FALSE(a.feed(chunk(0x0F, 0xF8)).has_value());  // headset + mic, first chunk
    const auto packet = a.feed(chunk(0x07, 0x11));
    ASSERT_TRUE(packet.has_value());
    EXPECT_EQ(packet->front(), 0xF8);
    EXPECT_EQ((*packet)[kHeadsetAudioChunkSize - 1], 0xF8);
    EXPECT_EQ((*packet)[kHeadsetAudioChunkSize], 0x11);
    EXPECT_EQ(packet->back(), 0x11);
    EXPECT_EQ(a.orphans(), 0u);
}

TEST(MicAssembler, IgnoresASecondChunkWithoutItsFirst) {
    MicAssembler a;
    EXPECT_FALSE(a.feed(chunk(0x07, 0x11)).has_value());
    EXPECT_FALSE(a.feed(chunk(0x0F, 0xF8)).has_value());
    EXPECT_TRUE(a.feed(chunk(0x07, 0x22)).has_value());
    EXPECT_EQ(a.orphans(), 0u);
}

TEST(MicAssembler, CountsAFirstChunkWhoseSecondWasLost) {
    MicAssembler a;
    EXPECT_FALSE(a.feed(chunk(0x0F, 0x01)).has_value());
    EXPECT_FALSE(a.feed(chunk(0x0F, 0x02)).has_value());  // second half of 0x01 lost
    const auto packet = a.feed(chunk(0x07, 0x03));
    ASSERT_TRUE(packet.has_value());
    EXPECT_EQ(packet->front(), 0x02);
    EXPECT_EQ(a.orphans(), 1u);
}

TEST(MicAssembler, SkipsReportsWithoutAudio) {
    MicAssembler a;
    EXPECT_FALSE(a.feed(chunk(0x0F, 0x01)).has_value());
    EXPECT_FALSE(a.feed(chunk(0x00, 0x00, 0)).has_value());  // jack empty
    EXPECT_FALSE(a.feed(chunk(0x07, 0x03)).has_value());
    EXPECT_EQ(a.orphans(), 1u);
}
