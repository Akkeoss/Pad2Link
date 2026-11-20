# USB back end for Windows: WinUSB on interface 1 (commands), HID on interface 0 (input reports,
# rumble). Implements pad2link::transport::Transport.
add_library(pad2link_usb_win STATIC
    src/device_watcher.cpp
    src/enumerate.cpp
    src/usb_transport.cpp
)
add_library(pad2link::usb_win ALIAS pad2link_usb_win)

target_include_directories(pad2link_usb_win PUBLIC include)
target_link_libraries(pad2link_usb_win
    PUBLIC pad2link::transport
    PRIVATE winusb hid cfgmgr32 ole32)
pad2link_set_warnings(pad2link_usb_win)
