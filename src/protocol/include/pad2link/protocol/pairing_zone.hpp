// Pairing zone of the controller's flash (0x1FA000), read-only decoding.
// Source: ndeadly/switch2_controller_research, memory_layout.md, checked against two dumps of a
// real controller (one after pairing with a PC, one after pairing with a Switch 2).
//
//   0x00         item count
//   0x08 + n*0x28  item n: host address (6 bytes, display order) at +0x00, link key at +0x12
//
// A console registers two items sharing one key: its public address, and the same address with
// the last byte decremented. ndeadly: 03/09 appends an item only below two items. Observed: pairing
// a Switch 2 after Pad2Link replaced the PC's item, so in practice one host at a time. Erased
// flash reads 0xFF.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "pad2link/protocol/bytes.hpp"
#include "pad2link/protocol/pairing.hpp"

namespace pad2link::protocol {

inline constexpr std::size_t kPairingItemsOffset = 0x08;
inline constexpr std::size_t kPairingItemSize = 0x28;
inline constexpr std::size_t kPairingKeyOffset = 0x12;
inline constexpr std::size_t kMaxPairingItems = 8;  // the controller keeps 2; parse a few more

struct PairingItem {
    BdAddr host{};
    Key128 key{};
};

struct PairedHost {
    BdAddr address{};                // the first (public) address of the host
    Key128 key{};
    std::uint8_t address_count = 0;  // 2 for a console (public + secondary), 1 for Pad2Link
};

struct PairingZone {
    std::size_t item_count = 0;  // items decoded (0 when the zone is erased)
    std::array<PairingItem, kMaxPairingItems> items{};
    // Items sharing a key are one host.
    std::size_t host_count = 0;
    std::array<PairedHost, kMaxPairingItems> hosts{};

    [[nodiscard]] bool knows(const BdAddr& address) const noexcept;
};

// nullopt if `zone` is too short for the items its count announces.
[[nodiscard]] std::optional<PairingZone> parse_pairing_zone(ByteSpan zone) noexcept;

}  // namespace pad2link::protocol
