// Small formatting helpers shared by the CLI commands.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

namespace pad2link::cli {

// 48-bit Bluetooth address as "AA:BB:CC:DD:EE:FF".
inline std::string format_address(std::uint64_t address) {
    char text[18];
    std::snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X", static_cast<unsigned>((address >> 40) & 0xFF),
                  static_cast<unsigned>((address >> 32) & 0xFF), static_cast<unsigned>((address >> 24) & 0xFF),
                  static_cast<unsigned>((address >> 16) & 0xFF), static_cast<unsigned>((address >> 8) & 0xFF),
                  static_cast<unsigned>(address & 0xFF));
    return text;
}

}  // namespace pad2link::cli
