# The settings and test window (Dear ImGui on Direct3D 11). It talks to the daemon over its pipe.
find_package(imgui CONFIG REQUIRED)
find_package(NanoSVG CONFIG REQUIRED)

set(PAD2LINK_FRONT_SVG "${PROJECT_SOURCE_DIR}/assets/controller/s2pro_front.svg")
configure_file(drawing.rc.in ${CMAKE_CURRENT_BINARY_DIR}/drawing.rc @ONLY)
set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/drawing.rc PROPERTIES OBJECT_DEPENDS "${PAD2LINK_FRONT_SVG}")

add_executable(pad2link-ui WIN32 main.cpp about_page.cpp audio_check.cpp audio_page.cpp controller_page.cpp diagnostic_page.cpp controller_view.cpp daemon_link.cpp preferences_page.cpp test_page.cpp
                           widgets.cpp
                           ${CMAKE_CURRENT_BINARY_DIR}/drawing.rc)
target_include_directories(pad2link-ui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pad2link-ui PRIVATE pad2link::protocol pad2link::version pad2link::ipc pad2link::audio_win
                                          imgui::imgui NanoSVG::nanosvg
                                          d3d11 dxgi user32 shell32 ole32)
pad2link_set_warnings(pad2link-ui)
pad2link_add_app_icon(pad2link-ui)
pad2link_add_version_info(pad2link-ui "Pad2Link settings")
