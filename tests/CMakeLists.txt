find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(pad2link_protocol_tests
    protocol/advertisement_test.cpp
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
