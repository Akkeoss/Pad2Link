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
    // some battery). On by default (the user's choice); a battery measurement could revisit it.
    bool keep_headset_ready = true;
    // The user's own default audio devices, to come back to when the headset is unplugged: render
    // then capture, for the console, multimedia and communications roles (endpoint IDs).
    std::array<std::wstring, 6> previous_audio_devices{};
    // The window's and the icon's language: "auto" (Windows' display language), "fr" or "en".
    std::string language = "auto";
    // The window's colours: "auto" (Windows' app theme), "dark" or "light".
    std::string theme = "auto";
    // The player number the controller's LEDs show, 1..8 (Steam sets its own when it opens it).
    int player = 1;
    // Switch the controller off after this many minutes without use (Bluetooth); 0: never.
    int auto_off_minutes = 15;
    // Online updates: installed without asking (when no controller is connected), and the version
    // the user put off with "Later" (not offered again until a newer one).
    bool auto_update = false;
    std::string dismissed_update;
    // Look for a newer release at start-up and once a day; off, only when the user asks.
    bool check_updates = true;
};

[[nodiscard]] bool valid_language(const std::string& language);
[[nodiscard]] bool valid_theme(const std::string& theme);
[[nodiscard]] bool valid_auto_off(int minutes);  // 0, 5, 10, 15, 30 or 60

[[nodiscard]] std::filesystem::path settings_file();
[[nodiscard]] Settings load_settings(const std::filesystem::path& file);
bool save_settings(const std::filesystem::path& file, const Settings& settings);

}  // namespace pad2link::daemon
