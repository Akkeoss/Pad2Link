// The window's pages, drawn in the content area next to the navigation.
#pragma once

#include "theme.hpp"

namespace pad2link::ui {

class AudioCheck;
class ControllerView;

// The controller: its information sheet, Identify and Switch off.
void draw_controller_page(PageContext& c);

// Test the inputs: the controller from the front, the top and back buttons as chips, the sticks.
void draw_test_page(PageContext& c, const ControllerView& view);

// Audio: the jack, where Windows plays, a tone in the controller's headset and its volume, the
// microphone's level.
void draw_audio_page(PageContext& c, AudioCheck& audio);

// Preferences: the daemon's settings, each with what it does and what it costs.
void draw_preferences_page(PageContext& c);

// Diagnostic: the link, usbip-win2 and the virtual controller, the input path's latency, Steam's
// commands, the microphone; copied for a problem report.
void draw_diagnostic_page(PageContext& c);

// The update dialog, over any page, when the daemon found a newer release (not put off).
void draw_update_dialog(PageContext& c);

// The daemon's log folder in Explorer (%LOCALAPPDATA%\Pad2Link\logs).
void open_log_folder();

// About: the version, the project's links, a report to copy, credits and notices.
void draw_about_page(PageContext& c);

}  // namespace pad2link::ui
