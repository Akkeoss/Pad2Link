// The palette (Steam's controller screen) and the small widgets the pages share.
#pragma once

#include "imgui.h"

namespace pad2link::ui {

class DaemonLink;
struct Strings;

inline constexpr ImU32 kPage = IM_COL32(0x0D, 0x13, 0x1B, 0xFF);
inline constexpr ImU32 kPanel = IM_COL32(0x12, 0x19, 0x23, 0xFF);   // the navigation column
inline constexpr ImU32 kHover = IM_COL32(0x1A, 0x23, 0x30, 0xFF);
inline constexpr ImU32 kLine = IM_COL32(0x67, 0x70, 0x7B, 0xFF);
inline constexpr ImU32 kLit = IM_COL32(0x3A, 0x7B, 0xD5, 0xFF);
inline constexpr ImU32 kTrack = IM_COL32(0x2A, 0x33, 0x40, 0xFF);   // a switch that is off
inline constexpr ImU32 kText = IM_COL32(0xDC, 0xE1, 0xE8, 0xFF);
inline constexpr ImU32 kTextDim = IM_COL32(0x9A, 0xA3, 0xAE, 0xFF);
inline constexpr ImU32 kTextLit = IM_COL32(0xF2, 0xF5, 0xF9, 0xFF);

// What every page draws with.
struct PageContext {
    const Strings& text;
    bool french = false;
    float scale = 1.0f;          // the monitor's DPI scale
    ImFont* title_font = nullptr;
    DaemonLink& link;
};

// The page's title, in the title font.
void page_title(const PageContext& c, const char* title);

// An on/off switch at the cursor. True when it was clicked (never when disabled).
bool toggle(const char* id, bool on, bool enabled, float scale);

// A named button state: outlined, filled when lit.
void chip(ImDrawList* list, ImVec2 at, ImVec2 size, const char* label, bool lit, float scale);

// A button in the page's colours (sized to its label by default). True when clicked (never when
// disabled).
bool button(const char* label, bool enabled = true, ImVec2 size = ImVec2(0, 0));

// Dim text that wraps at the content's right edge.
void help_text(const char* text);

}  // namespace pad2link::ui
