// User-facing texts of the daemon, in French or English after the Windows display language.
#pragma once

namespace pad2link::daemon {

struct Strings {
    const wchar_t* app = L"Pad2Link";
    const wchar_t* starting;
    const wchar_t* scanning;
    const wchar_t* connected;
    const wchar_t* connected_usb;
    const wchar_t* not_attached;
    const wchar_t* battery;            // followed by a percentage
    const wchar_t* charging;
    const wchar_t* headset_playing;
    const wchar_t* microphone_on;
    const wchar_t* stopped;
    const wchar_t* low_battery_title;
    const wchar_t* low_battery_text;   // followed by a percentage
    const wchar_t* menu_open;
    const wchar_t* menu_autostart;
    const wchar_t* menu_audio_switch;
    const wchar_t* menu_headset_ready;
    const wchar_t* menu_logs;
    const wchar_t* menu_quit;
    const wchar_t* update_title;
    const wchar_t* update_text;  // followed by the version, then update_text_end
    const wchar_t* update_text_end;
};

inline const Strings kFrench{
    L"Pad2Link",
    L"Démarrage…",
    L"En attente de la manette : appuie sur un bouton",
    L"Manette connectée en Bluetooth",
    L"Manette branchée en USB",
    L"Manette virtuelle pas encore visible par Windows",
    L"Batterie ~",
    L" (en charge)",
    L"Casque : son en cours",
    L"Micro : en cours d'utilisation",
    L"Bluetooth indisponible",
    L"Batterie faible",
    L"Il reste environ ",
    L"Ouvrir Pad2Link",
    L"Démarrer avec Windows",
    L"Son sur la manette quand un casque y est branché",
    L"Garder la sortie casque prête (son instantané)",
    L"Ouvrir le dossier des journaux",
    L"Quitter Pad2Link",
    L"Mise à jour de Pad2Link",
    L"La version ",
    L" est disponible : clique pour la voir.",
};

inline const Strings kEnglish{
    L"Pad2Link",
    L"Starting…",
    L"Waiting for the controller: press a button",
    L"Controller connected over Bluetooth",
    L"Controller plugged in over USB",
    L"Virtual controller not visible to Windows yet",
    L"Battery ~",
    L" (charging)",
    L"Headset: playing",
    L"Microphone: in use",
    L"Bluetooth unavailable",
    L"Battery low",
    L"About ",
    L"Open Pad2Link",
    L"Start with Windows",
    L"Sound on the controller when a headset is plugged in",
    L"Keep the headset output ready (instant sound)",
    L"Open the log folder",
    L"Quit Pad2Link",
    L"Pad2Link update",
    L"Version ",
    L" is available: click to see it.",
};

}  // namespace pad2link::daemon
