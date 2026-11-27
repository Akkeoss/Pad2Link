// The controller's name in DirectInput (joy.cpl, older games). Windows takes it from the
// controller's HID interface string ("If_Hid") and keeps it per user in
// HKCU\System\CurrentControlSet\Control\MediaProperties\PrivateProperties\Joystick\OEM\
// VID_057E&PID_2069\OEMName; the daemon writes the real name there (no administrator rights).
// The same entry serves the controller over USB and the virtual one over Bluetooth.
#pragma once

namespace pad2link::daemon {

// True if the name was already right or has been fixed.
bool fix_directinput_name();

}  // namespace pad2link::daemon
