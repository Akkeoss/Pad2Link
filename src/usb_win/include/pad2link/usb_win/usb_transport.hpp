// USB back end for Windows.
//
// The controller is a composite device: interface 0 is HID (input reports 0x05/0x09, output
// report 0x02 for rumble, shared with every other program), interface 1 is a vendor bulk
// interface bound to WinUSB through its MS OS compat ID (commands, exclusive: one program at a
// time, which is why commands are acquired and released).
//
// No Windows header leaks from this file.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "pad2link/transport/transport.hpp"

namespace pad2link::usb_win {

// Device interface paths of one controller plugged over USB.
struct UsbControllerPaths {
    std::wstring device_instance;  // composite device, e.g. USB\VID_057E&PID_2069\00
    std::wstring hid_path;         // interface 0
    std::wstring winusb_path;      // interface 1, empty if Windows did not expose it
};

// Lists the Switch 2 Pro Controllers currently plugged over USB.
[[nodiscard]] std::vector<UsbControllerPaths> enumerate_controllers();

// Opens the HID interface (always shareable). Commands are acquired separately with
// Transport::acquire_commands(). Returns nullptr and fills `error` on failure.
[[nodiscard]] std::unique_ptr<transport::Transport> open_usb_transport(const UsbControllerPaths& paths,
                                                                       std::string& error);

}  // namespace pad2link::usb_win
