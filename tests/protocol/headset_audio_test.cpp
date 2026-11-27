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

TEST(HeadsetOutput, IdlePacketIsTheConsoleSilence) {
    const auto idle = headset_idle_packet();
    EXPECT_EQ(idle[0], 0xFC);
    EXPECT_EQ(idle[1], 0xFF);
    EXPECT_EQ(idle[2], 0xFE);
    for (std::size_t i = 3; i < idle.size(); ++i) {
        ASSERT_EQ(idle[i], 0x00) << i;
    }
    EXPECT_TRUE(is_headset_out_packet(ByteSpan(idle.data(), idle.size())));
}

TEST(HeadsetOutput, AcceptsOnly240ByteStereoCeltPackets) {
    auto packet = headset_idle_packet();
    EXPECT_FALSE(is_headset_out_packet(ByteSpan(packet.data(), 239)));
    packet[0] = 0xF8;  // mono: the controller plays it out of tune
    EXPECT_FALSE(is_headset_out_packet(ByteSpan(packet.data(), packet.size())));
}

TEST(HeadsetOutput, SplitsAPacketLikeTheConsole) {
    HeadsetOutPacket packet{};
    for (std::size_t i = 0; i < packet.size(); ++i) {
        packet[i] = static_cast<std::uint8_t>(i);
    }
    const auto writes = split_headset_packet(packet);
    ASSERT_EQ(writes.first.size(), 123u);
    EXPECT_EQ(writes.first[0], 0x00);
    EXPECT_EQ(writes.first[1], 0x04);
    EXPECT_EQ(writes.first[2], 0x78);
    EXPECT_EQ(writes.first[3], 0);
    EXPECT_EQ(writes.first[122], 119);
    EXPECT_EQ(writes.second[0], 0x00);
    EXPECT_EQ(writes.second[1], 0x02);  // even: an odd value drives the actuators
    EXPECT_EQ(writes.second[2], 0x78);
    EXPECT_EQ(writes.second[3], 120);
    EXPECT_EQ(writes.second[122], 239);
}

TEST(MicAssembler, SkipsReportsWithoutAudio) {
    MicAssembler a;
    EXPECT_FALSE(a.feed(chunk(0x0F, 0x01)).has_value());
    EXPECT_FALSE(a.feed(chunk(0x00, 0x00, 0)).has_value());  // jack empty
    EXPECT_FALSE(a.feed(chunk(0x07, 0x03)).has_value());
    EXPECT_EQ(a.orphans(), 1u);
}
