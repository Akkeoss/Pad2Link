// The palettes of Pad2Link's windows, shared by the window and the installer: dark (Steam's
// controller screen) and light. palette() is the one in use, set by ui_host::set_theme().
#pragma once

#include "imgui.h"

namespace pad2link::ui {

struct Palette {
    ImU32 page;      // the background
    ImU32 panel;     // the navigation column, a title bar
    ImU32 hover;
    ImU32 line;      // the controller drawing's thin lines
    ImU32 ink;       // the controller drawing's outline, buttons and emblem
    ImU32 lit;       // a pressed button, a switch that is on, the accent
    ImU32 track;     // a switch that is off, a bar's empty part
    ImU32 text;
    ImU32 text_dim;
    ImU32 text_lit;  // titles
    ImU32 good;      // a step done
    ImU32 on_lit;    // text and marks on the accent (a switch's knob, a pressed row)
    bool light;
};

inline constexpr Palette kDarkPalette{
    IM_COL32(0x0D, 0x13, 0x1B, 0xFF), IM_COL32(0x12, 0x19, 0x23, 0xFF), IM_COL32(0x1A, 0x23, 0x30, 0xFF),
    IM_COL32(0x67, 0x70, 0x7B, 0xFF), IM_COL32(0xE2, 0xE6, 0xEA, 0xFF), IM_COL32(0x3A, 0x7B, 0xD5, 0xFF),
    IM_COL32(0x2A, 0x33, 0x40, 0xFF), IM_COL32(0xDC, 0xE1, 0xE8, 0xFF), IM_COL32(0x9A, 0xA3, 0xAE, 0xFF),
    IM_COL32(0xF2, 0xF5, 0xF9, 0xFF), IM_COL32(0x5F, 0xBF, 0x8A, 0xFF), IM_COL32(0xF2, 0xF5, 0xF9, 0xFF), false,
};

inline constexpr Palette kLightPalette{
    IM_COL32(0xF4, 0xF6, 0xF9, 0xFF), IM_COL32(0xE7, 0xEB, 0xF1, 0xFF), IM_COL32(0xDA, 0xE0, 0xE8, 0xFF),
    IM_COL32(0xA4, 0xAD, 0xB8, 0xFF), IM_COL32(0x2B, 0x34, 0x40, 0xFF), IM_COL32(0x2F, 0x6F, 0xC6, 0xFF),
    IM_COL32(0xCB, 0xD3, 0xDD, 0xFF), IM_COL32(0x1F, 0x29, 0x33, 0xFF), IM_COL32(0x5B, 0x66, 0x72, 0xFF),
    IM_COL32(0x0B, 0x12, 0x1A, 0xFF), IM_COL32(0x2E, 0x9E, 0x62, 0xFF), IM_COL32(0xFF, 0xFF, 0xFF, 0xFF), true,
};

// The palette in use (the dark one until ui_host::set_theme() decides otherwise).
inline const Palette*& current_palette() {
    static const Palette* current = &kDarkPalette;
    return current;
}
inline const Palette& palette() { return *current_palette(); }

}  // namespace pad2link::ui
