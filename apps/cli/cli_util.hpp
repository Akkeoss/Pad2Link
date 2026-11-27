// Small formatting helpers shared by the CLI commands.
#pragma once

#include <cstdint>
#include <cstdio>
#include <algorithm>
#include <string>

#include "pad2link/protocol/calibration.hpp"
#include "pad2link/protocol/commands.hpp"

namespace pad2link::cli {

// One hexadecimal digit, or -1.
inline int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// 48-bit Bluetooth address as "AA:BB:CC:DD:EE:FF".
inline std::string format_address(std::uint64_t address) {
    char text[18];
    std::snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X", static_cast<unsigned>((address >> 40) & 0xFF),
                  static_cast<unsigned>((address >> 32) & 0xFF), static_cast<unsigned>((address >> 24) & 0xFF),
                  static_cast<unsigned>((address >> 16) & 0xFF), static_cast<unsigned>((address >> 8) & 0xFF),
                  static_cast<unsigned>(address & 0xFF));
    return text;
}

// Display helpers for controller identity.
inline std::string version_text(const protocol::Version& v) {
    char text[16];
    std::snprintf(text, sizeof(text), "%u.%u.%u", v.major, v.minor, v.micro);
    return text;
}

inline std::string masked_serial(const protocol::SerialNumber& serial, bool show) {
    std::string text(serial.data());
    if (!show && text.size() > 4) {
        std::fill(text.begin(), text.end() - 4, '*');
    }
    return text;
}

inline const char* controller_type_name(std::uint8_t type) {
    switch (static_cast<protocol::ControllerType>(type)) {
        case protocol::ControllerType::JoyConLeft: return "Joy-Con (L)";
        case protocol::ControllerType::JoyConRight: return "Joy-Con (R)";
        case protocol::ControllerType::Pro: return "Pro Controller";
        case protocol::ControllerType::GameCube: return "GameCube controller";
    }
    return "unknown type";
}

}  // namespace pad2link::cli
