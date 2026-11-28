// The fast link: Windows treats the controller as a device paired with it, with the key of the
// Nintendo pairing, and asks it for a 7.5 ms connection interval instead of 15 ms or more (the
// headset sound and the microphone need it over Bluetooth). Three entries under
// HKLM\SYSTEM\CurrentControlSet\Services\BTHPORT\Parameters, found on 25/11/2026:
//   Keys\<adapter>\<device>                 LTK (the pairing zone's key for this PC, as stored),
//                                           KeyLength 16, ERand 0, EDIV 0, Address, AddressType 0
//                                           (public), AuthReq 0x2D
//   Devices\<device>                        LERemoteConnParamsIntervalMin and Max 6 (7.5 ms),
//                                           Latency 0, LSTO 200 (2 s), and Pad2Link's mark: the
//                                           written key's fingerprint (key_fingerprint)
//   Devices\<device>\ServicesFor<adapter>   LEFlags 0x10030000 and AuthenticationRequirementsLE 3:
//                                           a paired device (without them Windows drops the key
//                                           when it starts)
// Addresses are 12 lowercase hexadecimal digits. Windows reads the entries when it starts. Writing
// and removing need an administrator: the Keys entry is SYSTEM's, reached through the backup and
// restore privileges. Reading whether they are there does not (Devices is readable).
//
// Once Windows has taken the entries, it keeps the pairing in memory until it restarts and writes
// its entries back when the controller connects (without Pad2Link's mark): removing them alone does
// not hold. The removal therefore first asks Windows to forget the pairing, as Settings' "Remove
// device" does, which takes effect at once.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "pad2link/protocol/pairing.hpp"

namespace pad2link::session_win {

struct FastLink {
    std::uint64_t adapter = 0;  // this PC's Bluetooth adapter
    std::uint64_t device = 0;   // the controller
    protocol::Key128 key{};     // the controller's pairing key for this PC
};

// The preferences and the paired flags are there (the key itself cannot be read without SYSTEM).
[[nodiscard]] bool fast_link_written(std::uint64_t adapter, std::uint64_t device);
// Pad2Link's mark on the entries, when Pad2Link wrote them: the fingerprint of the key written.
[[nodiscard]] std::optional<std::uint32_t> fast_link_mark(std::uint64_t device);
// 32 bits (FNV-1a) of the key, never 0 or 1: enough to see the key changed, not to recover it.
[[nodiscard]] std::uint32_t key_fingerprint(const protocol::Key128& key);

enum class Removal {
    Failed,         // `error` says why
    Removed,        // at once: Windows forgot the pairing, or had not taken it yet
    RestartNeeded,  // the entries are gone, but Windows kept its pairing until it restarts
};

// Administrator only. False with `error` on failure.
bool write_fast_link(const FastLink& link, std::string& error);
Removal remove_fast_link(std::uint64_t adapter, std::uint64_t device, std::string& error);
// Every fast link Pad2Link wrote (its mark), whatever the controller and the adapter: for the
// uninstaller. Returns how many devices were cleaned, or -1 with `error`; `restart_needed` when
// Windows kept one of the pairings until it restarts.
int remove_all_fast_links(std::string& error, bool& restart_needed);

// The request the daemon leaves for the elevated helper (pad2link-fastlink), "key=value" lines.
[[nodiscard]] std::string encode_fast_link(const FastLink& link);
[[nodiscard]] std::optional<FastLink> decode_fast_link(std::string_view text);

}  // namespace pad2link::session_win
