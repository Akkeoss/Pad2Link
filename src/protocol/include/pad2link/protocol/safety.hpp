// Safety policy for commands coming from a USB host (Steam, SDL, games) that Pad2Link
// forwards to a Bluetooth controller. Anything that could brick the controller or wipe
// its pairing data is blocked; everything else is forwarded (and logged by the caller).
#pragma once

#include <cstdint>

#include "pad2link/protocol/bytes.hpp"

namespace pad2link::protocol {

enum class CommandVerdict : std::uint8_t {
    Allow,
    Block,
};

struct SafetyDecision {
    CommandVerdict verdict = CommandVerdict::Block;
    const char* reason = "";

    [[nodiscard]] bool allowed() const noexcept { return verdict == CommandVerdict::Allow; }
};

[[nodiscard]] SafetyDecision check_host_command(ByteSpan command) noexcept;

}  // namespace pad2link::protocol
