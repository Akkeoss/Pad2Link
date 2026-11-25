// Layout from two real dumps (PC pairing, then Switch 2 pairing); addresses and keys made up.
#include <gtest/gtest.h>

#include <vector>

#include "pad2link/protocol/pairing_zone.hpp"
#include "test_util.hpp"

using namespace pad2link::protocol;
using pad2link::test::to_bytes;

namespace {

std::vector<std::uint8_t> zone_with(std::uint8_t count, const std::vector<std::vector<std::uint8_t>>& items) {
    std::vector<std::uint8_t> zone(0x80, 0xFF);
    std::fill(zone.begin(), zone.begin() + 0x08 + static_cast<std::ptrdiff_t>(items.size() * 0x28), 0x00);
    zone[0] = count;
    for (std::size_t i = 0; i < items.size(); ++i) {
        std::copy(items[i].begin(), items[i].end(), zone.begin() + static_cast<std::ptrdiff_t>(0x08 + i * 0x28));
    }
    return zone;
}

// Host address at +0, key at +0x12.
std::vector<std::uint8_t> item(const char* address, const char* key) {
    std::vector<std::uint8_t> out(0x22, 0x00);
    const auto a = to_bytes(address);
    const auto k = to_bytes(key);
    std::copy(a.begin(), a.end(), out.begin());
    std::copy(k.begin(), k.end(), out.begin() + 0x12);
    return out;
}

constexpr const char* kKey = "00 11 22 33 44 55 66 77 88 99 aa bb cc dd ee ff";

}  // namespace

TEST(PairingZone, ErasedZoneHasNoHost) {
    const std::vector<std::uint8_t> erased(0x80, 0xFF);
    const auto zone = parse_pairing_zone(erased);
    ASSERT_TRUE(zone.has_value());
    EXPECT_EQ(zone->item_count, 0u);
    EXPECT_EQ(zone->host_count, 0u);
}

TEST(PairingZone, PadToLinkPairingIsOneHostWithOneAddress) {
    const auto bytes = zone_with(1, {item("aa bb cc dd ee 01", kKey)});
    const auto zone = parse_pairing_zone(bytes);
    ASSERT_TRUE(zone.has_value());
    EXPECT_EQ(zone->item_count, 1u);
    ASSERT_EQ(zone->host_count, 1u);
    EXPECT_EQ(zone->hosts[0].address, (BdAddr{0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01}));
    EXPECT_EQ(zone->hosts[0].address_count, 1u);
    EXPECT_TRUE(zone->knows(BdAddr{0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01}));
}

TEST(PairingZone, ConsoleIsOneHostWithTwoAddressesSharingTheKey) {
    const auto bytes = zone_with(2, {item("12 34 56 78 9a 21", kKey), item("12 34 56 78 9a 20", kKey)});
    const auto zone = parse_pairing_zone(bytes);
    ASSERT_TRUE(zone.has_value());
    EXPECT_EQ(zone->item_count, 2u);
    ASSERT_EQ(zone->host_count, 1u);
    EXPECT_EQ(zone->hosts[0].address, (BdAddr{0x12, 0x34, 0x56, 0x78, 0x9A, 0x21}));
    EXPECT_EQ(zone->hosts[0].address_count, 2u);
    EXPECT_FALSE(zone->knows(BdAddr{0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01}));
}

TEST(PairingZone, TwoDifferentKeysAreTwoHosts) {
    const auto bytes = zone_with(2, {item("aa bb cc dd ee 01", kKey),
                                     item("aa bb cc dd ee 02", "ff ee dd cc bb aa 99 88 77 66 55 44 33 22 11 00")});
    const auto zone = parse_pairing_zone(bytes);
    ASSERT_TRUE(zone.has_value());
    EXPECT_EQ(zone->host_count, 2u);
}

TEST(PairingZone, RejectsATruncatedZone) {
    std::vector<std::uint8_t> bytes = zone_with(2, {item("aa bb cc dd ee 01", kKey), item("aa bb cc dd ee 00", kKey)});
    bytes.resize(0x30);
    EXPECT_FALSE(parse_pairing_zone(bytes).has_value());
}
