# The regular cppwinrt port runs cppwinrt.exe against an installed Windows SDK, which a Linux host
# cannot do. The SDK splatted by xwin already ships the generated headers (sdk/include/cppwinrt),
# and the toolchain adds them to the include path. This port only provides the same CMake target.
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)

file(WRITE "${CURRENT_PACKAGES_DIR}/share/cppwinrt/cppwinrt-config.cmake" [[
if(NOT TARGET Microsoft::CppWinRT)
    add_library(Microsoft::CppWinRT INTERFACE IMPORTED)
    set_target_properties(Microsoft::CppWinRT PROPERTIES INTERFACE_LINK_LIBRARIES "WindowsApp.lib")
endif()
]])
file(WRITE "${CURRENT_PACKAGES_DIR}/share/cppwinrt/copyright"
    "C++/WinRT headers come from the Windows SDK (Microsoft), downloaded locally by xwin.\n")
