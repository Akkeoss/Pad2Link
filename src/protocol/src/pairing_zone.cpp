#include "pad2link/protocol/pairing_zone.hpp"

#include <algorithm>

namespace pad2link::protocol {

bool PairingZone::knows(const BdAddr& address) const noexcept {
    for (std::size_t i = 0; i < item_count; ++i) {
        if (items[i].host == address) {
            return true;
        }
    }
    return false;
}

std::optional<PairingZone> parse_pairing_zone(ByteSpan zone) noexcept {
    PairingZone out;
    if (zone.empty() || zone[0] == 0xFF || zone[0] == 0x00) {
        return out;  // erased or empty
    }
    const std::size_t count = std::min<std::size_t>(zone[0], kMaxPairingItems);
    if (zone.size() < kPairingItemsOffset + count * kPairingItemSize) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t base = kPairingItemsOffset + i * kPairingItemSize;
        auto& item = out.items[i];
        std::copy_n(zone.begin() + static_cast<std::ptrdiff_t>(base), item.host.size(), item.host.begin());
        std::copy_n(zone.begin() + static_cast<std::ptrdiff_t>(base + kPairingKeyOffset), item.key.size(),
                    item.key.begin());
        // A console's secondary address shares its public address's key: same host.
        const auto same_key = std::find_if(out.hosts.begin(), out.hosts.begin() + static_cast<std::ptrdiff_t>(out.host_count),
                                           [&item](const PairedHost& host) { return host.key == item.key; });
        if (same_key != out.hosts.begin() + static_cast<std::ptrdiff_t>(out.host_count)) {
            ++same_key->address_count;
        } else {
            out.hosts[out.host_count++] = PairedHost{item.host, item.key, 1};
        }
    }
    out.item_count = count;
    return out;
}

}  // namespace pad2link::protocol
