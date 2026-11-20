#include "pad2link/protocol/aes128.hpp"

#include <cstddef>

namespace pad2link::protocol {

namespace {

constexpr std::uint8_t xtime(std::uint8_t x) noexcept {
    return static_cast<std::uint8_t>((x << 1) ^ ((x & 0x80) != 0 ? 0x1B : 0x00));
}

constexpr std::uint8_t gf_mul(std::uint8_t a, std::uint8_t b) noexcept {
    std::uint8_t product = 0;
    for (int i = 0; i < 8; ++i) {
        if ((b & 1) != 0) {
            product = static_cast<std::uint8_t>(product ^ a);
        }
        a = xtime(a);
        b = static_cast<std::uint8_t>(b >> 1);
    }
    return product;
}

constexpr std::uint8_t gf_inverse(std::uint8_t x) noexcept {
    if (x == 0) {
        return 0;
    }
    // x^254 == x^-1 in GF(2^8)
    std::uint8_t result = 1;
    std::uint8_t base = x;
    for (int e = 254; e != 0; e >>= 1) {
        if ((e & 1) != 0) {
            result = gf_mul(result, base);
        }
        base = gf_mul(base, base);
    }
    return result;
}

constexpr std::uint8_t rotl8(std::uint8_t x, int shift) noexcept {
    return static_cast<std::uint8_t>((x << shift) | (x >> (8 - shift)));
}

// S-box generated at compile time from its mathematical definition (no hand-typed table).
constexpr std::array<std::uint8_t, 256> kSbox = [] {
    std::array<std::uint8_t, 256> table{};
    for (std::size_t i = 0; i < table.size(); ++i) {
        const std::uint8_t b = gf_inverse(static_cast<std::uint8_t>(i));
        table[i] = static_cast<std::uint8_t>(b ^ rotl8(b, 1) ^ rotl8(b, 2) ^ rotl8(b, 3) ^ rotl8(b, 4) ^ 0x63);
    }
    return table;
}();

static_assert(kSbox[0x00] == 0x63 && kSbox[0x01] == 0x7C && kSbox[0x53] == 0xED && kSbox[0xFF] == 0x16);

constexpr std::size_t kRounds = 10;
using RoundKeys = std::array<std::uint8_t, 16 * (kRounds + 1)>;

RoundKeys expand_key(const Block128& key) noexcept {
    constexpr std::array<std::uint8_t, kRounds> rcon = {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1B, 0x36};
    RoundKeys rk{};
    for (std::size_t i = 0; i < 16; ++i) {
        rk[i] = key[i];
    }
    for (std::size_t word = 4; word < 4 * (kRounds + 1); ++word) {
        std::array<std::uint8_t, 4> temp = {rk[(word - 1) * 4], rk[(word - 1) * 4 + 1], rk[(word - 1) * 4 + 2],
                                            rk[(word - 1) * 4 + 3]};
        if (word % 4 == 0) {
            const std::uint8_t first = temp[0];
            temp[0] = static_cast<std::uint8_t>(kSbox[temp[1]] ^ rcon[word / 4 - 1]);
            temp[1] = kSbox[temp[2]];
            temp[2] = kSbox[temp[3]];
            temp[3] = kSbox[first];
        }
        for (std::size_t j = 0; j < 4; ++j) {
            rk[word * 4 + j] = static_cast<std::uint8_t>(rk[(word - 4) * 4 + j] ^ temp[j]);
        }
    }
    return rk;
}

void add_round_key(Block128& state, const RoundKeys& rk, std::size_t round) noexcept {
    for (std::size_t i = 0; i < 16; ++i) {
        state[i] = static_cast<std::uint8_t>(state[i] ^ rk[round * 16 + i]);
    }
}

void sub_bytes(Block128& state) noexcept {
    for (auto& b : state) {
        b = kSbox[b];
    }
}

// State is column-major: state[col * 4 + row].
void shift_rows(Block128& state) noexcept {
    const Block128 old = state;
    for (std::size_t row = 1; row < 4; ++row) {
        for (std::size_t col = 0; col < 4; ++col) {
            state[col * 4 + row] = old[((col + row) % 4) * 4 + row];
        }
    }
}

void mix_columns(Block128& state) noexcept {
    for (std::size_t col = 0; col < 4; ++col) {
        const std::uint8_t a0 = state[col * 4];
        const std::uint8_t a1 = state[col * 4 + 1];
        const std::uint8_t a2 = state[col * 4 + 2];
        const std::uint8_t a3 = state[col * 4 + 3];
        state[col * 4] = static_cast<std::uint8_t>(xtime(a0) ^ xtime(a1) ^ a1 ^ a2 ^ a3);
        state[col * 4 + 1] = static_cast<std::uint8_t>(a0 ^ xtime(a1) ^ xtime(a2) ^ a2 ^ a3);
        state[col * 4 + 2] = static_cast<std::uint8_t>(a0 ^ a1 ^ xtime(a2) ^ xtime(a3) ^ a3);
        state[col * 4 + 3] = static_cast<std::uint8_t>(xtime(a0) ^ a0 ^ a1 ^ a2 ^ xtime(a3));
    }
}

}  // namespace

Block128 aes128_encrypt_block(const Block128& key, const Block128& plaintext) noexcept {
    const RoundKeys rk = expand_key(key);
    Block128 state = plaintext;
    add_round_key(state, rk, 0);
    for (std::size_t round = 1; round < kRounds; ++round) {
        sub_bytes(state);
        shift_rows(state);
        mix_columns(state);
        add_round_key(state, rk, round);
    }
    sub_bytes(state);
    shift_rows(state);
    add_round_key(state, rk, kRounds);
    return state;
}

}  // namespace pad2link::protocol
