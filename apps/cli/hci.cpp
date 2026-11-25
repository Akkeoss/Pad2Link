// pad2link-cli hci --probe: READ-ONLY probe of the HCI pass-through of the Windows Bluetooth
// stack (IOCTL_BTH_HCI_VENDOR_COMMAND). Research for the Bluetooth microphone: the connection
// interval Windows gives (15 ms) is too long; the standard HCI command LE Connection Update
// could shorten it, if this IOCTL forwards standard opcodes. This probe only sends standard
// read commands (whitelist below) and changes nothing on the adapter or the links.
//
// Needs an elevated prompt (SE_LOAD_DRIVER_NAME privilege, documented for this IOCTL).
#include "hci.hpp"
#include "cli_util.hpp"

#include <windows.h>
// clang-format off
#include <bluetoothapis.h>
// clang-format on

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "pad2link/ble_win/ble_transport.hpp"

namespace pad2link::cli {

namespace {

// bthioctl.h (WDK, not in the SDK): CTL_CODE(FILE_DEVICE_BLUETOOTH 0x41, 0x14, METHOD_BUFFERED,
// FILE_ANY_ACCESS).
constexpr DWORD kIoctlBthHciVendorCommand = 0x00410050;

// BTH_VENDOR_SPECIFIC_COMMAND: ManufacturerId (ULONG) @0, LmpVersion @4, MatchAnySinglePattern
// @5, HciHeader { OpCode (USHORT) @6, TotalParameterLength @8 }, Data @9 if the header is
// packed, @10 if BTH_COMMAND_HEADER is padded to 4 bytes. The probe finds out which.
constexpr std::size_t kOpcodeOffset = 6;
constexpr std::size_t kLengthOffset = 8;

// Read-only commands, the only ones this probe sends.
constexpr std::uint16_t kReadLocalVersion = 0x1001;        // no parameter
constexpr std::uint16_t kReadLocalExtFeatures = 0x1004;    // page number
constexpr std::uint16_t kReadRssi = 0x1405;                // connection handle
// Microsoft-defined HCI extension (HCI_VS_MSFT), opcode chosen by the vendor: 0xFD30 on
// MediaTek MT79xx (Linux btmtk). Only subcommand 0x00, Read_Supported_Features, is sent.
constexpr std::uint16_t kMsftMediaTek = 0xFD30;

bool is_read_only(std::uint16_t opcode, const std::vector<std::uint8_t>& params) {
    return opcode == kReadLocalVersion || opcode == kReadLocalExtFeatures || opcode == kReadRssi ||
           (opcode == kMsftMediaTek && params.size() == 1 && params[0] == 0x00);
}

bool enable_load_driver_privilege(std::string& error) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
        error = "OpenProcessToken failed";
        return false;
    }
    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    bool ok = LookupPrivilegeValueW(nullptr, SE_LOAD_DRIVER_NAME, &privileges.Privileges[0].Luid) &&
              AdjustTokenPrivileges(token, FALSE, &privileges, sizeof(privileges), nullptr, nullptr) &&
              GetLastError() == ERROR_SUCCESS;  // ERROR_NOT_ALL_ASSIGNED: not elevated
    CloseHandle(token);
    if (!ok) {
        error = "cannot enable SE_LOAD_DRIVER_NAME: run this from an elevated (administrator) prompt";
    }
    return ok;
}

struct HciResult {
    bool sent = false;
    DWORD error = 0;
    std::vector<std::uint8_t> output;  // BTH_VENDOR_EVENT_INFO as returned
};

// One IOCTL; cancelled after 2 s if the stack never matches an event to it. The input is
// exactly `data_offset` + parameters long: extra bytes would be read as event patterns.
HciResult send_hci(HANDLE radio, std::uint16_t manufacturer, std::uint16_t opcode, std::size_t data_offset,
                   const std::vector<std::uint8_t>& params) {
    HciResult result;
    if (!is_read_only(opcode, params) || (data_offset != 9 && data_offset != 10)) {
        result.error = ERROR_ACCESS_DENIED;  // never reached: callers use the whitelist
        return result;
    }
    std::vector<std::uint8_t> input(data_offset + params.size(), 0);
    input[0] = static_cast<std::uint8_t>(manufacturer & 0xFF);
    input[1] = static_cast<std::uint8_t>(manufacturer >> 8);
    input[kOpcodeOffset] = static_cast<std::uint8_t>(opcode & 0xFF);
    input[kOpcodeOffset + 1] = static_cast<std::uint8_t>(opcode >> 8);
    input[kLengthOffset] = static_cast<std::uint8_t>(params.size());
    std::copy(params.begin(), params.end(), input.begin() + static_cast<std::ptrdiff_t>(data_offset));
    std::vector<std::uint8_t> output(1024, 0);
    std::atomic<bool> done{false};
    DWORD returned = 0;
    BOOL ok = FALSE;
    DWORD error = 0;
    std::thread worker([&] {
        ok = DeviceIoControl(radio, kIoctlBthHciVendorCommand, input.data(), static_cast<DWORD>(input.size()),
                             output.data(), static_cast<DWORD>(output.size()), &returned, nullptr);
        error = ok ? 0 : GetLastError();
        done = true;
    });
    const HANDLE thread = worker.native_handle();
    for (int i = 0; i < 40 && !done; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (!done) {
        CancelSynchronousIo(thread);
    }
    worker.join();
    result.sent = true;
    result.error = done && ok ? 0 : (error != 0 ? error : ERROR_TIMEOUT);
    output.resize(ok ? std::min<std::size_t>(returned, output.size()) : 0);
    result.output = std::move(output);
    return result;
}

// MSFT Read_Supported_Features with every byte after the header zero: valid whatever the layout,
// so only the buffer sizes vary. Returns the error code (0 = accepted).
DWORD try_sizes(HANDLE radio, std::uint16_t manufacturer, std::size_t input_size, std::size_t output_size,
                std::vector<std::uint8_t>& output) {
    std::vector<std::uint8_t> input(input_size, 0);
    input[0] = static_cast<std::uint8_t>(manufacturer & 0xFF);
    input[1] = static_cast<std::uint8_t>(manufacturer >> 8);
    input[kOpcodeOffset] = static_cast<std::uint8_t>(kMsftMediaTek & 0xFF);
    input[kOpcodeOffset + 1] = static_cast<std::uint8_t>(kMsftMediaTek >> 8);
    input[kLengthOffset] = 1;  // subcommand 0x00 (Read_Supported_Features), at 9 or 10
    output.assign(output_size, 0);
    std::atomic<bool> done{false};
    DWORD returned = 0, error = 0;
    std::thread worker([&] {
        const BOOL ok = DeviceIoControl(radio, kIoctlBthHciVendorCommand, input.data(), static_cast<DWORD>(input.size()),
                                        output.data(), static_cast<DWORD>(output.size()), &returned, nullptr);
        error = ok ? 0 : GetLastError();
        done = true;
    });
    for (int i = 0; i < 40 && !done; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (!done) {
        CancelSynchronousIo(worker.native_handle());
    }
    worker.join();
    if (!done) {
        return ERROR_TIMEOUT;
    }
    output.resize(error == 0 ? std::min<std::size_t>(returned, output.size()) : 0);
    return error;
}

void print_result(const char* what, const HciResult& r) {
    std::printf("%-28s ", what);
    if (r.error != 0) {
        std::printf("error %lu%s\n", r.error,
                    r.error == ERROR_TIMEOUT ? " (no event matched within 2 s)"
                    : r.error == ERROR_PRIVILEGE_NOT_HELD ? " (privilege not held)"
                    : r.error == ERROR_INVALID_PARAMETER ? " (invalid parameter: opcode refused?)"
                                                          : "");
        return;
    }
    std::printf("%zu byte(s):", r.output.size());
    for (const auto b : r.output) {
        std::printf(" %02x", b);
    }
    std::printf("\n");
}

}  // namespace

int cmd_hci(int argc, char** argv) {
    const std::string_view mode = argc >= 3 ? std::string_view(argv[2]) : std::string_view();
    if (mode != "--probe" && mode != "--sizes") {
        std::fprintf(stderr, "Usage: pad2link-cli hci --probe|--sizes   (read-only, elevated prompt)\n");
        return 2;
    }
    std::string error;
    if (!enable_load_driver_privilege(error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    BLUETOOTH_FIND_RADIO_PARAMS find{sizeof(find)};
    HANDLE radio = nullptr;
    const HBLUETOOTH_RADIO_FIND finder = BluetoothFindFirstRadio(&find, &radio);
    if (!finder) {
        std::fprintf(stderr, "error: no Bluetooth radio (%lu)\n", GetLastError());
        return 1;
    }
    BluetoothFindRadioClose(finder);
    BLUETOOTH_RADIO_INFO info{};
    info.dwSize = sizeof(info);
    if (BluetoothGetRadioInfo(radio, &info) != ERROR_SUCCESS) {
        std::fprintf(stderr, "error: cannot read the radio information\n");
        CloseHandle(radio);
        return 1;
    }
    std::printf("Radio        %s, manufacturer 0x%04X, subversion 0x%04X\n", format_address(info.address.ullLong).c_str(),
                info.manufacturer, info.lmpSubversion);

    if (mode == "--sizes") {
        // Every input size from 9 to 16 against a few output sizes, with the vendor command.
        for (const std::size_t out_size : {std::size_t{16}, std::size_t{64}, std::size_t{264}, std::size_t{1024}}) {
            std::printf("output %4zu:", out_size);
            for (std::size_t in_size = 9; in_size <= 16; ++in_size) {
                std::vector<std::uint8_t> output;
                const DWORD e = try_sizes(radio, info.manufacturer, in_size, out_size, output);
                std::printf("  in %zu=%lu", in_size, e);
                if (e == 0) {
                    std::printf(" [");
                    for (const auto b : output) {
                        std::printf("%02x", b);
                    }
                    std::printf("]");
                }
            }
            std::printf("\n");
        }
        CloseHandle(radio);
        return 0;
    }

    // 1. Which input layout does the stack accept, and does it forward standard opcodes?
    //    Data at offset 9 (packed header) or 10 (header padded to 4 bytes); the MSFT command
    //    is a vendor opcode, Read_Local_Version a standard one.
    std::optional<std::size_t> layout;
    bool standard_ok = false;
    for (const std::size_t offset : {std::size_t{9}, std::size_t{10}}) {
        char label[48];
        std::snprintf(label, sizeof(label), "MSFT_Read_Features @%zu", offset);
        const auto msft = send_hci(radio, info.manufacturer, kMsftMediaTek, offset, {0x00});
        print_result(label, msft);
        std::snprintf(label, sizeof(label), "Read_Local_Version @%zu", offset);
        const auto version = send_hci(radio, info.manufacturer, kReadLocalVersion, offset, {});
        print_result(label, version);
        if ((msft.error == 0 || version.error == 0) && !layout) {
            layout = offset;
        }
        standard_ok = standard_ok || version.error == 0;
    }
    if (!standard_ok) {
        std::printf("%s\n", layout ? "The IOCTL works but refuses standard opcodes: no LE Connection Update this way."
                                   : "Neither layout accepted: see the errors above.");
        CloseHandle(radio);
        return 0;
    }

    // 2. Connection handles in use (Read RSSI answers for existing connections only).
    std::printf("Handles (data @%zu):\n", *layout);
    int found = 0, failures = 0;
    for (std::uint16_t handle = 0; handle < 0x0100 && failures < 3; ++handle) {
        const auto r = send_hci(radio, info.manufacturer, kReadRssi, *layout,
                                {static_cast<std::uint8_t>(handle & 0xFF), static_cast<std::uint8_t>(handle >> 8)});
        if (r.error != 0) {
            if (++failures == 1) {
                print_result("  Read_RSSI", r);
            }
            continue;  // three failures in a row: stop
        }
        failures = 0;
        // Command Complete: 0e len ncmd op_lo op_hi status handle_lo handle_hi rssi
        const auto& o = r.output;
        for (std::size_t i = 0; i + 8 < o.size(); ++i) {
            if (o[i] == 0x0E && o[i + 3] == (kReadRssi & 0xFF) && o[i + 4] == (kReadRssi >> 8)) {
                if (o[i + 5] == 0x00) {
                    std::printf("  handle 0x%04X: RSSI %d dBm\n", o[i + 6] | (o[i + 7] << 8),
                                static_cast<std::int8_t>(o[i + 8]));
                    ++found;
                }
                break;
            }
        }
    }
    std::printf("  %d connection(s) found\n", found);

    std::string links_error;
    std::printf("Windows LE links (for comparison):\n");
    for (const auto& link : ble_win::connected_le_links(links_error)) {
        std::printf("  %-28s %s %s\n", link.name.c_str(), format_address(link.address).c_str(),
                    link.interval_ms ? (std::to_string(*link.interval_ms) + " ms").c_str() : "");
    }
    CloseHandle(radio);
    return 0;
}

}  // namespace pad2link::cli
