#pragma once

namespace pad2link::cli {

// Windows only. Read-only probe of the HCI pass-through of the Bluetooth stack.
int cmd_hci(int argc, char** argv);

}  // namespace pad2link::cli
