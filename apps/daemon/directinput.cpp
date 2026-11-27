#include "directinput.hpp"

#include <windows.h>

#include <string>

#include "pad2link/protocol/ids.hpp"

namespace pad2link::daemon {

bool fix_directinput_name() {
    constexpr const wchar_t* kKey =
        L"System\\CurrentControlSet\\Control\\MediaProperties\\PrivateProperties\\Joystick\\OEM\\VID_057E&PID_2069";
    const std::string name_utf8 = protocol::kControllerDisplayName;  // ASCII
    const std::wstring name(name_utf8.begin(), name_utf8.end());

    wchar_t current[256] = {};
    DWORD size = sizeof(current);
    if (RegGetValueW(HKEY_CURRENT_USER, kKey, L"OEMName", RRF_RT_REG_SZ, nullptr, current, &size) == ERROR_SUCCESS &&
        name == current) {
        return true;
    }
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    const auto status = RegSetValueExW(key, L"OEMName", 0, REG_SZ, reinterpret_cast<const BYTE*>(name.c_str()),
                                       static_cast<DWORD>((name.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

}  // namespace pad2link::daemon
