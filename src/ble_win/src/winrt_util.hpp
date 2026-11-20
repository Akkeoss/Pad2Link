// Small helpers shared by the C++/WinRT sources of the Bluetooth back end.
#pragma once

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace pad2link::ble_win {

// One multi-threaded apartment for the process; tolerates an apartment set up by the caller.
inline void ensure_apartment() {
    static const bool initialised = [] {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (const winrt::hresult_error&) {
            // Already initialised (possibly single-threaded): blocking .get() is then the
            // caller's responsibility; the CLI and the daemon use MTA threads.
        }
        return true;
    }();
    (void)initialised;
}

// "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx" -> GUID (the format of protocol::gatt UUIDs).
inline winrt::guid parse_uuid(std::string_view text) {
    const auto hex = [](char c) -> std::uint32_t {
        return static_cast<std::uint32_t>(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
    };
    std::vector<std::uint32_t> digits;
    for (const char c : text) {
        if (c != '-') {
            digits.push_back(hex(c));
        }
    }
    const auto take = [&](std::size_t first, std::size_t count) {
        std::uint32_t value = 0;
        for (std::size_t i = first; i < first + count; ++i) {
            value = (value << 4) | digits[i];
        }
        return value;
    };
    winrt::guid guid{};
    if (digits.size() != 32) {
        return guid;
    }
    guid.Data1 = take(0, 8);
    guid.Data2 = static_cast<std::uint16_t>(take(8, 4));
    guid.Data3 = static_cast<std::uint16_t>(take(12, 4));
    for (std::size_t i = 0; i < 8; ++i) {
        guid.Data4[i] = static_cast<std::uint8_t>(take(16 + 2 * i, 2));
    }
    return guid;
}

inline std::vector<std::uint8_t> to_bytes(const winrt::Windows::Storage::Streams::IBuffer& buffer) {
    std::vector<std::uint8_t> bytes(buffer.Length());
    if (!bytes.empty()) {
        winrt::Windows::Storage::Streams::DataReader::FromBuffer(buffer).ReadBytes(bytes);
    }
    return bytes;
}

inline winrt::Windows::Storage::Streams::IBuffer to_buffer(const std::uint8_t* data, std::size_t size) {
    winrt::Windows::Storage::Streams::DataWriter writer;
    writer.WriteBytes(winrt::array_view<const std::uint8_t>(data, data + size));
    return writer.DetachBuffer();
}

// "<what>: <WinRT message> (0x8007....)", UTF-8.
inline std::string describe(const char* what, const winrt::hresult_error& e) {
    char code[16];
    std::snprintf(code, sizeof(code), "0x%08X", static_cast<std::uint32_t>(e.code().value));
    return std::string(what) + ": " + winrt::to_string(e.message()) + " (" + code + ")";
}

}  // namespace pad2link::ble_win
