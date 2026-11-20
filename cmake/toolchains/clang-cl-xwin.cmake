# Cross-compile the Windows x64 executables from Linux/WSL, without Visual Studio:
# clang-cl + lld-link (LLVM) against the MSVC CRT and Windows SDK downloaded by xwin.
# Set up by tools/setup-wsl-cross.sh. Used directly or chainloaded by the vcpkg triplet
# cmake/triplets/x64-windows-static-xwin.cmake.
#
# Overrides: PAD2LINK_LLVM_ROOT (default /usr/lib/llvm-20), PAD2LINK_XWIN_DIR (default ~/.xwin),
# as CMake variables or environment variables.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 10.0)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

if(NOT PAD2LINK_LLVM_ROOT)
    if(DEFINED ENV{PAD2LINK_LLVM_ROOT})
        set(PAD2LINK_LLVM_ROOT "$ENV{PAD2LINK_LLVM_ROOT}")
    else()
        set(PAD2LINK_LLVM_ROOT "/usr/lib/llvm-20")
    endif()
endif()
if(NOT PAD2LINK_XWIN_DIR)
    if(DEFINED ENV{PAD2LINK_XWIN_DIR})
        set(PAD2LINK_XWIN_DIR "$ENV{PAD2LINK_XWIN_DIR}")
    else()
        set(PAD2LINK_XWIN_DIR "$ENV{HOME}/.xwin")
    endif()
endif()
# try_compile projects and vcpkg port builds re-read this file: forward the two settings.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES PAD2LINK_LLVM_ROOT PAD2LINK_XWIN_DIR)

if(NOT EXISTS "${PAD2LINK_XWIN_DIR}/sdk/include/um/windows.h")
    message(FATAL_ERROR "Windows SDK not found in ${PAD2LINK_XWIN_DIR}: run tools/setup-wsl-cross.sh")
endif()

set(CMAKE_C_COMPILER "${PAD2LINK_LLVM_ROOT}/bin/clang-cl")
set(CMAKE_CXX_COMPILER "${PAD2LINK_LLVM_ROOT}/bin/clang-cl")
set(CMAKE_LINKER "${PAD2LINK_LLVM_ROOT}/bin/lld-link")
set(CMAKE_AR "${PAD2LINK_LLVM_ROOT}/bin/llvm-lib")
set(CMAKE_RC_COMPILER "${PAD2LINK_LLVM_ROOT}/bin/llvm-rc")
set(CMAKE_MT "${PAD2LINK_LLVM_ROOT}/bin/llvm-mt")

set(_xwin "${PAD2LINK_XWIN_DIR}")
set(_includes
    "${_xwin}/crt/include"
    "${_xwin}/sdk/include/ucrt"
    "${_xwin}/sdk/include/um"
    "${_xwin}/sdk/include/shared"
    "${_xwin}/sdk/include/winrt"
    "${_xwin}/sdk/include/cppwinrt")
set(_compile_flags "--target=x86_64-pc-windows-msvc")
set(_rc_flags "")
foreach(dir IN LISTS _includes)
    # /imsvc marks them as system headers: no warnings from the SDK under /W4 /WX.
    string(APPEND _compile_flags " /imsvc \"${dir}\"")
    string(APPEND _rc_flags " -I \"${dir}\"")
endforeach()
set(_link_flags
    "/libpath:\"${_xwin}/crt/lib/x86_64\" /libpath:\"${_xwin}/sdk/lib/um/x86_64\" /libpath:\"${_xwin}/sdk/lib/ucrt/x86_64\"")

set(CMAKE_C_FLAGS_INIT "${_compile_flags}")
set(CMAKE_CXX_FLAGS_INIT "${_compile_flags}")
set(CMAKE_RC_FLAGS_INIT "${_rc_flags}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_link_flags}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_link_flags}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_link_flags}")

# Static CRT everywhere, like the x64-windows-static triplet and cmake/ProjectOptions.cmake.
# vcpkg's own Windows toolchain sets this from VCPKG_CRT_LINKAGE; a chainloaded toolchain must do it.
# CMP0091 NEW makes ports with an old cmake_minimum_required honour it too.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "")
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)

# Search headers/libraries only in the target environment (vcpkg installed tree), programs on the host.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
