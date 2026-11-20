// Hot-plug notifications for controllers plugged over USB (CM_Register_Notification on the HID
// device interface class, filtered on 057E:2069). No Windows header leaks from this file.
#pragma once

#include <functional>
#include <memory>
#include <string>

namespace pad2link::usb_win {

enum class DeviceEvent {
    Arrived,
    Removed,
};

// Called on a system thread pool thread: keep it short (post to your own thread). `hid_path`
// is the HID interface path, as in UsbControllerPaths::hid_path. On arrival, the WinUSB
// interface may appear a few milliseconds later: enumerate_controllers() may need a retry.
using DeviceCallback = std::function<void(DeviceEvent event, const std::wstring& hid_path)>;

class DeviceWatcher {
public:
    DeviceWatcher() = default;
    DeviceWatcher(const DeviceWatcher&) = delete;
    DeviceWatcher& operator=(const DeviceWatcher&) = delete;
    virtual ~DeviceWatcher() = default;  // unregisters; no callback runs after destruction
};

// Returns nullptr and fills `error` if the notification cannot be registered.
[[nodiscard]] std::unique_ptr<DeviceWatcher> watch_controllers(DeviceCallback callback, std::string& error);

}  // namespace pad2link::usb_win
