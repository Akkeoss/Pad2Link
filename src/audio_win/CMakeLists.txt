# Windows audio for the headset plugged into the controller, over Bluetooth: capture of what
# Windows plays (WASAPI loopback), Opus encoding in the console's format, the 20 ms stream, and
# the microphone's Opus decoding.
find_package(Opus CONFIG REQUIRED)

add_library(pad2link_audio_win STATIC
    src/default_devices.cpp
    src/headset_encoder.cpp
    src/headset_streamer.cpp
    src/loopback_capture.cpp
    src/microphone_decoder.cpp
)
add_library(pad2link::audio_win ALIAS pad2link_audio_win)

target_include_directories(pad2link_audio_win PUBLIC include)
target_link_libraries(pad2link_audio_win
    PUBLIC pad2link::protocol
    PRIVATE Opus::opus ole32 avrt winmm)
pad2link_set_warnings(pad2link_audio_win)
