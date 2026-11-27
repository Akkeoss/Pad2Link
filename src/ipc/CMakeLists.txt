# Daemon <-> clients messages (the UI, pad2link-cli daemon). The message format is portable and
# tested on Linux; the named pipe (server and client) is Windows code.
add_library(pad2link_ipc STATIC
    src/message.cpp
)
add_library(pad2link::ipc ALIAS pad2link_ipc)

target_include_directories(pad2link_ipc PUBLIC include)
target_compile_features(pad2link_ipc PUBLIC cxx_std_20)
pad2link_set_warnings(pad2link_ipc)

if(WIN32)
    target_sources(pad2link_ipc PRIVATE src/pipe_win.cpp)
    target_link_libraries(pad2link_ipc PUBLIC advapi32)
endif()
