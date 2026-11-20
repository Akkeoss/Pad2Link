# vcpkg triplet for the WSL cross build: same ABI as x64-windows-static (static libraries,
# static CRT), compiled by clang-cl against the xwin CRT/SDK. See cmake/toolchains/clang-cl-xwin.cmake.
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE static)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_CHAINLOAD_TOOLCHAIN_FILE "${CMAKE_CURRENT_LIST_DIR}/../toolchains/clang-cl-xwin.cmake")
set(VCPKG_ENV_PASSTHROUGH PAD2LINK_LLVM_ROOT PAD2LINK_XWIN_DIR)
