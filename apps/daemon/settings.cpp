#include "settings.hpp"

#include <windows.h>
#include <shlobj.h>

#include <fstream>
#include <toml++/toml.hpp>

namespace pad2link::daemon {

namespace fs = std::filesystem;

namespace {

std::string narrow(const std::wstring& text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size, nullptr, nullptr);
    return out;
}

std::wstring widen(const std::string& text) {
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
    return out;
}

}  // namespace

fs::path settings_file() {
    PWSTR path = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &path))) {
        out = fs::path(path) / "Pad2Link" / "settings.toml";
    }
    CoTaskMemFree(path);
    return out;
}

bool valid_language(const std::string& language) { return language == "auto" || language == "fr" || language == "en"; }

bool valid_theme(const std::string& theme) { return theme == "auto" || theme == "dark" || theme == "light"; }

bool valid_auto_off(int minutes) {
    return minutes == 0 || minutes == 5 || minutes == 10 || minutes == 15 || minutes == 30 || minutes == 60;
}

Settings load_settings(const fs::path& file) {
    Settings settings;
    std::error_code ec;
    if (file.empty() || !fs::exists(file, ec)) {
        return settings;
    }
    try {
        const auto table = toml::parse_file(file.native());
        settings.auto_audio_switch = table["audio"]["auto_switch"].value_or(settings.auto_audio_switch);
        settings.keep_headset_ready = table["audio"]["keep_headset_ready"].value_or(settings.keep_headset_ready);
        settings.auto_update = table["updates"]["automatic"].value_or(settings.auto_update);
        settings.check_updates = table["updates"]["check"].value_or(settings.check_updates);
        settings.dismissed_update = table["updates"]["dismissed"].value_or(settings.dismissed_update);
        const std::string language = table["general"]["language"].value_or(settings.language);
        if (valid_language(language)) {
            settings.language = language;
        }
        const int player = table["controller"]["player"].value_or(settings.player);
        if (player >= 1 && player <= 8) {
            settings.player = player;
        }
        const int auto_off = table["controller"]["auto_off_minutes"].value_or(settings.auto_off_minutes);
        if (valid_auto_off(auto_off)) {
            settings.auto_off_minutes = auto_off;
        }
        const std::string theme = table["general"]["theme"].value_or(settings.theme);
        if (valid_theme(theme)) {
            settings.theme = theme;
        }
        if (const auto* devices = table["audio"]["previous_devices"].as_array()) {
            for (std::size_t i = 0; i < settings.previous_audio_devices.size() && i < devices->size(); ++i) {
                settings.previous_audio_devices[i] = widen((*devices)[i].value_or(std::string{}));
            }
        }
    } catch (const toml::parse_error&) {
        // A hand-edited file with a mistake: the defaults, and the next save rewrites it.
    }
    return settings;
}

bool save_settings(const fs::path& file, const Settings& settings) {
    if (file.empty()) {
        return false;
    }
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    toml::array devices;
    for (const auto& id : settings.previous_audio_devices) {
        devices.push_back(narrow(id));
    }
    const toml::table table{
        {"general", toml::table{{"language", settings.language}, {"theme", settings.theme}}},
        {"controller", toml::table{{"player", settings.player}, {"auto_off_minutes", settings.auto_off_minutes}}},
        {"audio", toml::table{{"auto_switch", settings.auto_audio_switch},
                              {"keep_headset_ready", settings.keep_headset_ready},
                              {"previous_devices", devices}}},
        {"updates", toml::table{{"check", settings.check_updates},
                                {"automatic", settings.auto_update},
                                {"dismissed", settings.dismissed_update}}},
    };
    std::ofstream out(file, std::ios::trunc);
    out << "# Pad2Link settings (also changed from the notification area icon)\n" << table << "\n";
    return static_cast<bool>(out);
}

}  // namespace pad2link::daemon
