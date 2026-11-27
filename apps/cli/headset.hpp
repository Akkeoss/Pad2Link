#pragma once

namespace pad2link::cli {

// Windows only. Plays what Windows plays (default playback device) in the headset plugged into
// the controller, over Bluetooth, in the console's format.
int cmd_headset_ble(int argc, char** argv);

}  // namespace pad2link::cli
