// Nintendo's custom Bluetooth pairing (command 0x15). The controller rejects standard
// SMP pairing; instead the host stores its address and a long-term key in the controller
// so that it reconnects (and wakes) when a button is pressed.
//
//   1. 15/01 exchange addresses  (host addresses, reversed)
//   2. 15/04 exchange keys       (host A1 -> controller B1, fixed)
//   3. 15/02 confirm LTK         (host A2 -> controller B2)
//   4. 15/03 finalize            (controller commits the entry to flash)
//
// LTK = A1 XOR B1, B2 = AES-128-ECB(key = reversed LTK, data = reversed A2).
#pragma once

#include <array>
#include <cstdint>

#include "pad2link/protocol/aes128.hpp"
#include "pad2link/protocol/command.hpp"

namespace pad2link::protocol {

using Key128 = Block128;

// Bluetooth device address, most significant byte first (as displayed "AA:BB:CC:DD:EE:FF").
using BdAddr = std::array<std::uint8_t, 6>;

inline constexpr Key128 kControllerKeyB1 = {0x5C, 0xF6, 0xEE, 0x79, 0x2C, 0xDF, 0x05, 0xE1,
                                            0xBA, 0x2B, 0x63, 0x25, 0xC4, 0x1A, 0x5F, 0x10};

[[nodiscard]] Key128 derive_ltk(const Key128& a1, const Key128& b1 = kControllerKeyB1) noexcept;
[[nodiscard]] Key128 compute_confirmation(const Key128& ltk, const Key128& a2) noexcept;

// 15/01: `15 91 01 01 00 0e 00 00 | 00 02 | host1 (reversed) | host2 (reversed)`.
[[nodiscard]] CommandBuffer make_pair_exchange_addresses(const BdAddr& host1, const BdAddr& host2) noexcept;

// 15/03: `15 91 01 03 00 01 00 00 | 00`.
[[nodiscard]] CommandBuffer make_pair_finalize() noexcept;

// 15/04: `15 91 01 04 00 11 00 00 | 00 | A1` (host key half; the controller answers with B1).
// 15/02: `15 91 01 02 00 11 00 00 | 00 | A2` (challenge; the controller answers with B2).
// Payload framing (a leading 00, then 16 bytes) as sent by switch2-native-bridge, which pairs a
// real controller with Windows; byte order of A1/A2 as in ndeadly's console capture.
[[nodiscard]] CommandBuffer make_pair_exchange_keys(const Key128& a1) noexcept;
[[nodiscard]] CommandBuffer make_pair_confirm_ltk(const Key128& a2) noexcept;

}  // namespace pad2link::protocol
