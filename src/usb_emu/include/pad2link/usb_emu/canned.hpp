// Answers of the real controller to commands, captured over USB (fixtures, firmware 1.1.5).
// Used by the fake source, and by the bridge for USB-only commands and as a fallback when the
// Bluetooth controller does not answer.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "pad2link/protocol/bytes.hpp"

namespace pad2link::usb_emu {

// The captured answer to `command` (same command, subcommand and, for 02/01 flash reads, same
// address), with the request's transport byte echoed. nullopt if it was not captured.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> canned_response(protocol::ByteSpan command);

// A short acknowledgement shaped like the real ones: header with status 0xF8, four zero bytes.
[[nodiscard]] std::vector<std::uint8_t> generic_ack(protocol::ByteSpan command);

}  // namespace pad2link::usb_emu
