// What every page of the window draws with: the shared palette and widgets (ui_host), the page's
// context and its title.
#pragma once

#include "imgui.h"
#include "pad2link/ui_host/palette.hpp"
#include "pad2link/ui_host/widgets.hpp"

namespace pad2link::ui {

class DaemonLink;
struct Strings;

struct PageContext {
    const Strings& text;
    bool french = false;
    float scale = 1.0f;          // the monitor's DPI scale
    ImFont* title_font = nullptr;
    DaemonLink& link;
    bool screenshot = false;     // PAD2LINK_SCREENSHOT: the controller's identifiers hidden
};

// The page's title, in the title font.
void page_title(const PageContext& c, const char* title);

}  // namespace pad2link::ui
