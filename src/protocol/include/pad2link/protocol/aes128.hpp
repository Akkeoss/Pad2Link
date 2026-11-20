// Minimal AES-128 block encryption (FIPS-197), used only by the Nintendo pairing
// handshake. Not constant-time and not meant for confidentiality: the key material of
// this handshake is public (the controller key B1 is a fixed constant).
#pragma once

#include <array>
#include <cstdint>

namespace pad2link::protocol {

using Block128 = std::array<std::uint8_t, 16>;

[[nodiscard]] Block128 aes128_encrypt_block(const Block128& key, const Block128& plaintext) noexcept;

}  // namespace pad2link::protocol
