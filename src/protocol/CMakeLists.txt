# Portable protocol library: no OS dependency, no exceptions, no RTTI, no heap allocation.
# Meant to be reusable as-is on Linux/macOS and on an ESP32 / nRF52840 dongle firmware.
add_library(pad2link_protocol STATIC
    src/advertisement.cpp
    src/aes128.cpp
    src/calibration.cpp
    src/command.cpp
    src/commands.cpp
    src/pairing.cpp
    src/headset_audio.cpp
    src/motion.cpp
    src/pairing_zone.cpp
    src/report.cpp
    src/rumble.cpp
    src/safety.cpp
)
add_library(pad2link::protocol ALIAS pad2link_protocol)

target_include_directories(pad2link_protocol PUBLIC include)
target_compile_features(pad2link_protocol PUBLIC cxx_std_20)
pad2link_set_warnings(pad2link_protocol)
pad2link_no_exceptions_no_rtti(pad2link_protocol)
