#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "pad2link/protocol/command.hpp"

namespace pad2link::test {

using Bytes = std::vector<std::uint8_t>;

inline Bytes to_bytes(const protocol::CommandBuffer& command) {
    const auto view = command.view();
    return {view.begin(), view.end()};
}

// "01 0a ff" -> {0x01, 0x0A, 0xFF}. Spaces are ignored.
inline Bytes to_bytes(std::string_view hex) {
    const auto digit = [](char c) {
        return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10;
    };
    Bytes out;
    int high = -1;
    for (const char c : hex) {
        if (c == ' ') {
            continue;
        }
        if (high < 0) {
            high = digit(c);
        } else {
            out.push_back(static_cast<std::uint8_t>(high * 16 + digit(c)));
            high = -1;
        }
    }
    return out;
}

}  // namespace pad2link::test
