// The daemon's settings, in %APPDATA%\Pad2Link\settings.toml. Missing or unreadable values keep
// their defaults.
#pragma once

#include <array>
#include <filesystem>
#include <string>

namespace pad2link::daemon {

struct Settings {
    // Windows' default audio devices follow the headset plugged into the controller's jack.
    bool auto_audio_switch = true;
    // Keep the controller's headphone output on while a headset is plugged (sounds start at once,
    // some battery). On while being tried; the default is to be decided after measuring the
    // battery (PLAN step 8).
    bool keep_headset_ready = true;
    // The user's own default audio devices, to come back to when the headset is unplugged: render
    // then capture, for the console, multimedia and communications roles (endpoint IDs).
    std::array<std::wstring, 6> previous_audio_devices{};
    // The window's and the icon's language: "auto" (Windows' display language), "fr" or "en".
    std::string language = "auto";
};

[[nodiscard]] bool valid_language(const std::string& language);

[[nodiscard]] std::filesystem::path settings_file();
[[nodiscard]] Settings load_settings(const std::filesystem::path& file);
bool save_settings(const std::filesystem::path& file, const Settings& settings);

}  // namespace pad2link::daemon
