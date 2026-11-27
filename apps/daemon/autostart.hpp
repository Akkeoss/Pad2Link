// "Start with Windows": a value in HKCU\Software\Microsoft\Windows\CurrentVersion\Run (per user,
// no administrator rights), pointing at this executable.
#pragma once

namespace pad2link::daemon {

[[nodiscard]] bool autostart_enabled();
bool set_autostart(bool enabled);

}  // namespace pad2link::daemon
