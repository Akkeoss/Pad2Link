#pragma once

namespace pad2link::cli {

// Windows only. One audio command (17 or 18) to the controller over USB (diagnostics).
int cmd_send_usb(int argc, char** argv);

}  // namespace pad2link::cli
