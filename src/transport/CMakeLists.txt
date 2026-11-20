# Transport abstraction shared by the USB and Bluetooth back ends, and the portable controller
# setup built on it (identification, calibration, USB start-up sequence). Standard C++ only,
# no OS headers: unit-tested on Linux.
add_library(pad2link_transport STATIC
    src/setup.cpp
)
add_library(pad2link::transport ALIAS pad2link_transport)

target_include_directories(pad2link_transport PUBLIC include)
target_link_libraries(pad2link_transport PUBLIC pad2link::protocol)
pad2link_set_warnings(pad2link_transport)
