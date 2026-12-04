// What the setup does on the machine, for the current user only (no administrator rights):
// Pad2Link in %LOCALAPPDATA%\Programs\Pad2Link, a Start menu shortcut, its entry in Windows'
// installed apps (HKCU), the start with Windows (HKCU Run, the daemon's own setting). usbip-win2,
// a driver, keeps its own installer and its own elevation prompt; the fast link's entries are
// removed through pad2link-fastlink with the elevation prompt.
#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace pad2link::setup {

namespace fs = std::filesystem;

[[nodiscard]] fs::path install_dir();
// The version recorded in the installed apps, when Pad2Link is installed for this user.
[[nodiscard]] std::optional<std::string> installed_version();
[[nodiscard]] bool autostart_enabled(const fs::path& dir);

// Whether Pad2Link's window is open (then opened again once replaced).
[[nodiscard]] bool window_open();
// Pad2Link's daemon and window asked to close, then ended if they do not within 15 s.
void stop_pad2link();

// The embedded files, and this setup itself (for the uninstallation), into `dir`.
bool extract_payload(const fs::path& dir, std::string& error);
bool create_shortcut(const fs::path& dir, std::string& error);
bool register_uninstall(const fs::path& dir, std::string& error);
void set_autostart(const fs::path& dir, bool on);
// The daemon (its icon by the clock), then the window when `window`.
bool launch_pad2link(const fs::path& dir, bool window);
// Pad2Link's window, once its daemon runs; to the front.
void open_window(const fs::path& dir);

[[nodiscard]] bool usbip_installed();
[[nodiscard]] bool usbip_embedded();
// This setup carries Pad2Link's programs: false for the copy kept for the uninstallation.
[[nodiscard]] bool payload_embedded();
// Its own installer, silent but for Windows' elevation prompt, with the least Pad2Link needs; true
// once it has closed with success (then recorded: Pad2Link installed it). Windows should restart
// afterwards (its author asks for it after every installation).
bool run_usbip_installer(std::string& error);
// usbip-win2 was installed by this setup (recorded with Pad2Link's entry in the installed apps).
[[nodiscard]] bool usbip_installed_by_pad2link();
// Its own uninstaller, silent but for Windows' elevation prompt; true once its files are gone.
bool run_usbip_uninstaller(std::string& error);

// Fast link entries Pad2Link wrote (readable without administrator rights).
[[nodiscard]] bool fast_links_written();
// pad2link-fastlink remove-all with the elevation prompt; false if refused or failed.
// `restart_needed` when Windows keeps a pairing until it restarts (it forgets them at once otherwise).
bool remove_fast_links(const fs::path& dir, bool& restart_needed, std::string& error);

void remove_shortcut();
void unregister_uninstall();
// Pad2Link's files in `dir`, then the folder (this setup's copy included, when not running from it).
void remove_files(const fs::path& dir);
// %APPDATA%\Pad2Link (settings) and %LOCALAPPDATA%\Pad2Link (logs).
void remove_user_data();

// The MIT licence embedded in the setup.
[[nodiscard]] std::string licence_text();

}  // namespace pad2link::setup
