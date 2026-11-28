// Is the real controller plugged over USB? The virtual controller has the same IDs (057E:2069,
// serial "00"), but it hangs under usbip-win2's host controller, which Windows enumerates from
// the root (ROOT\USB\...); the real one hangs under a hardware one (PCI\...). 27/11/2026: with the
// cable plugged in, the controller keeps its Bluetooth link but plays its audio over USB, and
// Windows sees both controllers.
#pragma once

#include <string>

namespace pad2link::session_win {

// Device instance ID of the real controller plugged over USB (USB\VID_057E&PID_2069\...), empty
// if none.
[[nodiscard]] std::wstring physical_controller_instance();
[[nodiscard]] inline bool physical_controller_plugged() { return !physical_controller_instance().empty(); }

// Steam's client is running (steam.exe): over USB it holds the controller's command interface.
[[nodiscard]] bool steam_running();

// usbip-win2's command-line tool, which attaches the virtual controller, where its installer puts
// it (%ProgramFiles%\USBip\usbip.exe).
[[nodiscard]] std::wstring usbip_win2_path();
// Its file version ("0.9.8.1"), empty if it is not installed.
[[nodiscard]] std::string usbip_win2_version();

}  // namespace pad2link::session_win
