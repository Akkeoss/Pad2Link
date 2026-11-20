#include "pad2link/protocol/pairing.hpp"

#include <algorithm>

namespace pad2link::protocol {

namespace {

template <typename Array>
Array reversed(const Array& in) noexcept {
    Array out = in;
    std::reverse(out.begin(), out.end());
    return out;
}

}  // namespace

Key128 derive_ltk(const Key128& a1, const Key128& b1) noexcept {
    Key128 ltk{};
    for (std::size_t i = 0; i < ltk.size(); ++i) {
        ltk[i] = static_cast<std::uint8_t>(a1[i] ^ b1[i]);
    }
    return ltk;
}

Key128 compute_confirmation(const Key128& ltk, const Key128& a2) noexcept {
    return aes128_encrypt_block(reversed(ltk), reversed(a2));
}

CommandBuffer make_pair_exchange_addresses(const BdAddr& host1, const BdAddr& host2) noexcept {
    std::array<std::uint8_t, 2 + 6 + 6> payload{};
    payload[0] = 0x00;
    payload[1] = 0x02;
    const BdAddr r1 = reversed(host1);
    const BdAddr r2 = reversed(host2);
    std::copy(r1.begin(), r1.end(), payload.begin() + 2);
    std::copy(r2.begin(), r2.end(), payload.begin() + 8);
    return make_command(cmd::kPairing, sub::kPairExchangeAddresses, Transport::Bluetooth, payload);
}

namespace {

CommandBuffer make_pair_key_command(std::uint8_t subcommand, const Key128& key) noexcept {
    std::array<std::uint8_t, 1 + 16> payload{};
    std::copy(key.begin(), key.end(), payload.begin() + 1);
    return make_command(cmd::kPairing, subcommand, Transport::Bluetooth, payload);
}

}  // namespace

CommandBuffer make_pair_exchange_keys(const Key128& a1) noexcept {
    return make_pair_key_command(sub::kPairExchangeKeys, a1);
}

CommandBuffer make_pair_confirm_ltk(const Key128& a2) noexcept {
    return make_pair_key_command(sub::kPairConfirmLtk, a2);
}

CommandBuffer make_pair_finalize() noexcept {
    const std::array<std::uint8_t, 1> payload = {0x00};
    return make_command(cmd::kPairing, sub::kPairFinalize, Transport::Bluetooth, payload);
}

}  // namespace pad2link::protocol
