add_executable(pad2link-ui WIN32 main.cpp)
target_link_libraries(pad2link-ui PRIVATE pad2link::protocol pad2link::version user32)
pad2link_set_warnings(pad2link-ui)
pad2link_add_app_icon(pad2link-ui)
