# Minidumps of crashed Pad2Link programs into the logs folder (Windows).
add_library(pad2link_crash_win STATIC
    src/crash_dump.cpp
)
add_library(pad2link::crash_win ALIAS pad2link_crash_win)

target_include_directories(pad2link_crash_win PUBLIC include)
target_compile_features(pad2link_crash_win PUBLIC cxx_std_20)
target_link_libraries(pad2link_crash_win PRIVATE dbghelp shell32 ole32)
pad2link_set_warnings(pad2link_crash_win)
