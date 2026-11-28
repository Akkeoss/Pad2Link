#include <gtest/gtest.h>

#include <string>

#include "pad2link/session_win/fast_link.hpp"

using namespace pad2link::session_win;

namespace {

FastLink sample() {
    FastLink link;
    link.adapter = 0x0011223344FFull;
    link.device = 0xAABBCCDDEE01ull;
    for (std::size_t i = 0; i < link.key.size(); ++i) {
        link.key[i] = static_cast<std::uint8_t>(0xF0 - i);
    }
    return link;
}

}  // namespace

TEST(FastLink, RequestRoundTrip) {
    const auto text = encode_fast_link(sample());
    EXPECT_EQ(text, "adapter=0011223344ff\ndevice=aabbccddee01\nkey=f0efeeedecebeae9e8e7e6e5e4e3e2e1\n");
    const auto decoded = decode_fast_link(text);
    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ(decoded->adapter, sample().adapter);
    EXPECT_EQ(decoded->device, sample().device);
    EXPECT_EQ(decoded->key, sample().key);
}

TEST(FastLink, WindowsLineEndingsAreAccepted) {
    std::string text = encode_fast_link(sample());
    for (std::size_t at = text.find('\n'); at != std::string::npos; at = text.find('\n', at + 2)) {
        text.insert(at, "\r");
    }
    EXPECT_TRUE(decode_fast_link(text).has_value());
}

TEST(FastLink, MalformedRequestsAreRefused) {
    EXPECT_FALSE(decode_fast_link("").has_value());
    EXPECT_FALSE(decode_fast_link("adapter=0011223344ff\ndevice=aabbccddee01\n").has_value());  // no key
    EXPECT_FALSE(decode_fast_link("adapter=0011223344ff\ndevice=aabbccddee01\nkey=f0ef\n").has_value());  // short key
    EXPECT_FALSE(decode_fast_link("adapter=11223344ff\ndevice=aabbccddee01\nkey=f0efeeedecebeae9e8e7e6e5e4e3e2e1\n")
                     .has_value());  // short address
    EXPECT_FALSE(decode_fast_link("adapter=0011223344fg\ndevice=aabbccddee01\nkey=f0efeeedecebeae9e8e7e6e5e4e3e2e1\n")
                     .has_value());  // not hexadecimal
    EXPECT_FALSE(decode_fast_link("adapter=0011223344ff\ndevice=aabbccddee01\nkey=f0efeeedecebeae9e8e7e6e5e4e3e2zz\n")
                     .has_value());
}

TEST(FastLink, KeyFingerprintChangesWithTheKeyAndAvoidsTheReservedValues) {
    auto key = sample().key;
    const auto a = key_fingerprint(key);
    key[15] ^= 1;
    EXPECT_NE(key_fingerprint(key), a);
    EXPECT_GT(a, 1u);
}
