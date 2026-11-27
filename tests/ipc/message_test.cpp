#include <gtest/gtest.h>

#include "pad2link/ipc/message.hpp"

using namespace pad2link::ipc;

TEST(IpcMessage, RoundTripWithEscapes) {
    const Message message = {{"command", "status"}, {"text", "two\nlines \\ and\r"}, {"empty", ""}};
    Decoder decoder;
    decoder.feed(encode(message));
    const auto decoded = decoder.next();
    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ(*decoded, message);
    EXPECT_FALSE(decoder.next().has_value());
}

TEST(IpcMessage, ReassemblesMessagesFromPieces) {
    const auto bytes = encode({{"command", "settings"}}) + encode({{"ok", "1"}, {"battery", "70"}});
    Decoder decoder;
    for (const char c : bytes) {  // one byte at a time, as a pipe may deliver them
        decoder.feed(std::string_view(&c, 1));
    }
    const auto first = decoder.next();
    const auto second = decoder.next();
    ASSERT_TRUE(first && second);
    EXPECT_EQ(get(*first, "command"), "settings");
    EXPECT_EQ(get(*second, "battery"), "70");
    EXPECT_FALSE(get(*second, "missing").has_value());
    EXPECT_EQ(decoder.buffered(), 0U);
}

TEST(IpcMessage, PipeNamePerSession) { EXPECT_EQ(pipe_name(2), "\\\\.\\pipe\\Pad2Link.2"); }
