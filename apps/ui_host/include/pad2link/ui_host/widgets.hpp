// The small widgets of Pad2Link's windows, in its palette.
#pragma once

#include "imgui.h"
#include "pad2link/ui_host/palette.hpp"

namespace pad2link::ui {

// A button in the page's colours (sized to its label by default). True when clicked (never when
// disabled).
bool button(const char* label, bool enabled = true, ImVec2 size = ImVec2(0, 0));

// The main action of a screen: filled with the accent colour.
bool accent_button(const char* label, ImVec2 size, bool enabled = true);

// An on/off switch at the cursor. True when it was clicked (never when disabled).
bool toggle(const char* id, bool on, bool enabled, float scale);

// A check box in the page's colours.
bool check_box(const char* label, bool* value);

// Dim text that wraps at the content's right edge.
void help_text(const char* text);

// Pad2Link's logo: the D-pad and four buttons on the sunflower tile, `size` wide at `at`.
void draw_logo(ImDrawList* list, ImVec2 at, float size, ImU32 background = palette().page);

}  // namespace pad2link::ui
