// Windows default audio devices that follow the controller's jack: the controller's headphones
// (and microphone) while a headset is plugged into it, the user's own devices otherwise.
//
// Windows has no public API to change the default device: this uses the undocumented
// IPolicyConfig COM interface (stable since Windows 7, the one SoundSwitch and EarTrumpet use),
// for the three roles (console, multimedia, communications). The controller's endpoints are
// found by their adapter name ("Switch 2 Pro Controller", the USB product string, shared by the
// real controller over USB and the virtual one over Bluetooth), which survives the user
// renaming them.
//
// Windows itself puts a device back as the default when it reappears if it was the last one
// chosen: right after connecting, the controller can already be the default. The devices to come
// back to are therefore the last defaults seen that were not the controller, remembered across
// runs by the caller. Call from a thread with COM initialised.
#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace pad2link::audio_win {

struct ControllerEndpoints {
    std::wstring headphones;  // render endpoint ID, empty if absent
    std::wstring microphone;  // capture endpoint ID, empty if absent
};

// The controller's active audio endpoints, if Windows shows them yet.
[[nodiscard]] ControllerEndpoints find_controller_endpoints();

// Lowers the endpoint's Windows volume to `ceiling` (0..1) when it is above it, never raises it.
// Returns the volume it had, nullopt when the endpoint has no volume control.
std::optional<float> cap_volume(const std::wstring& endpoint, float ceiling);

// Makes Windows reopen its stream to the default output: another active output for a moment,
// then the default again. Windows keeps one stream per output and mixes every application in it;
// a stream opened while the controller would not play over USB stays mute until then.
bool reopen_default_output();

class DefaultAudioSwitch {
public:
    // Render then capture, for the console, multimedia and communications roles.
    using Devices = std::array<std::wstring, 6>;

    // The user's own defaults from a previous run.
    void set_remembered(const Devices& devices) { remembered_ = devices; }
    [[nodiscard]] const Devices& remembered() const noexcept { return remembered_; }

    // Remembers the current defaults that are not the controller's as the user's choice.
    void observe(const ControllerEndpoints& controller);

    // The controller's headphones (and its microphone when `with_microphone`) become the
    // defaults. False if the headphones are not visible to Windows yet.
    bool switch_to_controller(const ControllerEndpoints& controller, bool with_microphone, std::string& error);

    // The roles on the controller go back to the remembered devices (all of them if the
    // controller is gone: Windows has fallen back on some device, not necessarily the user's).
    // Returns true if a default changed.
    bool leave_controller(const ControllerEndpoints& controller);

    [[nodiscard]] bool switched() const noexcept { return switched_; }
    // The endpoints switched to: the controller's change between the virtual one (Bluetooth) and
    // the real one (USB cable).
    [[nodiscard]] const ControllerEndpoints& target() const noexcept { return target_; }

private:
    Devices remembered_{};
    ControllerEndpoints target_;
    bool switched_ = false;
};

// Calls `on_change` (on a COM thread: post to your own) whenever an audio device appears,
// disappears or changes state, or a default device changes, so that the defaults can be put
// right within milliseconds (Windows makes the controller the default by itself when it
// reappears).
class AudioDeviceWatcher {
public:
    explicit AudioDeviceWatcher(std::function<void()> on_change);
    ~AudioDeviceWatcher();
    AudioDeviceWatcher(const AudioDeviceWatcher&) = delete;
    AudioDeviceWatcher& operator=(const AudioDeviceWatcher&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pad2link::audio_win
