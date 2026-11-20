// Samples from ndeadly/switch2_controller_research, bluetooth_interface.md, with the company
// ID (53 05) removed as Windows does.
#include <gtest/gtest.h>

#include "pad2link/protocol/advertisement.hpp"
#include "test_util.hpp"

using namespace pad2link::protocol;
using pad2link::test::to_bytes;

TEST(Advertisement, DiscoveryHasNoHost) {
    const auto data = to_bytes("01 00 03 7e 05 69 20 00 01 00 00 00 00 00 00 00 0f 00 00 00 00 00 00 00");
    const auto ad = parse_advertisement(data);
    ASSERT_TRUE(ad.has_value());
    EXPECT_TRUE(ad->is_switch2_pro());
    EXPECT_FALSE(ad->wake);
    EXPECT_FALSE(ad->host.has_value());
}

TEST(Advertisement, ReconnectionCarriesTheHostAddressReversed) {
    const auto data = to_bytes("01 00 03 7e 05 69 20 00 01 00 5f 11 85 eb f1 48 0f 00 00 00 00 00 00 00");
    const auto ad = parse_advertisement(data);
    ASSERT_TRUE(ad.has_value());
    ASSERT_TRUE(ad->host.has_value());
    EXPECT_EQ(*ad->host, (BdAddr{0x48, 0xF1, 0xEB, 0x85, 0x11, 0x5F}));
    EXPECT_EQ(to_u64(*ad->host), 0x48F1EB85115Full);
    EXPECT_FALSE(ad->wake);
}

TEST(Advertisement, WakeFlag) {
    const auto data = to_bytes("01 00 03 7e 05 69 20 00 01 81 5f 11 85 eb f1 48 0f 00 00 00 00 00 00 00");
    const auto ad = parse_advertisement(data);
    ASSERT_TRUE(ad.has_value());
    EXPECT_TRUE(ad->wake);
}

TEST(Advertisement, RejectsShortOrForeignData) {
    EXPECT_FALSE(parse_advertisement(to_bytes("01 00 03 7e 05 69 20")).has_value());
    EXPECT_FALSE(parse_advertisement(to_bytes("01 00 03 34 12 69 20 00 01 00 00 00 00 00 00 00 0f")).has_value());
}

TEST(Advertisement, AddressConversionsRoundTrip) {
    const BdAddr address{0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
    EXPECT_EQ(to_u64(address), 0xAABBCCDDEEFFull);
    EXPECT_EQ(from_u64(0xAABBCCDDEEFFull), address);
}
