add_executable(pad2link-daemon WIN32 main.cpp)
target_link_libraries(pad2link-daemon PRIVATE pad2link::protocol pad2link::version)
pad2link_set_warnings(pad2link-daemon)
pad2link_add_app_icon(pad2link-daemon)
