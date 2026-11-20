#pragma once

#include <cstdint>
#include <vector>

#include "pad2link/protocol/command.hpp"

namespace pad2link::test {

using Bytes = std::vector<std::uint8_t>;

inline Bytes to_bytes(const protocol::CommandBuffer& command) {
    const auto view = command.view();
    return {view.begin(), view.end()};
}

}  // namespace pad2link::test
