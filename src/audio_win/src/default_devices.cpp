#include "pad2link/audio_win/default_devices.hpp"

// clang-format off
#include <windows.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <propsys.h>
#include <wrl/client.h>
// clang-format on

#include <algorithm>
#include <cwctype>

namespace pad2link::audio_win {

namespace {

using Microsoft::WRL::ComPtr;

// Undocumented, stable since Windows 7 (SoundSwitch, EarTrumpet). Only SetDefaultEndpoint is
// used; the methods before it fix its place in the table.
MIDL_INTERFACE("f8679f50-850a-41cf-9c72-430f290290c8")
IPolicyConfig : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, BOOL, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, BOOL, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR device_id, ERole role) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, BOOL) = 0;
};

constexpr CLSID kPolicyConfigClient = {0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}};
// PKEY_DeviceInterface_FriendlyName: the adapter's name, not the endpoint's (user-editable) one.
constexpr PROPERTYKEY kAdapterName = {{0x026e516e, 0xb814, 0x414b, {0x83, 0xcd, 0x85, 0x6d, 0x6f, 0xef, 0x48, 0x22}}, 2};
constexpr const wchar_t* kControllerName = L"switch 2 pro controller";
constexpr std::array<ERole, 3> kAllRoles = {eConsole, eMultimedia, eCommunications};

std::wstring lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return s;
}

ComPtr<IMMDeviceEnumerator> enumerator() {
    ComPtr<IMMDeviceEnumerator> e;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&e));
    return e;
}

std::wstring device_id(IMMDevice& device) {
    LPWSTR id = nullptr;
    std::wstring out;
    if (SUCCEEDED(device.GetId(&id))) {
        out = id;
    }
    CoTaskMemFree(id);
    return out;
}

std::wstring find(IMMDeviceEnumerator& e, EDataFlow flow) {
    ComPtr<IMMDeviceCollection> devices;
    if (FAILED(e.EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &devices))) {
        return {};
    }
    UINT count = 0;
    devices->GetCount(&count);
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        ComPtr<IPropertyStore> properties;
        PROPVARIANT name;
        PropVariantInit(&name);
        std::wstring id;
        if (SUCCEEDED(devices->Item(i, &device)) && SUCCEEDED(device->OpenPropertyStore(STGM_READ, &properties)) &&
            SUCCEEDED(properties->GetValue(kAdapterName, &name)) && name.vt == VT_LPWSTR &&
            lower(name.pwszVal).find(kControllerName) != std::wstring::npos) {
            id = device_id(*device.Get());
        }
        PropVariantClear(&name);
        if (!id.empty()) {
            return id;
        }
    }
    return {};
}

std::wstring default_id(IMMDeviceEnumerator& e, EDataFlow flow, ERole role) {
    ComPtr<IMMDevice> device;
    return SUCCEEDED(e.GetDefaultAudioEndpoint(flow, role, &device)) ? device_id(*device.Get()) : std::wstring{};
}

bool set_default(const std::wstring& id, ERole role) {
    ComPtr<IPolicyConfig> policy;
    return !id.empty() && SUCCEEDED(CoCreateInstance(kPolicyConfigClient, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&policy))) &&
           SUCCEEDED(policy->SetDefaultEndpoint(id.c_str(), role));
}

}  // namespace

bool reopen_default_output() {
    const auto e = enumerator();
    if (!e) {
        return false;
    }
    const auto current = default_id(*e.Get(), eRender, eConsole);
    ComPtr<IMMDeviceCollection> devices;
    if (current.empty() || FAILED(e->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices))) {
        return false;
    }
    UINT count = 0;
    devices->GetCount(&count);
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        if (FAILED(devices->Item(i, &device))) {
            continue;
        }
        const auto other = device_id(*device.Get());
        if (other.empty() || other == current) {
            continue;
        }
        for (const auto role : kAllRoles) {
            set_default(other, role);
        }
        Sleep(300);
        bool ok = true;
        for (const auto role : kAllRoles) {
            ok = set_default(current, role) && ok;
        }
        return ok;
    }
    return false;
}

std::optional<float> cap_volume(const std::wstring& endpoint, float ceiling) {
    const auto e = enumerator();
    ComPtr<IMMDevice> device;
    ComPtr<IAudioEndpointVolume> volume;
    float level = 0;
    if (!e || endpoint.empty() || FAILED(e->GetDevice(endpoint.c_str(), &device)) ||
        FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                reinterpret_cast<void**>(volume.GetAddressOf()))) ||
        FAILED(volume->GetMasterVolumeLevelScalar(&level))) {
        return std::nullopt;
    }
    if (level > ceiling) {
        (void)volume->SetMasterVolumeLevelScalar(ceiling, nullptr);
    }
    return level;
}

ControllerEndpoints find_controller_endpoints() {
    const auto e = enumerator();
    if (!e) {
        return {};
    }
    return {find(*e.Get(), eRender), find(*e.Get(), eCapture)};
}

void DefaultAudioSwitch::observe(const ControllerEndpoints& controller) {
    const auto e = enumerator();
    if (!e) {
        return;
    }
    for (std::size_t r = 0; r < kAllRoles.size(); ++r) {
        const auto render = default_id(*e.Get(), eRender, kAllRoles[r]);
        if (!render.empty() && render != controller.headphones) {
            remembered_[r] = render;
        }
        const auto capture = default_id(*e.Get(), eCapture, kAllRoles[r]);
        if (!capture.empty() && capture != controller.microphone) {
            remembered_[kAllRoles.size() + r] = capture;
        }
    }
}

bool DefaultAudioSwitch::switch_to_controller(const ControllerEndpoints& controller, bool with_microphone,
                                              std::string& error) {
    if (controller.headphones.empty()) {
        error = "the controller's headphones are not visible to Windows yet";
        return false;
    }
    observe(controller);  // the user's devices, before they are replaced
    bool ok = true;
    for (const auto role : kAllRoles) {
        ok = set_default(controller.headphones, role) && ok;
        if (with_microphone && !controller.microphone.empty()) {
            ok = set_default(controller.microphone, role) && ok;
        }
    }
    if (!ok) {
        error = "Windows refused to change the default device (IPolicyConfig)";
    }
    target_ = controller;
    switched_ = true;
    return ok;
}

bool DefaultAudioSwitch::leave_controller(const ControllerEndpoints& controller) {
    switched_ = false;
    const auto e = enumerator();
    if (!e) {
        return false;
    }
    const bool gone = find(*e.Get(), eRender).empty();
    bool changed = false;
    for (std::size_t r = 0; r < kAllRoles.size(); ++r) {
        const auto role = kAllRoles[r];
        const auto& render = remembered_[r];
        const auto& capture = remembered_[kAllRoles.size() + r];
        const auto current_render = default_id(*e.Get(), eRender, role);
        if (!render.empty() && current_render != render &&
            (gone || (!controller.headphones.empty() && current_render == controller.headphones))) {
            changed = set_default(render, role) || changed;
        }
        const auto current_capture = default_id(*e.Get(), eCapture, role);
        if (!capture.empty() && current_capture != capture &&
            (gone || (!controller.microphone.empty() && current_capture == controller.microphone))) {
            changed = set_default(capture, role) || changed;
        }
    }
    return changed;
}

namespace {

class DeviceEvents final : public IMMNotificationClient {
public:
    explicit DeviceEvents(std::function<void()> on_change) : on_change_(std::move(on_change)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override {
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
            *object = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&references_)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto left = InterlockedDecrement(&references_);
        if (left == 0) {
            delete this;
        }
        return static_cast<ULONG>(left);
    }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return changed(); }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return changed(); }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return changed(); }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) override { return changed(); }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

private:
    HRESULT changed() {
        if (on_change_) {
            on_change_();
        }
        return S_OK;
    }

    LONG references_ = 1;
    std::function<void()> on_change_;
};

}  // namespace

struct AudioDeviceWatcher::Impl {
    ComPtr<IMMDeviceEnumerator> enumerator;
    DeviceEvents* events = nullptr;
};

AudioDeviceWatcher::AudioDeviceWatcher(std::function<void()> on_change) : impl_(std::make_unique<Impl>()) {
    impl_->enumerator = enumerator();
    if (!impl_->enumerator) {
        return;
    }
    impl_->events = new DeviceEvents(std::move(on_change));
    if (FAILED(impl_->enumerator->RegisterEndpointNotificationCallback(impl_->events))) {
        impl_->events->Release();
        impl_->events = nullptr;
    }
}

AudioDeviceWatcher::~AudioDeviceWatcher() {
    if (impl_->events) {
        impl_->enumerator->UnregisterEndpointNotificationCallback(impl_->events);
        impl_->events->Release();
    }
}

}  // namespace pad2link::audio_win
