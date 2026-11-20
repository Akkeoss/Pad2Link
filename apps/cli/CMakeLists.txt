add_executable(pad2link-cli main.cpp)
target_link_libraries(pad2link-cli PRIVATE pad2link::protocol pad2link::version)
pad2link_set_warnings(pad2link-cli)
