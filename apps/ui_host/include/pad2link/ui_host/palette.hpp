// The palette of Pad2Link's windows (Steam's controller screen), shared by the window and the
// installer.
#pragma once

#include "imgui.h"

namespace pad2link::ui {

inline constexpr ImU32 kPage = IM_COL32(0x0D, 0x13, 0x1B, 0xFF);
inline constexpr ImU32 kPanel = IM_COL32(0x12, 0x19, 0x23, 0xFF);   // the navigation column, a title bar
inline constexpr ImU32 kHover = IM_COL32(0x1A, 0x23, 0x30, 0xFF);
inline constexpr ImU32 kLine = IM_COL32(0x67, 0x70, 0x7B, 0xFF);
inline constexpr ImU32 kLit = IM_COL32(0x3A, 0x7B, 0xD5, 0xFF);
inline constexpr ImU32 kTrack = IM_COL32(0x2A, 0x33, 0x40, 0xFF);   // a switch that is off
inline constexpr ImU32 kText = IM_COL32(0xDC, 0xE1, 0xE8, 0xFF);
inline constexpr ImU32 kTextDim = IM_COL32(0x9A, 0xA3, 0xAE, 0xFF);
inline constexpr ImU32 kTextLit = IM_COL32(0xF2, 0xF5, 0xF9, 0xFF);
inline constexpr ImU32 kGood = IM_COL32(0x5F, 0xBF, 0x8A, 0xFF);    // a step done

}  // namespace pad2link::ui
