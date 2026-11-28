# A controller over Bluetooth for the daemon and the CLI (Windows): scan, connect, bridge to the
# virtual USB controller, usbip-win2 attach, headset and microphone audio, reconnection.
add_library(pad2link_session_win STATIC
    src/ble_session.cpp
    src/fast_link.cpp
    src/usb_presence.cpp
    src/usb_session.cpp
)
add_library(pad2link::session_win ALIAS pad2link_session_win)

target_include_directories(pad2link_session_win PUBLIC include)
find_package(cppwinrt CONFIG REQUIRED)
target_link_libraries(pad2link_session_win
    PUBLIC pad2link::bridge pad2link::usb_emu
    PRIVATE pad2link::ble_win pad2link::usb_win pad2link::audio_win pad2link::transport Microsoft::CppWinRT winmm cfgmgr32
            version)
pad2link_set_warnings(pad2link_session_win)
