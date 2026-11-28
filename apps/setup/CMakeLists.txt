# pad2link-setup: Pad2Link's installer, for the current user, in the style of its window. It embeds
# the executables built here, the licences and, when available, usbip-win2's installer, downloaded
# once at configure time and checked against its SHA-256 (Authenticode: Cloudyne Systems, the Open
# Source Codesigning Initiative's signer; BSD 2-Clause licence).
set(PAD2LINK_USBIP_VERSION 0.9.8.1)
option(PAD2LINK_SETUP_USBIP "Embed usbip-win2's installer in pad2link-setup" ON)
set(downloads "${PROJECT_BINARY_DIR}/downloads")
set(usbip_installer "${downloads}/USBip-${PAD2LINK_USBIP_VERSION}-x64.exe")
set(usbip_licence "${downloads}/usbip-win2-LICENSE.txt")

# A file kept in the build tree, used only with the expected SHA-256.
function(pad2link_fetch url file sha256)
    if(EXISTS "${file}")
        file(SHA256 "${file}" have)
        if(have STREQUAL sha256)
            return()
        endif()
    endif()
    file(DOWNLOAD "${url}" "${file}" EXPECTED_HASH SHA256=${sha256} TLS_VERIFY ON STATUS status)
    list(GET status 0 code)
    if(NOT code EQUAL 0)
        message(WARNING "pad2link-setup: ${url} not downloaded (${status}); the setup will point to usbip-win2's site")
        file(REMOVE "${file}")
    endif()
endfunction()

if(PAD2LINK_SETUP_USBIP)
    pad2link_fetch("https://github.com/vadimgrn/usbip-win2/releases/download/v.${PAD2LINK_USBIP_VERSION}/USBip-${PAD2LINK_USBIP_VERSION}-x64.exe"
                   "${usbip_installer}" 38cad6d4432b52d5bb9409d9ad03b72fdffc4ada4cd3a48fbeca1a2752a8518a)
    pad2link_fetch("https://raw.githubusercontent.com/vadimgrn/usbip-win2/v.${PAD2LINK_USBIP_VERSION}/LICENSE.txt"
                   "${usbip_licence}" 723572b1487231edcc3a2594da30961c693da7a0d7b676ca718fe3391920b8ca)
endif()

set(PAD2LINK_DAEMON_EXE "${PROJECT_BINARY_DIR}/apps/daemon/pad2link-daemon.exe")
set(PAD2LINK_UI_EXE "${PROJECT_BINARY_DIR}/apps/ui/pad2link-ui.exe")
set(PAD2LINK_FASTLINK_EXE "${PROJECT_BINARY_DIR}/apps/fastlink/pad2link-fastlink.exe")
set(PAD2LINK_CLI_EXE "${PROJECT_BINARY_DIR}/apps/cli/pad2link-cli.exe")
set(payload "${PAD2LINK_DAEMON_EXE}" "${PAD2LINK_UI_EXE}" "${PAD2LINK_FASTLINK_EXE}"
            "${PAD2LINK_CLI_EXE}" "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/THIRD-PARTY-NOTICES.md")
set(PAD2LINK_USBIP_RC "")
if(PAD2LINK_SETUP_USBIP AND EXISTS "${usbip_installer}" AND EXISTS "${usbip_licence}")
    set(PAD2LINK_USBIP_RC "207 RCDATA \"${usbip_installer}\"\n208 RCDATA \"${usbip_licence}\"")
    list(APPEND payload "${usbip_installer}" "${usbip_licence}")
endif()
configure_file(payload.rc.in "${CMAKE_CURRENT_BINARY_DIR}/payload.rc" @ONLY)
# The setup is rebuilt when one of the files it carries changes.
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/payload.rc" PROPERTIES OBJECT_DEPENDS "${payload}")

add_executable(pad2link-setup WIN32 main.cpp installer.cpp "${CMAKE_CURRENT_BINARY_DIR}/payload.rc")
add_dependencies(pad2link-setup pad2link-daemon pad2link-ui pad2link-fastlink pad2link-cli)
target_include_directories(pad2link-setup PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pad2link-setup PRIVATE pad2link::ui_host pad2link::version shell32 ole32 user32)
pad2link_set_warnings(pad2link-setup)
pad2link_add_app_icon(pad2link-setup)
pad2link_add_version_info(pad2link-setup "Pad2Link setup")
