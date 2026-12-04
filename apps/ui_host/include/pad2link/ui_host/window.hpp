// One Dear ImGui window on Direct3D 11, the way Pad2Link's windows look: Segoe UI fonts, sizes for
// the monitor's scale (followed when the window moves to another monitor), a dark title bar, the
// palette. The window is filled with one ImGui root window without padding; `draw` lays out in it.
#pragma once

#include <windows.h>

#include <functional>

#include "imgui.h"

namespace pad2link::ui_host {

struct WindowOptions {
    const wchar_t* class_name = L"Pad2Link.Window";
    const wchar_t* title = L"Pad2Link";
    float width = 800, height = 600;          // the client area at 100 %
    float min_width = 0, min_height = 0;      // 0: a fixed size
    bool centred = false;                     // on the monitor under the cursor
    float zoom = 1.0f;                        // everything this much larger than the monitor's scale
};

struct Frame {
    float scale = 1.0f;  // the monitor's scale times the zoom: multiply every size by it
    ImFont* body = nullptr;
    ImFont* title = nullptr;  // bold
};

// Runs the window until it is closed or `draw` returns false; 0, or 1 without Direct3D 11.
int run(HINSTANCE instance, int show, const WindowOptions& options, const std::function<bool(const Frame&)>& draw);

// The open window (a parent for message boxes), nullptr before run().
HWND window();

enum class Theme { Auto, Dark, Light };

// The colours (ui::palette(), ImGui's style, the title bar): Windows' app theme, followed when it
// changes, or dark, or light. Dark until set; may be called every frame.
void set_theme(Theme theme);

// Windows' app theme is light (Settings > Personalization > Colors).
[[nodiscard]] bool windows_light_theme();

// The next frame at the screen's rate (live inputs, an animation), to call each frame it is
// needed. Otherwise the window draws after input and four times a second, for what changes on its
// own (the daemon's state), and sleeps in between.
void keep_drawing();

}  // namespace pad2link::ui_host
