# Bluetooth LE back end for Windows (C++/WinRT): advertisement scanning, unpaired GATT
# connection, commands, input reports and rumble. Implements pad2link::transport::Transport.
find_package(cppwinrt CONFIG REQUIRED)

add_library(pad2link_ble_win STATIC
    src/ble_transport.cpp
    src/gatt_table.cpp
    src/links.cpp
    src/scanner.cpp
)
add_library(pad2link::ble_win ALIAS pad2link_ble_win)

target_include_directories(pad2link_ble_win PUBLIC include)
target_link_libraries(pad2link_ble_win
    PUBLIC pad2link::transport
    PRIVATE Microsoft::CppWinRT)
pad2link_set_warnings(pad2link_ble_win)
