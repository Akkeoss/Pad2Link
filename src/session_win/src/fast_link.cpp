#include "pad2link/session_win/fast_link.hpp"

// clang-format off
#include <windows.h>
// clang-format on

#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Foundation.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <utility>
#include <vector>

namespace pad2link::session_win {

namespace {

constexpr const wchar_t* kParameters = L"SYSTEM\\CurrentControlSet\\Services\\BTHPORT\\Parameters";
constexpr DWORD kIntervalUnits = 6;          // 7.5 ms, in 1.25 ms units
constexpr DWORD kSupervisionTimeout = 200;   // 2 s, in 10 ms units
constexpr DWORD kPairedFlags = 0x10030000;   // LEFlags of a paired device
constexpr DWORD kAuthRequirements = 3;       // AuthenticationRequirementsLE of a paired device
constexpr DWORD kAuthReq = 0x2D;             // AuthReq of the key (as Windows writes for LE devices)
constexpr const wchar_t* kMark = L"Pad2LinkFastLink";  // ours, for the uninstaller

std::wstring hex12(std::uint64_t address) {
    wchar_t text[16];
    std::swprintf(text, 16, L"%012llx", static_cast<unsigned long long>(address & 0xFFFFFFFFFFFFull));
    return text;
}

std::wstring devices_path(std::uint64_t device) { return std::wstring(kParameters) + L"\\Devices\\" + hex12(device); }
std::wstring services_path(std::uint64_t adapter, std::uint64_t device) {
    return devices_path(device) + L"\\ServicesFor" + hex12(adapter);
}
std::wstring keys_path(std::uint64_t adapter, std::uint64_t device) {
    return std::wstring(kParameters) + L"\\Keys\\" + hex12(adapter) + L"\\" + hex12(device);
}

std::optional<DWORD> read_dword(const std::wstring& path, const wchar_t* name) {
    DWORD value = 0, size = sizeof(value);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, path.c_str(), name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS) {
        return std::nullopt;
    }
    return value;
}

std::string failure(const char* what, LONG code) {
    char text[160];
    std::snprintf(text, sizeof(text), "%s (error %ld)", what, static_cast<long>(code));
    return text;
}

// The backup and restore privileges of an administrator's token, which reach SYSTEM's keys.
bool enable_privileges(std::string& error) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
        error = failure("cannot open the process token", static_cast<LONG>(GetLastError()));
        return false;
    }
    bool ok = true;
    for (const wchar_t* name : {SE_BACKUP_NAME, SE_RESTORE_NAME}) {
        TOKEN_PRIVILEGES privileges{};
        privileges.PrivilegeCount = 1;
        privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        if (!LookupPrivilegeValueW(nullptr, name, &privileges.Privileges[0].Luid) ||
            !AdjustTokenPrivileges(token, FALSE, &privileges, 0, nullptr, nullptr) ||
            GetLastError() == ERROR_NOT_ALL_ASSIGNED) {
            ok = false;
        }
    }
    CloseHandle(token);
    if (!ok) {
        error = "administrator rights needed (backup and restore privileges)";
    }
    return ok;
}

// Opens (or creates) a key whatever its ACL, with the backup and restore privileges enabled.
HKEY open_key(const std::wstring& path, std::string& error) {
    HKEY key = nullptr;
    const LONG code = RegCreateKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, nullptr, REG_OPTION_BACKUP_RESTORE,
                                      KEY_ALL_ACCESS | KEY_WOW64_64KEY, nullptr, &key, nullptr);
    if (code != ERROR_SUCCESS) {
        error = failure("cannot open the Bluetooth registry key", code);
        return nullptr;
    }
    return key;
}

// A key SYSTEM keeps to itself answers "access denied", a missing one "not found".
bool exists(const std::wstring& path) {
    HKEY key = nullptr;
    const LONG code = RegOpenKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &key);
    if (code == ERROR_SUCCESS) {
        RegCloseKey(key);
    }
    return code != ERROR_FILE_NOT_FOUND;
}

bool set_dword(HKEY key, const wchar_t* name, DWORD value) {
    return RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value)) == ERROR_SUCCESS;
}

bool set_qword(HKEY key, const wchar_t* name, std::uint64_t value) {
    return RegSetValueExW(key, name, 0, REG_QWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value)) == ERROR_SUCCESS;
}

}  // namespace

std::optional<std::uint32_t> fast_link_mark(std::uint64_t device) { return read_dword(devices_path(device), kMark); }

std::uint32_t key_fingerprint(const protocol::Key128& key) {
    std::uint32_t hash = 2166136261u;
    for (const auto byte : key) {
        hash = (hash ^ byte) * 16777619u;
    }
    return hash < 2 ? hash + 2 : hash;  // 0 and 1 stay free (no mark, the first marks)
}

bool fast_link_written(std::uint64_t adapter, std::uint64_t device) {
    return read_dword(devices_path(device), L"LERemoteConnParamsIntervalMax") == kIntervalUnits &&
           read_dword(services_path(adapter, device), L"LEFlags") == kPairedFlags;
}

bool write_fast_link(const FastLink& link, std::string& error) {
    if (!enable_privileges(error)) {
        return false;
    }
    bool ok = true;
    if (HKEY keys = open_key(keys_path(link.adapter, link.device), error)) {
        ok = RegSetValueExW(keys, L"LTK", 0, REG_BINARY, link.key.data(), static_cast<DWORD>(link.key.size())) ==
                 ERROR_SUCCESS &&
             set_dword(keys, L"KeyLength", 16) && set_qword(keys, L"ERand", 0) && set_dword(keys, L"EDIV", 0) &&
             set_qword(keys, L"Address", link.device) && set_dword(keys, L"AddressType", 0) &&
             set_dword(keys, L"AuthReq", kAuthReq);
        RegCloseKey(keys);
    } else {
        return false;
    }
    if (HKEY devices = open_key(devices_path(link.device), error)) {
        ok = set_dword(devices, L"LERemoteConnParamsIntervalMin", kIntervalUnits) &&
             set_dword(devices, L"LERemoteConnParamsIntervalMax", kIntervalUnits) &&
             set_dword(devices, L"LERemoteConnParamsLatency", 0) &&
             set_dword(devices, L"LERemoteConnParamsLSTO", kSupervisionTimeout) &&
             set_dword(devices, kMark, key_fingerprint(link.key)) && ok;
        RegCloseKey(devices);
    } else {
        return false;
    }
    if (HKEY services = open_key(services_path(link.adapter, link.device), error)) {
        ok = set_dword(services, L"LEFlags", kPairedFlags) &&
             set_dword(services, L"AuthenticationRequirementsLE", kAuthRequirements) && ok;
        RegCloseKey(services);
    } else {
        return false;
    }
    if (!ok) {
        error = "a value of the Bluetooth registry could not be written";
    }
    return ok;
}

namespace {

enum class Unpairing { NotPaired, Unpaired, Failed };

// Windows' own pairing with the device undone, as Settings' "Remove device" does.
Unpairing unpair(std::uint64_t device) {
    using winrt::Windows::Devices::Bluetooth::BluetoothLEDevice;
    using winrt::Windows::Devices::Enumeration::DeviceUnpairingResultStatus;
    using winrt::Windows::Foundation::AsyncStatus;
    try {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (const winrt::hresult_error&) {
            // Already initialised on this thread: fine.
        }
        const auto found = BluetoothLEDevice::FromBluetoothAddressAsync(device & 0xFFFFFFFFFFFFull);
        if (found.wait_for(std::chrono::seconds(10)) != AsyncStatus::Completed) {
            return Unpairing::Failed;
        }
        const auto le = found.GetResults();
        if (!le || !le.DeviceInformation().Pairing().IsPaired()) {
            return Unpairing::NotPaired;
        }
        const auto unpairing = le.DeviceInformation().Pairing().UnpairAsync();
        if (unpairing.wait_for(std::chrono::seconds(15)) != AsyncStatus::Completed) {
            return Unpairing::Failed;
        }
        const auto status = unpairing.GetResults().Status();
        return status == DeviceUnpairingResultStatus::Unpaired || status == DeviceUnpairingResultStatus::AlreadyUnpaired
                   ? Unpairing::Unpaired
                   : Unpairing::Failed;
    } catch (const winrt::hresult_error&) {
        return Unpairing::Failed;
    }
}

}  // namespace

Removal remove_fast_link(std::uint64_t adapter, std::uint64_t device, std::string& error) {
    if (!enable_privileges(error)) {
        return Removal::Failed;
    }
    // Windows first (it would write its entries back), then what is left of the entries.
    const Unpairing unpairing = unpair(device);
    // The key: its values, then the key itself if Windows lets it go. Only what exists is opened
    // (opening with the privileges creates a missing key).
    if (exists(keys_path(adapter, device))) {
        if (HKEY keys = open_key(keys_path(adapter, device), error)) {
            for (const wchar_t* name : {L"LTK", L"KeyLength", L"ERand", L"EDIV", L"Address", L"AddressType", L"AuthReq"}) {
                RegDeleteValueW(keys, name);
            }
            RegCloseKey(keys);
        }
        if (HKEY parent = open_key(std::wstring(kParameters) + L"\\Keys\\" + hex12(adapter), error)) {
            RegDeleteKeyExW(parent, hex12(device).c_str(), KEY_WOW64_64KEY, 0);
            RegCloseKey(parent);
        }
    }
    if (!exists(devices_path(device))) {
        error.clear();
        return unpairing == Unpairing::Failed ? Removal::RestartNeeded : Removal::Removed;
    }
    if (HKEY devices = open_key(devices_path(device), error)) {
        for (const wchar_t* name : {L"LERemoteConnParamsIntervalMin", L"LERemoteConnParamsIntervalMax",
                                    L"LERemoteConnParamsLatency", L"LERemoteConnParamsLSTO", kMark}) {
            RegDeleteValueW(devices, name);
        }
        RegCloseKey(devices);
    }
    // The flags of a device that is not paired with Windows.
    if (exists(services_path(adapter, device))) {
        if (HKEY services = open_key(services_path(adapter, device), error)) {
            set_dword(services, L"LEFlags", 0);
            set_dword(services, L"AuthenticationRequirementsLE", 0);
            RegCloseKey(services);
        }
    }
    if (fast_link_written(adapter, device)) {
        error = "the entries are still there";
        return Removal::Failed;
    }
    error.clear();
    return unpairing == Unpairing::Failed ? Removal::RestartNeeded : Removal::Removed;
}

int remove_all_fast_links(std::string& error, bool& restart_needed) {
    restart_needed = false;
    HKEY devices = nullptr;
    const std::wstring path = std::wstring(kParameters) + L"\\Devices";
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &devices) != ERROR_SUCCESS) {
        return 0;  // no Bluetooth device ever seen
    }
    // The marked devices and, under each, the adapters it has entries for (ServicesFor<adapter>).
    std::vector<std::pair<std::uint64_t, std::uint64_t>> targets;
    wchar_t name[64];
    for (DWORD i = 0;; ++i) {
        DWORD length = 64;
        if (RegEnumKeyExW(devices, i, name, &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
            break;
        }
        const std::wstring device_name = name;
        if (device_name.size() != 12 || !read_dword(path + L"\\" + device_name, kMark)) {
            continue;
        }
        const std::uint64_t device = std::wcstoull(device_name.c_str(), nullptr, 16);
        HKEY entry = nullptr;
        if (RegOpenKeyExW(devices, device_name.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &entry) != ERROR_SUCCESS) {
            continue;
        }
        for (DWORD j = 0;; ++j) {
            wchar_t sub[64];
            DWORD sub_length = 64;
            if (RegEnumKeyExW(entry, j, sub, &sub_length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
                break;
            }
            const std::wstring sub_name = sub;
            constexpr std::wstring_view kPrefix = L"ServicesFor";
            if (sub_name.size() == kPrefix.size() + 12 && sub_name.compare(0, kPrefix.size(), kPrefix) == 0) {
                targets.emplace_back(std::wcstoull(sub_name.c_str() + kPrefix.size(), nullptr, 16), device);
            }
        }
        RegCloseKey(entry);
    }
    RegCloseKey(devices);
    int cleaned = 0;
    for (const auto& [adapter, device] : targets) {
        const Removal removal = remove_fast_link(adapter, device, error);
        if (removal == Removal::Failed) {
            return -1;
        }
        restart_needed = restart_needed || removal == Removal::RestartNeeded;
        ++cleaned;
    }
    return cleaned;
}

std::string encode_fast_link(const FastLink& link) {
    char text[128];
    std::snprintf(text, sizeof(text), "adapter=%012llx\ndevice=%012llx\nkey=", static_cast<unsigned long long>(link.adapter),
                  static_cast<unsigned long long>(link.device));
    std::string out = text;
    for (const auto byte : link.key) {
        char hex[3];
        std::snprintf(hex, sizeof(hex), "%02x", byte);
        out += hex;
    }
    return out + "\n";
}

std::optional<FastLink> decode_fast_link(std::string_view text) {
    FastLink link;
    bool adapter = false, device = false, key = false;
    while (!text.empty()) {
        const auto end = text.find('\n');
        std::string line(text.substr(0, end));
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string name = line.substr(0, eq), value = line.substr(eq + 1);
        if (name == "adapter" || name == "device") {
            char* stop = nullptr;
            const auto number = std::strtoull(value.c_str(), &stop, 16);
            if (value.size() != 12 || *stop != '\0') {
                return std::nullopt;
            }
            (name == "adapter" ? link.adapter : link.device) = number;
            (name == "adapter" ? adapter : device) = true;
        } else if (name == "key") {
            if (value.size() != 2 * link.key.size()) {
                return std::nullopt;
            }
            for (std::size_t i = 0; i < link.key.size(); ++i) {
                char* stop = nullptr;
                const std::string pair = value.substr(2 * i, 2);
                link.key[i] = static_cast<std::uint8_t>(std::strtoul(pair.c_str(), &stop, 16));
                if (*stop != '\0') {
                    return std::nullopt;
                }
            }
            key = true;
        }
    }
    return adapter && device && key ? std::optional(link) : std::nullopt;
}

}  // namespace pad2link::session_win
