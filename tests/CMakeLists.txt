find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(pad2link_protocol_tests
    protocol/advertisement_test.cpp
    protocol/pairing_zone_test.cpp
    protocol/headset_audio_test.cpp
    protocol/motion_test.cpp
    protocol/aes_pairing_test.cpp
    protocol/calibration_test.cpp
    protocol/commands_test.cpp
    protocol/report_test.cpp
    protocol/rumble_safety_test.cpp
)
target_link_libraries(pad2link_protocol_tests PRIVATE pad2link::protocol GTest::gtest GTest::gtest_main)
pad2link_set_warnings(pad2link_protocol_tests)

gtest_discover_tests(pad2link_protocol_tests DISCOVERY_MODE PRE_TEST)

add_executable(pad2link_transport_tests
    transport/setup_test.cpp
)
target_link_libraries(pad2link_transport_tests PRIVATE pad2link::transport GTest::gtest GTest::gtest_main)
pad2link_set_warnings(pad2link_transport_tests)

gtest_discover_tests(pad2link_transport_tests DISCOVERY_MODE PRE_TEST)

add_executable(pad2link_usb_emu_tests
    usb_emu/latency_test.cpp
    usb_emu/server_iso_test.cpp
    usb_emu/switch2_device_test.cpp
    usb_emu/usbip_test.cpp
)
target_link_libraries(pad2link_usb_emu_tests PRIVATE pad2link::usb_emu GTest::gtest GTest::gtest_main)
pad2link_set_warnings(pad2link_usb_emu_tests)

gtest_discover_tests(pad2link_usb_emu_tests DISCOVERY_MODE PRE_TEST)

add_executable(pad2link_bridge_tests
    bridge/bridge_test.cpp
    bridge/pcm_fifo_test.cpp
)
target_link_libraries(pad2link_bridge_tests PRIVATE pad2link::bridge GTest::gtest GTest::gtest_main)
pad2link_set_warnings(pad2link_bridge_tests)

gtest_discover_tests(pad2link_bridge_tests DISCOVERY_MODE PRE_TEST)

add_executable(pad2link_update_tests
    update/version_test.cpp
)
target_link_libraries(pad2link_update_tests PRIVATE pad2link::update GTest::gtest GTest::gtest_main)
pad2link_set_warnings(pad2link_update_tests)

gtest_discover_tests(pad2link_update_tests DISCOVERY_MODE PRE_TEST)

add_executable(pad2link_ipc_tests
    ipc/message_test.cpp
)
target_link_libraries(pad2link_ipc_tests PRIVATE pad2link::ipc GTest::gtest GTest::gtest_main)
pad2link_set_warnings(pad2link_ipc_tests)

gtest_discover_tests(pad2link_ipc_tests DISCOVERY_MODE PRE_TEST)

if(WIN32)
    add_executable(pad2link_session_win_tests
        session_win/fast_link_test.cpp
    )
    target_link_libraries(pad2link_session_win_tests PRIVATE pad2link::session_win GTest::gtest GTest::gtest_main)
    pad2link_set_warnings(pad2link_session_win_tests)

    gtest_discover_tests(pad2link_session_win_tests DISCOVERY_MODE PRE_TEST)
endif()
