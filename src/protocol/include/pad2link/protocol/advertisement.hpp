// Bluetooth LE advertisements of Switch 2 controllers (manufacturer specific data, company ID
// 0x0553). Source: ndeadly/switch2_controller_research, bluetooth_interface.md.
//
// Offsets below are in the manufacturer data WITHOUT the 2-byte company ID, which is how
// Windows (BluetoothLEManufacturerData::Data) hands it over:
//   0x00-0x02  01 00 03
//   0x03-0x04  vendor ID, little-endian (057E)
//   0x05-0x06  product ID, little-endian (2069 for the Pro Controller)
//   0x07       00
//   0x08       01
//   0x09       00, or 81 for the "wake console" advertisement
//   0x0A-0x0F  host Bluetooth address, reversed; all zero in a discovery advertisement
//   0x10       0F
#pragma once

#include <cstdint>
#include <optional>

#include "pad2link/protocol/bytes.hpp"
#include "pad2link/protocol/pairing.hpp"

namespace pad2link::protocol {

inline constexpr std::size_t kAdvertisementMinSize = 0x11;

struct ControllerAdvertisement {
    std::uint16_t vendor_id = 0;
    std::uint16_t product_id = 0;
    bool wake = false;
    // Host the controller wants to reconnect to (most significant byte first), or nullopt in a
    // discovery advertisement (SYNC button, or a controller that knows no host).
    std::optional<BdAddr> host;

    [[nodiscard]] bool is_switch2_pro() const noexcept {
        return vendor_id == kNintendoVendorId && product_id == kSwitch2ProProductId;
    }
};

// Parses the manufacturer data of company 0x0553. Returns nullopt if it is too short or does
// not carry a Nintendo vendor ID.
[[nodiscard]] std::optional<ControllerAdvertisement> parse_advertisement(ByteSpan manufacturer_data) noexcept;

// 48-bit address as an integer (Windows' representation), most significant byte first.
[[nodiscard]] constexpr std::uint64_t to_u64(const BdAddr& address) noexcept {
    std::uint64_t value = 0;
    for (const auto byte : address) {
        value = (value << 8) | byte;
    }
    return value;
}

[[nodiscard]] constexpr BdAddr from_u64(std::uint64_t value) noexcept {
    BdAddr address{};
    for (std::size_t i = 0; i < address.size(); ++i) {
        address[address.size() - 1 - i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
    return address;
}

}  // namespace pad2link::protocol
