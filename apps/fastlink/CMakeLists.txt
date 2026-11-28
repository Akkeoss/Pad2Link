# The fast link's administrator step: writes or removes the Bluetooth registry entries that make
# Windows treat the controller as paired with it (session_win/fast_link.hpp). Launched by the daemon
# with Windows' elevation prompt, it does that and exits.
add_executable(pad2link-fastlink WIN32 main.cpp)
target_link_libraries(pad2link-fastlink PRIVATE pad2link::session_win pad2link::version)
pad2link_set_warnings(pad2link-fastlink)
pad2link_add_version_info(pad2link-fastlink "Pad2Link fast link (administrator step)")
