# What Pad2Link's window and its installer share: a Dear ImGui window on Direct3D 11 (Segoe UI
# fonts, the monitor's scale, a dark title bar), the palette and the small widgets.
find_package(imgui CONFIG REQUIRED)

add_library(pad2link_ui_host STATIC src/window.cpp src/widgets.cpp)
add_library(pad2link::ui_host ALIAS pad2link_ui_host)

target_include_directories(pad2link_ui_host PUBLIC include)
target_link_libraries(pad2link_ui_host PUBLIC imgui::imgui PRIVATE d3d11 dxgi dwmapi user32 advapi32)
pad2link_set_warnings(pad2link_ui_host)
