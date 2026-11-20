#include <windows.h>

#include <cfgmgr32.h>
#include <hidsdi.h>

#include <cwctype>
#include <memory>
#include <string>
#include <utility>

#include "pad2link/usb_win/device_watcher.hpp"
#include "win_error.hpp"

namespace pad2link::usb_win {

namespace {

bool is_controller_path(const wchar_t* path) {
    std::wstring lower(path);
    for (auto& c : lower) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    return lower.find(L"vid_057e&pid_2069") != std::wstring::npos;
}

class CmDeviceWatcher final : public DeviceWatcher {
public:
    explicit CmDeviceWatcher(DeviceCallback callback) : callback_(std::move(callback)) {}

    ~CmDeviceWatcher() override {
        // Waits for callbacks in flight to return; none runs afterwards.
        if (notification_ != nullptr) {
            CM_Unregister_Notification(notification_);
        }
    }

    CmDeviceWatcher(const CmDeviceWatcher&) = delete;
    CmDeviceWatcher& operator=(const CmDeviceWatcher&) = delete;

    bool register_notification(std::string& error) {
        CM_NOTIFY_FILTER filter{};
        filter.cbSize = sizeof(filter);
        filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
        HidD_GetHidGuid(&filter.u.DeviceInterface.ClassGuid);
        const CONFIGRET result = CM_Register_Notification(&filter, this, &CmDeviceWatcher::on_notify, &notification_);
        if (result != CR_SUCCESS) {
            error = win_error("CM_Register_Notification failed", CM_MapCrToWin32Err(result, ERROR_GEN_FAILURE));
            notification_ = nullptr;
            return false;
        }
        return true;
    }

private:
    static DWORD CALLBACK on_notify(HCMNOTIFICATION, PVOID context, CM_NOTIFY_ACTION action,
                                    PCM_NOTIFY_EVENT_DATA data, DWORD) {
        auto* self = static_cast<CmDeviceWatcher*>(context);
        if (data == nullptr || data->FilterType != CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE) {
            return ERROR_SUCCESS;
        }
        const wchar_t* path = data->u.DeviceInterface.SymbolicLink;
        if (!is_controller_path(path)) {
            return ERROR_SUCCESS;
        }
        if (action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL) {
            self->callback_(DeviceEvent::Arrived, path);
        } else if (action == CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL) {
            self->callback_(DeviceEvent::Removed, path);
        }
        return ERROR_SUCCESS;
    }

    DeviceCallback callback_;
    HCMNOTIFICATION notification_ = nullptr;
};

}  // namespace

std::unique_ptr<DeviceWatcher> watch_controllers(DeviceCallback callback, std::string& error) {
    auto watcher = std::make_unique<CmDeviceWatcher>(std::move(callback));
    if (!watcher->register_notification(error)) {
        return nullptr;
    }
    return watcher;
}

}  // namespace pad2link::usb_win
