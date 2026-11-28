# Online updates, the portable part: release versions read and compared. Tested on Linux.
add_library(pad2link_update STATIC src/version.cpp)
add_library(pad2link::update ALIAS pad2link_update)
target_include_directories(pad2link_update PUBLIC include)
target_compile_features(pad2link_update PUBLIC cxx_std_20)
pad2link_set_warnings(pad2link_update)
