add_executable(pad2link-cli main.cpp stop.cpp virtual.cpp)
target_link_libraries(pad2link-cli PRIVATE pad2link::protocol pad2link::version pad2link::usb_emu)
if(WIN32)
    target_sources(pad2link-cli PRIVATE bridge.cpp dump.cpp hci.cpp headset.cpp record.cpp research.cpp session.cpp)
    target_link_libraries(pad2link-cli PRIVATE pad2link::usb_win pad2link::ble_win pad2link::bridge pad2link::audio_win
                                               bthprops winmm ole32)
endif()
pad2link_set_warnings(pad2link-cli)
pad2link_add_app_icon(pad2link-cli)
