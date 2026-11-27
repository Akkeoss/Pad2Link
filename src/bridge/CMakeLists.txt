# Bluetooth to virtual USB bridge: moves reports, commands and rumble between a controller
# transport and the virtual device. Portable, unit-tested on Linux with a fake transport.
add_library(pad2link_bridge STATIC
    src/bridge.cpp
    src/pcm_fifo.cpp
)
add_library(pad2link::bridge ALIAS pad2link_bridge)

target_include_directories(pad2link_bridge PUBLIC include)
target_link_libraries(pad2link_bridge PUBLIC pad2link::transport pad2link::usb_emu)
pad2link_set_warnings(pad2link_bridge)
