#include "pad2link/protocol/advertisement.hpp"

namespace pad2link::protocol {

std::optional<ControllerAdvertisement> parse_advertisement(ByteSpan data) noexcept {
    if (data.size() < kAdvertisementMinSize) {
        return std::nullopt;
    }
    ControllerAdvertisement ad;
    ad.vendor_id = read_u16le(data, 0x03);
    ad.product_id = read_u16le(data, 0x05);
    if (ad.vendor_id != kNintendoVendorId) {
        return std::nullopt;
    }
    ad.wake = data[0x09] == 0x81;
    BdAddr host{};
    bool any = false;
    for (std::size_t i = 0; i < host.size(); ++i) {
        host[host.size() - 1 - i] = data[0x0A + i];  // stored reversed
        any = any || data[0x0A + i] != 0;
    }
    if (any) {
        ad.host = host;
    }
    return ad;
}

}  // namespace pad2link::protocol
