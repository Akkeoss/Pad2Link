# Virtual USB device for the Bluetooth bridge: USB/IP server (usbip-win2 attaches to it on
# 127.0.0.1) and a model of the Switch 2 Pro Controller cloned from the real one. The protocol
# and device model are portable and unit-tested on Linux; the socket layer covers Winsock and
# POSIX so the server also runs in WSL (tested with the Linux usbip client).
add_library(pad2link_usb_emu STATIC
    src/canned.cpp
    src/fake_source.cpp
    src/latency.cpp
    src/server.cpp
    src/switch2_data.cpp
    src/switch2_device.cpp
    src/usbip.cpp
)
add_library(pad2link::usb_emu ALIAS pad2link_usb_emu)

target_include_directories(pad2link_usb_emu PUBLIC include)
target_link_libraries(pad2link_usb_emu PUBLIC pad2link::protocol)
if(WIN32)
    target_link_libraries(pad2link_usb_emu PRIVATE ws2_32)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(pad2link_usb_emu PUBLIC Threads::Threads)
endif()
pad2link_set_warnings(pad2link_usb_emu)
