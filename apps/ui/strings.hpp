// User-facing texts of the window, in French or English after the Windows display language
// (UTF-8: the sources are compiled with /utf-8).
#pragma once

namespace pad2link::ui {

struct Strings {
    const char* controller;
    const char* bluetooth;
    const char* usb;
    const char* not_connected;
    const char* battery;   // followed by a percentage
    const char* charging;
    const char* top;       // the buttons on the top edge
    const char* back;      // the buttons on the back
    const char* left_stick;
    const char* right_stick;
    const char* no_daemon;
    const char* waiting;   // the daemon runs, no controller yet
    const char* no_input;  // connected, no input states (an older daemon?)
};

inline const Strings kFrench{
    "Nintendo Switch 2 Pro Controller",
    "Bluetooth",
    "USB",
    "Non connectée",
    "Batterie ~",
    " (en charge)",
    "Dessus",
    "Dos",
    "Stick gauche",
    "Stick droit",
    "Pad2Link ne tourne pas en arrière-plan : lance-le (icône de la zone de notification).",
    "En attente de la manette : appuie sur un bouton.",
    "Les entrées n'arrivent pas : redémarre Pad2Link.",
};

inline const Strings kEnglish{
    "Nintendo Switch 2 Pro Controller",
    "Bluetooth",
    "USB",
    "Not connected",
    "Battery ~",
    " (charging)",
    "Top",
    "Back",
    "Left stick",
    "Right stick",
    "Pad2Link is not running in the background: start it (notification area icon).",
    "Waiting for the controller: press a button.",
    "No input arrives: restart Pad2Link.",
};

}  // namespace pad2link::ui
