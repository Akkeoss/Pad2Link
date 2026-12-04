# Shared compiler settings for Pad2Link targets.

if(PAD2LINK_ENABLE_SANITIZERS)
    if(MSVC)
        add_compile_options(/fsanitize=address /Zi)
    else()
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()

if(MSVC)
    # Static CRT: single-file executables, matches the x64-windows-static vcpkg triplet.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    # The release presets (RelWithDebInfo) link incrementally by default, which pads the executables
    # and keeps unused code: a full link that drops it, the debug information kept. MSVC's linker
    # only (the releases): lld-link with /OPT:REF drops the static CRT's sscanf, which NanoSVG calls.
    foreach(kind EXE SHARED MODULE)
        string(REPLACE "/INCREMENTAL" "/INCREMENTAL:NO" CMAKE_${kind}_LINKER_FLAGS_RELWITHDEBINFO
               "${CMAKE_${kind}_LINKER_FLAGS_RELWITHDEBINFO}")
        if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
            string(APPEND CMAKE_${kind}_LINKER_FLAGS_RELWITHDEBINFO " /OPT:REF /OPT:ICF")
        endif()
    endforeach()
endif()

function(pad2link_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus
            $<$<BOOL:${PAD2LINK_WARNINGS_AS_ERRORS}>:/WX>)
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast
            -Wnon-virtual-dtor -Wcast-align -Wnull-dereference -Wdouble-promotion -Wformat=2
            $<$<BOOL:${PAD2LINK_WARNINGS_AS_ERRORS}>:-Werror>)
    endif()
endfunction()

# Embed the application icon in a Windows executable (no-op elsewhere).
# Windows version resource (Properties > Details) from the project version.
function(pad2link_add_version_info target description)
    if(WIN32)
        set(PAD2LINK_TARGET "${target}")
        set(PAD2LINK_FILE_DESCRIPTION "${description}")
        set(rc "${PROJECT_BINARY_DIR}/generated/version-info-${target}.rc")
        configure_file("${PROJECT_SOURCE_DIR}/cmake/version-info.rc.in" "${rc}" @ONLY)
        target_sources(${target} PRIVATE "${rc}")
    endif()
endfunction()

function(pad2link_add_app_icon target)
    if(WIN32)
        target_sources(${target} PRIVATE "${PROJECT_BINARY_DIR}/generated/app-icon.rc")
    endif()
endfunction()

# Portable, firmware-friendly code: no exceptions, no RTTI.
function(pad2link_no_exceptions_no_rtti target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /GR-)
    else()
        target_compile_options(${target} PRIVATE -fno-exceptions -fno-rtti)
    endif()
endfunction()
