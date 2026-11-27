#include "pad2link/session_win/usb_presence.hpp"

// clang-format off
#include <windows.h>
#include <cfgmgr32.h>
// clang-format on

#include <string>
#include <string_view>
#include <vector>

namespace pad2link::session_win {

namespace {

constexpr std::wstring_view kController = L"USB\\VID_057E&PID_2069\\";  // the composite device, not its &MI_ functions

bool starts_with(std::wstring_view text, std::wstring_view prefix) {
    return text.size() >= prefix.size() && _wcsnicmp(text.data(), prefix.data(), prefix.size()) == 0;
}

std::wstring device_id(DEVINST instance) {
    wchar_t id[MAX_DEVICE_ID_LEN] = {};
    return CM_Get_Device_IDW(instance, id, MAX_DEVICE_ID_LEN, 0) == CR_SUCCESS ? std::wstring(id) : std::wstring{};
}

// Walks up from a USB device to the first node that is not a USB device: its host controller.
bool under_hardware_controller(DEVINST instance) {
    DEVINST node = instance;
    for (int depth = 0; depth < 16; ++depth) {
        DEVINST parent = 0;
        if (CM_Get_Parent(&parent, node, 0) != CR_SUCCESS) {
            return false;
        }
        const auto id = device_id(parent);
        if (!starts_with(id, L"USB\\")) {
            return !starts_with(id, L"ROOT\\");  // usbip-win2's host controller is root-enumerated
        }
        node = parent;
    }
    return false;
}

}  // namespace

std::wstring physical_controller_instance() {
    ULONG size = 0;
    if (CM_Get_Device_ID_List_SizeW(&size, L"USB", CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT) !=
            CR_SUCCESS ||
        size == 0) {
        return {};
    }
    std::vector<wchar_t> list(size);
    if (CM_Get_Device_ID_ListW(L"USB", list.data(), size, CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT) !=
        CR_SUCCESS) {
        return {};
    }
    for (const wchar_t* id = list.data(); *id != L'\0'; id += wcslen(id) + 1) {
        if (!starts_with(id, kController)) {
            continue;
        }
        DEVINST instance = 0;
        if (CM_Locate_DevNodeW(&instance, const_cast<DEVINSTID_W>(id), CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS &&
            under_hardware_controller(instance)) {
            return id;
        }
    }
    return {};
}

}  // namespace pad2link::session_win
