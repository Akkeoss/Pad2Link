# Background process: notification area icon, the Bluetooth session, battery, start with Windows.
add_executable(pad2link-daemon WIN32 main.cpp autostart.cpp tray.rc)
target_include_directories(pad2link-daemon PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pad2link-daemon PRIVATE pad2link::session_win pad2link::protocol pad2link::version shell32 ole32)
pad2link_set_warnings(pad2link-daemon)
pad2link_add_version_info(pad2link-daemon "Pad2Link (background, notification area)")
