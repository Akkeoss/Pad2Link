// Finds the controller's two USB interfaces with the Configuration Manager:
//   - HID interfaces whose path contains vid_057e&pid_2069 (interface 0),
//   - their composite parent, then its MI_01 child (WinUSB). Its device interface GUID is
//     read from the registry (DeviceInterfaceGUID(s), set by WinUSB from the MS OS
//     descriptors), as libusb does, instead of hard-coding it.
#include <windows.h>

#include <cfgmgr32.h>
#include <hidsdi.h>
#include <objbase.h>

#include <cwchar>
#include <cwctype>
#include <optional>
#include <string>
#include <vector>

#include "pad2link/usb_win/usb_transport.hpp"

// DEVPKEY_Device_InstanceId, defined here rather than through initguid.h + devpkey.h so that
// no other translation unit gets duplicate GUID definitions.
static const DEVPROPKEY kDevicePropInstanceId = {
    {0x78c34fc8, 0x104a, 0x4aca, {0x9e, 0xa4, 0x52, 0x4d, 0x52, 0x99, 0x6e, 0x57}}, 256};

namespace pad2link::usb_win {

namespace {

constexpr const wchar_t* kVidPid = L"vid_057e&pid_2069";

std::wstring lowercase(std::wstring text) {
    for (auto& c : text) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    return text;
}

std::vector<std::wstring> split_multi_sz(const wchar_t* list) {
    std::vector<std::wstring> out;
    for (const wchar_t* p = list; p != nullptr && *p != L'\0'; p += std::wcslen(p) + 1) {
        out.emplace_back(p);
    }
    return out;
}

// Present device interfaces of `guid`, optionally restricted to one device instance.
std::vector<std::wstring> interface_paths(GUID guid, const std::wstring* instance) {
    DEVINSTID_W filter = instance != nullptr ? const_cast<wchar_t*>(instance->c_str()) : nullptr;
    for (int attempt = 0; attempt < 5; ++attempt) {
        ULONG length = 0;
        if (CM_Get_Device_Interface_List_SizeW(&length, &guid, filter, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) !=
            CR_SUCCESS) {
            return {};
        }
        std::vector<wchar_t> buffer(length + 1, L'\0');
        const CONFIGRET result = CM_Get_Device_Interface_ListW(&guid, filter, buffer.data(), length,
                                                               CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
        if (result == CR_BUFFER_SMALL) {
            continue;  // an interface appeared in between
        }
        if (result != CR_SUCCESS) {
            return {};
        }
        return split_multi_sz(buffer.data());
    }
    return {};
}

std::optional<std::wstring> device_id(DEVINST node) {
    ULONG length = 0;
    if (CM_Get_Device_ID_Size(&length, node, 0) != CR_SUCCESS) {
        return std::nullopt;
    }
    std::wstring id(length + 1, L'\0');
    if (CM_Get_Device_IDW(node, id.data(), length + 1, 0) != CR_SUCCESS) {
        return std::nullopt;
    }
    id.resize(std::wcslen(id.c_str()));
    return id;
}

std::optional<DEVINST> interface_node(const std::wstring& path) {
    wchar_t id[MAX_DEVICE_ID_LEN] = {};
    ULONG size = sizeof(id);
    DEVPROPTYPE type = 0;
    if (CM_Get_Device_Interface_PropertyW(path.c_str(), &kDevicePropInstanceId, &type, reinterpret_cast<PBYTE>(id),
                                          &size, 0) != CR_SUCCESS) {
        return std::nullopt;
    }
    DEVINST node = 0;
    if (CM_Locate_DevNodeW(&node, id, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) {
        return std::nullopt;
    }
    return node;
}

std::optional<GUID> winusb_interface_guid(DEVINST node) {
    HKEY key = nullptr;
    if (CM_Open_DevNode_Key(node, KEY_READ, 0, RegDisposition_OpenExisting, &key, CM_REGISTRY_HARDWARE) !=
        CR_SUCCESS) {
        return std::nullopt;
    }
    wchar_t value[512] = {};
    DWORD type = 0;
    DWORD size = sizeof(value) - sizeof(wchar_t);
    std::optional<GUID> result;
    LSTATUS status = RegQueryValueExW(key, L"DeviceInterfaceGUIDs", nullptr, &type, reinterpret_cast<LPBYTE>(value),
                                      &size);
    if (status != ERROR_SUCCESS || type != REG_MULTI_SZ) {
        size = sizeof(value) - sizeof(wchar_t);
        status = RegQueryValueExW(key, L"DeviceInterfaceGUID", nullptr, &type, reinterpret_cast<LPBYTE>(value), &size);
        if (status != ERROR_SUCCESS || type != REG_SZ) {
            value[0] = L'\0';
        }
    }
    RegCloseKey(key);
    GUID guid{};
    if (value[0] != L'\0' && CLSIDFromString(value, &guid) == NOERROR) {
        result = guid;
    }
    return result;
}

// WinUSB interface path of the composite device's MI_01 child, or empty.
std::wstring find_winusb_path(DEVINST composite) {
    DEVINST child = 0;
    if (CM_Get_Child(&child, composite, 0) != CR_SUCCESS) {
        return {};
    }
    do {
        const auto id = device_id(child);
        if (id && lowercase(*id).find(L"&mi_01") != std::wstring::npos) {
            if (const auto guid = winusb_interface_guid(child)) {
                const auto paths = interface_paths(*guid, &*id);
                if (!paths.empty()) {
                    return paths.front();
                }
            }
        }
    } while (CM_Get_Sibling(&child, child, 0) == CR_SUCCESS);
    return {};
}

}  // namespace

std::vector<UsbControllerPaths> enumerate_controllers() {
    GUID hid_guid{};
    HidD_GetHidGuid(&hid_guid);

    std::vector<UsbControllerPaths> controllers;
    for (const auto& path : interface_paths(hid_guid, nullptr)) {
        if (lowercase(path).find(kVidPid) == std::wstring::npos) {
            continue;
        }
        // HID collection -> USB interface MI_00 -> composite device.
        const auto hid_node = interface_node(path);
        DEVINST usb_interface = 0;
        DEVINST composite = 0;
        if (!hid_node || CM_Get_Parent(&usb_interface, *hid_node, 0) != CR_SUCCESS ||
            CM_Get_Parent(&composite, usb_interface, 0) != CR_SUCCESS) {
            continue;
        }
        const auto interface_id = device_id(usb_interface);
        const auto composite_id = device_id(composite);
        if (!interface_id || !composite_id || lowercase(*interface_id).rfind(L"usb\\", 0) != 0) {
            continue;  // not a USB device (e.g. a Bluetooth HID)
        }
        bool known = false;
        for (const auto& c : controllers) {
            known = known || c.device_instance == *composite_id;
        }
        if (known) {
            continue;  // several HID collections on the same interface
        }
        controllers.push_back({*composite_id, path, find_winusb_path(composite)});
    }
    return controllers;
}

}  // namespace pad2link::usb_win
