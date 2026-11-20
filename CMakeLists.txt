cmake_minimum_required(VERSION 3.25)

project(Pad2Link
    VERSION 0.1.0
    DESCRIPTION "Nintendo Switch 2 Pro Controller support for Windows (Bluetooth LE and USB)"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PAD2LINK_BUILD_TESTS "Build the unit tests" ON)
option(PAD2LINK_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
option(PAD2LINK_ENABLE_SANITIZERS "Build with AddressSanitizer (+ UBSan on GCC/Clang)" OFF)

include(cmake/ProjectOptions.cmake)

# Generated version header shared by every executable.
configure_file(cmake/version.hpp.in ${CMAKE_CURRENT_BINARY_DIR}/generated/pad2link/version.hpp @ONLY)
add_library(pad2link_version INTERFACE)
add_library(pad2link::version ALIAS pad2link_version)
target_include_directories(pad2link_version INTERFACE ${CMAKE_CURRENT_BINARY_DIR}/generated)

add_subdirectory(src/protocol)
add_subdirectory(apps/cli)

if(WIN32)
    add_subdirectory(apps/daemon)
    add_subdirectory(apps/ui)
endif()

if(PAD2LINK_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
