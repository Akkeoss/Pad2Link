// User-facing texts of the window, in French or English after the Windows display language
// (UTF-8: the sources are compiled with /utf-8). The option texts follow docs/OPTIONS.md and
// docs/OPTIONS.en.md: change them together.
#pragma once

namespace pad2link::ui {

struct Strings {
    // Navigation
    const char* nav_controller;
    const char* nav_test;
    const char* nav_audio;
    const char* nav_diagnostic;
    const char* nav_preferences;
    const char* nav_about;
    // Test the inputs
    const char* controller;
    const char* bluetooth;
    const char* usb;
    const char* not_connected;
    const char* battery;   // followed by a percentage
    const char* charging;
    const char* left_stick;
    const char* right_stick;
    const char* gyro;      // followed by the rates around x, y, z in degrees per second
    const char* accel;     // followed by x, y, z in g
    const char* no_daemon;
    const char* waiting;   // the daemon runs, no controller yet
    const char* no_input;  // connected, no input states (an older daemon?)
    const char* rate;      // "~125 Hz", then the jitter
    const char* jitter;
    const char* test_rumble;
    const char* test_rumble_text;
    const char* copy_inputs;
    const char* buttons;   // in the copied inputs: the pressed buttons
    const char* none;
    const char* pressed;
    // Controller
    const char* info_link;
    const char* info_address;
    const char* info_firmware;
    const char* info_dsp;
    const char* info_bt_patch;
    const char* info_type;
    const char* info_serial;
    const char* info_battery;
    const char* info_jack;
    const char* info_calibration;
    const char* jack_none;
    const char* jack_headphones;
    const char* jack_headset;
    const char* calibration_factory;
    const char* calibration_user;
    const char* left;
    const char* right;
    const char* show;
    const char* hide;
    const char* unknown;
    const char* identify;
    const char* identify_text;
    const char* power_off;
    const char* power_off_text;
    const char* power_off_usb;
    const char* pairing;  // the section's title and the sheet's row
    const char* host_this_pc;
    const char* host_other;
    const char* host_none;
    const char* pair;
    const char* pairing_text;
    const char* pairing_other;
    const char* pairing_this_pc;
    const char* pairing_waiting;
    const char* pairing_waiting_text;
    const char* cancel;
    const char* pairing_failed;
    const char* pairing_expired;
    const char* pairing_usb;
    const char* fast_link;  // the section's title
    const char* fast_link_active;
    const char* fast_link_available;
    const char* fast_link_restart;
    const char* fast_link_applying;
    const char* fast_link_outdated;
    const char* fast_link_removed;
    const char* fast_link_working;
    const char* fast_link_cancelled;
    const char* fast_link_failed;  // followed by the reason
    const char* fast_link_enable;
    const char* fast_link_update;
    const char* fast_link_disable;
    // Audio
    const char* audio;  // the page's title
    const char* windows_output;
    const char* output_controller;
    const char* output_user;
    const char* headset;
    const char* test_sound;
    const char* test_sound_text;
    const char* tone_left;
    const char* tone_right;
    const char* volume;
    const char* microphone;
    const char* test_microphone;
    const char* stop_microphone;
    const char* microphone_text;
    const char* plug_headset;
    const char* no_microphone;
    const char* no_endpoint;
    // Preferences
    const char* preferences;
    const char* language_title;
    const char* language_text;
    const char* language_auto;  // followed by the language Windows uses, in brackets
    const char* theme_title;
    const char* theme_text;
    const char* theme_auto;  // followed by the theme Windows uses, in brackets
    const char* theme_dark;
    const char* theme_light;
    const char* player_title;
    const char* player_text;
    const char* player_label;  // followed by the number
    const char* auto_off_title;
    const char* auto_off_text;
    const char* auto_off_after;  // followed by a duration
    const char* auto_off_never;
    const char* more;
    const char* less;
    const char* audio_title;
    const char* audio_text;
    const char* audio_details;
    const char* ready_title;
    const char* ready_text;
    const char* ready_details;
    const char* autostart_title;
    const char* autostart_text;
    const char* check_updates_title;
    const char* check_updates_text;
    const char* auto_update_title;
    const char* auto_update_text;
    const char* logs_title;
    const char* logs_text;
    const char* logs_button;
    const char* settings_file;
    // About
    const char* about_tagline;
    const char* link_project;
    const char* link_issues;
    const char* link_releases;
    const char* links_later;
    const char* copy_report;
    const char* copy_report_text;
    const char* copied;
    const char* report_controller;  // labels of the copied report
    const char* report_link;
    const char* report_calibration;
    const char* credits_title;
    const char* credits_research;
    const char* credits_software;
    const char* license;
    const char* trademark;
    // Diagnostic (values with %s get localised numbers)
    const char* diagnostic;  // the page's title
    const char* diag_rate;
    const char* diag_rate_value;  // "%s Hz, jitter %s ms"
    const char* diag_interval;
    const char* diag_latency;
    const char* diag_latency_value;  // median, 99 %, max
    const char* diag_latency_text;
    const char* diag_virtual;
    const char* diag_attached;
    const char* diag_detached;
    const char* diag_usbip_missing;
    const char* diag_report;
    const char* diag_commands;
    const char* diag_commands_value;  // forwarded, cache, local, blocked, unanswered
    const char* diag_headset;
    const char* diag_microphone_value;  // packets, lost halves
    const char* diag_on;
    const char* diag_off;
    const char* diag_steam_running;
    const char* diag_steam_closed;
    const char* copy_diagnostic;
    const char* diag_text;
    // Online updates (the dialog, the About page)
    const char* update_title;      // "Pad2Link " + version + update_title_end
    const char* update_title_end;
    const char* update_have;       // + the running version + " · " + megabytes + update_size
    const char* update_size;
    const char* update_news;
    const char* update_github;
    const char* update_auto;
    const char* update_now;
    const char* update_later;
    const char* update_note;
    const char* update_downloading;  // followed by the percentage
    const char* update_installing;
    const char* update_failed;       // followed by the reason
    const char* update_retry;
    const char* up_to_date;
    const char* check_updates;
    const char* checking_updates;
};

inline const Strings kFrench{
    "Manette",
    "Tester les entrées",
    "Audio",
    "Diagnostic",
    "Préférences",
    "À propos",
    "Nintendo Switch 2 Pro Controller",
    "Bluetooth",
    "USB",
    "Non connectée",
    "Batterie ~",
    " (en charge)",
    "Stick gauche",
    "Stick droit",
    "Gyroscope",
    "Accéléromètre",
    "Pad2Link ne tourne pas en arrière-plan : lance-le (icône de la zone de notification).",
    "En attente de la manette : appuie sur un bouton.",
    "Les entrées n'arrivent pas : redémarre Pad2Link.",
    "Fréquence",
    "gigue",
    "Tester les vibrations",
    "Le moteur gauche vibre, puis le droit.",
    "Copier dans le presse-papier",
    "Boutons",
    "aucun",
    "Appuyé",
    "Connexion",
    "Adresse Bluetooth",
    "Firmware",
    "DSP audio",
    "Patch Bluetooth",
    "Type",
    "Numéro de série",
    "Batterie",
    "Prise jack",
    "Calibration des sticks",
    "Rien de branché",
    "Casque sans micro",
    "Casque avec micro",
    "usine",
    "personnalisée",
    "gauche",
    "droit",
    "Afficher",
    "Masquer",
    "inconnu",
    "Identifier",
    "La manette vibre trois fois et ses LED clignotent, pour la reconnaître.",
    "Éteindre la manette",
    "Un appui sur un bouton la rallume.",
    "Branchée par câble, la manette reste allumée.",
    "Appairage",
    "ce PC",
    "un autre appareil",
    "aucun",
    "Appairer avec ce PC",
    "Appuie ensuite sur le bouton SYNC, sur le dessus de la manette. Elle ne garde qu'un appareil : une "
    "console avec laquelle elle était appairée devra l'appairer de nouveau.",
    "Cette manette est appairée avec un autre appareil (une console ?) : un appui sur un bouton la reconnecte "
    "à lui. L'appairer avec ce PC le remplace, et la console devra l'appairer de nouveau.",
    "Cette manette est appairée avec ce PC : un appui sur n'importe quel bouton la reconnecte.",
    "Appuie sur le bouton SYNC, sur le dessus de la manette…",
    "Une manette déjà connectée est appairée tout de suite. L'attente dure trois minutes.",
    "Annuler",
    "L'appairage n'a pas abouti : réessaie, la manette près du PC.",
    "Aucune manette n'est arrivée en mode SYNC : réessaie.",
    "L'appairage Bluetooth se fait câble débranché.",
    "Liaison rapide",
    "Active : la manette et le PC échangent toutes les 7,5 ms.",
    "La liaison rapide fait passer la manette à 7,5 ms au lieu de 15 ms : le son du casque et le micro en "
    "Bluetooth en ont besoin. Windows enregistre la manette comme un appareil appairé (droits administrateur), "
    "puis il faut redémarrer une fois.",
    "Redémarre Windows pour appliquer le changement.",
    "Windows applique la liaison rapide : la connexion passe à 7,5 ms dans quelques secondes (sinon, éteins la "
    "manette puis rallume-la).",
    "La manette a été réappairée : Windows garde l'ancienne clé. Mets la liaison rapide à jour (droits "
    "administrateur, puis redémarrage), sinon la manette risque de ne plus se connecter.",
    "Liaison rapide retirée : redémarre Windows pour revenir à la liaison normale.",
    "Windows demande l'autorisation…",
    "Autorisation refusée : rien n'a changé.",
    "Échec : ",
    "Activer la liaison rapide",
    "Mettre à jour la liaison rapide",
    "Désactiver",
    "Audio",
    "Sortie de Windows",
    "Sur la manette",
    "Sur tes appareils",
    "Casque",
    "Tester le son",
    "Une tonalité à gauche, puis à droite, dans le casque branché sur la manette.",
    "À gauche…",
    "À droite…",
    "Volume",
    "Micro",
    "Tester le micro",
    "Arrêter",
    "Parle dans le micro du casque : la barre suit ta voix. En Bluetooth, la manette n'envoie le micro que pendant le "
    "test.",
    "Branche un casque sur la manette.",
    "Ce casque n'a pas de micro.",
    "Windows ne montre pas encore le casque de la manette.",
    "Préférences",
    "Langue",
    "La fenêtre et le menu de l'icône suivent ce choix.",
    "Langue de Windows",
    "Thème",
    "Les couleurs de la fenêtre. Le thème de Windows est suivi même quand il change.",
    "Thème de Windows",
    "Sombre",
    "Clair",
    "Numéro de joueur",
    "Les LED de la manette affichent ce numéro. Steam choisit le sien quand il utilise la manette.",
    "Joueur ",
    "Extinction automatique",
    "En Bluetooth, la manette s'éteint quand personne ne s'en sert, pour économiser sa batterie. Un appui sur un "
    "bouton la rallume. Elle reste allumée tant que le casque ou le micro sont utilisés.",
    "Après ",
    "Jamais",
    "En savoir plus",
    "Masquer les détails",
    "Son sur la manette quand un casque y est branché",
    "Quand tu branches un casque sur la manette, Windows passe sur son casque et son micro. Quand tu le "
    "retires, que tu éteins la manette ou que tu quittes Pad2Link, Windows revient sur tes appareils habituels.",
    "• Pad2Link retient tes appareils habituels, même d'une session à l'autre. Si tu changes de sortie à la main "
    "pendant que la manette est connectée sans casque, il retient ce nouveau choix.\n"
    "• Sans casque, Pad2Link empêche Windows de mettre la manette en sortie par défaut : le son n'irait nulle part.\n"
    "• Les trois usages de Windows suivent : sons généraux, multimédia et communications (Discord, Teams…).\n"
    "• À désactiver si tu préfères choisir toi-même la sortie dans les paramètres de son de Windows.",
    "Garder la sortie casque prête (son instantané)",
    "Tant qu'un casque est branché, les sons partent tout de suite, sans début coupé. Coût : un peu plus de "
    "batterie pour la manette.",
    "• Sans cette option, la sortie casque se met en veille quand rien ne joue, et la manette met environ une "
    "demi-seconde à rouvrir la prise jack : le début des sons courts (notifications, bruitages) est perdu.\n"
    "• Avec, Pad2Link garde la sortie active en lui envoyant du silence tant qu'un casque est branché. Sans "
    "casque, l'option ne fait rien.\n"
    "• À désactiver pour économiser la batterie si les débuts de sons coupés ne te gênent pas.",
    "Démarrer avec Windows",
    "Pad2Link se lance à l'ouverture de ta session : la manette est prête dès que tu appuies sur un bouton. Pas "
    "besoin de droits administrateur, le réglage est propre à ton compte.",
    "Rechercher les mises à jour",
    "Au démarrage puis une fois par jour, Pad2Link demande à GitHub la dernière version, sans rien envoyer sur toi. "
    "Désactivé, il ne regarde que quand tu le demandes, dans « À propos ».",
    "Installer les mises à jour automatiquement",
    "Quand une nouvelle version est trouvée, Pad2Link l'installe seul et redémarre en quelques secondes ; "
    "désactivé, il te la propose.",
    "Journaux",
    "Pad2Link y note ce qu'il fait : connexions, batterie faible, bascules audio, erreurs. Utile pour signaler un "
    "problème. Rien n'est envoyé.",
    "Ouvrir le dossier des journaux",
    "Les réglages sont enregistrés dans %APPDATA%\\Pad2Link\\settings.toml.",
    "Pad2Link rend la manette Pro de la Nintendo Switch 2 compatible avec Windows, en Bluetooth comme en USB : "
    "boutons, gyroscope, vibrations, casque et micro, tout fonctionne.",
    "Page du projet",
    "Signaler un problème",
    "Notes de version",
    "Les liens vers le projet arriveront avec sa publication.",
    "Copier les informations pour un rapport",
    "Versions de Pad2Link et de Windows, firmware et liaison de la manette. Jamais son numéro de série.",
    "Copié",
    "Manette",
    "Liaison",
    "Calibration des sticks",
    "Crédits",
    "Rétro-ingénierie : ndeadly, Nadeflore, SDL (Valve), BlueRetro, jony25, PicoSwitch2, switch2-pico, BetterJoy2.",
    "Logiciels : Dear ImGui, nanosvg, libopus, toml++, C++/WinRT, usbip-win2 ; police Ubuntu pour l'emblème.",
    "Logiciel libre sous licence MIT, créé par Akkeoss.",
    "Nintendo Switch est une marque de Nintendo. Pad2Link n'est ni affilié à Nintendo ni approuvé par Nintendo.",
    "Diagnostic",
    "Fréquence des rapports",
    "%s Hz, gigue %s ms",
    "Intervalle Bluetooth",
    "Latence logicielle",
    "médiane %s ms, 99 %% sous %s ms, max %s ms",
    "De la notification Bluetooth à la remise du rapport à Windows, sur les deux dernières secondes.",
    "Manette virtuelle",
    "attachée",
    "non attachée",
    "absent : la manette virtuelle ne peut pas être attachée en Bluetooth",
    "Rapport d'entrée",
    "Commandes de Steam",
    "%s relayées, %s depuis le cache, %s locales, %s bloquées, %s sans réponse",
    "Son du casque",
    "en cours (%s paquets, %s moitiés perdues)",
    "en cours",
    "arrêté",
    "lancé",
    "fermé",
    "Copier le diagnostic",
    "À joindre à un signalement de problème, avec le journal.",
    "Pad2Link ",
    " est disponible",
    "Tu as la ",
    " Mo à télécharger depuis GitHub",
    "NOUVEAUTÉS",
    "Voir sur GitHub",
    "Installer les mises à jour automatiquement",
    "Mettre à jour",
    "Plus tard",
    "Sans invite administrateur : Pad2Link se ferme, se met à jour et redémarre en quelques secondes.",
    "Téléchargement… ",
    "Installation : Pad2Link se ferme, puis redémarre.",
    "La mise à jour a échoué : ",
    "Réessayer",
    "Pad2Link est à jour.",
    "Rechercher une mise à jour",
    "Recherche d'une mise à jour…",
};

inline const Strings kEnglish{
    "Controller",
    "Test inputs",
    "Audio",
    "Diagnostics",
    "Preferences",
    "About",
    "Nintendo Switch 2 Pro Controller",
    "Bluetooth",
    "USB",
    "Not connected",
    "Battery ~",
    " (charging)",
    "Left stick",
    "Right stick",
    "Gyroscope",
    "Accelerometer",
    "Pad2Link is not running in the background: start it (notification area icon).",
    "Waiting for the controller: press a button.",
    "No input arrives: restart Pad2Link.",
    "Rate",
    "jitter",
    "Test the rumble",
    "The left motor vibrates, then the right one.",
    "Copy to clipboard",
    "Buttons",
    "none",
    "Pressed",
    "Connection",
    "Bluetooth address",
    "Firmware",
    "Audio DSP",
    "Bluetooth patch",
    "Type",
    "Serial number",
    "Battery",
    "Jack",
    "Stick calibration",
    "Nothing plugged in",
    "Headphones without a microphone",
    "Headset with a microphone",
    "factory",
    "custom",
    "left",
    "right",
    "Show",
    "Hide",
    "unknown",
    "Identify",
    "The controller vibrates three times and blinks its LEDs, so that you can tell which one it is.",
    "Switch the controller off",
    "Press a button to switch it on again.",
    "Plugged in by cable, the controller stays on.",
    "Pairing",
    "this PC",
    "another device",
    "none",
    "Pair with this PC",
    "Then press the SYNC button on top of the controller. It keeps one device only: a console it was "
    "paired with will have to pair it again.",
    "This controller is paired with another device (a console?): a button press reconnects it there. "
    "Pairing it with this PC replaces that device, and the console will have to pair it again.",
    "This controller is paired with this PC: any button reconnects it.",
    "Press the SYNC button on top of the controller…",
    "A controller already connected is paired at once. The wait lasts three minutes.",
    "Cancel",
    "Pairing did not complete: try again with the controller near the PC.",
    "No controller came in SYNC mode: try again.",
    "Bluetooth pairing is done with the cable unplugged.",
    "Fast link",
    "Active: the controller and the PC talk every 7.5 ms.",
    "The fast link brings the controller to 7.5 ms instead of 15 ms: the headset sound and the microphone "
    "need it over Bluetooth. Windows records the controller as a paired device (administrator rights), then "
    "one restart is needed.",
    "Restart Windows to apply the change.",
    "Windows is applying the fast link: the connection moves to 7.5 ms within seconds (otherwise, switch the "
    "controller off and on again).",
    "The controller was paired again: Windows keeps the old key. Update the fast link (administrator rights, "
    "then a restart), or the controller may no longer connect.",
    "Fast link removed: restart Windows to go back to the normal link.",
    "Windows asks for permission…",
    "Permission refused: nothing changed.",
    "Failed: ",
    "Enable the fast link",
    "Update the fast link",
    "Disable",
    "Audio",
    "Windows output",
    "On the controller",
    "On your devices",
    "Headset",
    "Test the sound",
    "A tone on the left, then on the right, in the headset plugged into the controller.",
    "Left…",
    "Right…",
    "Volume",
    "Microphone",
    "Test the microphone",
    "Stop",
    "Speak into the headset's microphone: the bar follows your voice. Over Bluetooth, the controller only sends the "
    "microphone during the test.",
    "Plug a headset into the controller.",
    "This headset has no microphone.",
    "Windows does not show the controller's headset yet.",
    "Preferences",
    "Language",
    "The window and the icon's menu follow this choice.",
    "Windows language",
    "Theme",
    "The window's colours. Windows' theme is followed even when it changes.",
    "Windows theme",
    "Dark",
    "Light",
    "Player number",
    "The controller's LEDs show this number. Steam picks its own when it uses the controller.",
    "Player ",
    "Automatic power-off",
    "Over Bluetooth, the controller switches off when nobody uses it, to save its battery. A button press switches "
    "it on again. It stays on while the headset or the microphone is in use.",
    "After ",
    "Never",
    "Learn more",
    "Hide the details",
    "Sound on the controller when a headset is plugged in",
    "When you plug a headset into the controller, Windows switches to its headphones and microphone. Unplug it, "
    "switch the controller off or quit Pad2Link, and Windows goes back to your usual devices.",
    "• Pad2Link remembers your usual devices, from one session to the next. If you pick another output yourself "
    "while the controller is connected without a headset, it remembers that choice.\n"
    "• Without a headset, Pad2Link keeps Windows from making the controller the default output: the sound would go "
    "nowhere.\n"
    "• All three Windows roles follow: general sounds, multimedia, and communications (Discord, Teams…).\n"
    "• Turn it off if you prefer to choose the output yourself in Windows' sound settings.",
    "Keep the headset output ready (instant sound)",
    "While a headset is plugged in, sounds play at once, in full. The cost: a little more battery for the "
    "controller.",
    "• Without this option, the headphone output goes to sleep when nothing plays, and the controller takes about "
    "half a second to reopen its jack: the start of short sounds (notifications, sound effects) is lost.\n"
    "• With it, Pad2Link keeps the output awake by sending it silence while a headset is plugged in. Without a "
    "headset, the option does nothing.\n"
    "• Turn it off to save battery if clipped sound starts do not bother you.",
    "Start with Windows",
    "Pad2Link starts when you sign in, so the controller is ready as soon as you press a button. No "
    "administrator rights needed: the setting belongs to your account.",
    "Look for updates",
    "When it starts, then once a day, Pad2Link asks GitHub for the latest version, sending nothing about you. Off, it "
    "only looks when you ask, in About.",
    "Install updates automatically",
    "When a new version is found, Pad2Link installs it by itself and starts again within seconds; off, it offers it "
    "to you.",
    "Logs",
    "Pad2Link records what it does there: connections, low battery, audio switches, errors. Useful when reporting "
    "a problem. Nothing is sent anywhere.",
    "Open the log folder",
    "Settings are saved in %APPDATA%\\Pad2Link\\settings.toml.",
    "Pad2Link brings the Nintendo Switch 2 Pro Controller to Windows, over Bluetooth or USB: buttons, gyro, "
    "rumble, headset and microphone all work.",
    "Project page",
    "Report a problem",
    "Release notes",
    "Links to the project will come with its publication.",
    "Copy the information for a report",
    "Pad2Link's and Windows' versions, the controller's firmware and link. Never its serial number.",
    "Copied",
    "Controller",
    "Link",
    "Stick calibration",
    "Credits",
    "Reverse engineering: ndeadly, Nadeflore, SDL (Valve), BlueRetro, jony25, PicoSwitch2, switch2-pico, BetterJoy2.",
    "Software: Dear ImGui, nanosvg, libopus, toml++, C++/WinRT, usbip-win2; the Ubuntu font for the emblem.",
    "Free software under the MIT licence, made by Akkeoss.",
    "Nintendo Switch is a trademark of Nintendo. Pad2Link is neither affiliated with nor endorsed by Nintendo.",
    "Diagnostics",
    "Report rate",
    "%s Hz, jitter %s ms",
    "Bluetooth interval",
    "Software latency",
    "median %s ms, 99 %% under %s ms, max %s ms",
    "From the Bluetooth notification to the report handed to Windows, over the last two seconds.",
    "Virtual controller",
    "attached",
    "not attached",
    "missing: the virtual controller cannot be attached over Bluetooth",
    "Input report",
    "Steam's commands",
    "%s forwarded, %s from the cache, %s local, %s blocked, %s unanswered",
    "Headset sound",
    "on (%s packets, %s halves lost)",
    "on",
    "off",
    "running",
    "not running",
    "Copy the diagnostics",
    "To attach to a problem report, with the log.",
    "Pad2Link ",
    " is available",
    "You have ",
    " MB to download from GitHub",
    "WHAT'S NEW",
    "See on GitHub",
    "Install updates automatically",
    "Update",
    "Later",
    "No administrator prompt: Pad2Link closes, updates and starts again in a few seconds.",
    "Downloading… ",
    "Installing: Pad2Link closes, then starts again.",
    "The update failed: ",
    "Try again",
    "Pad2Link is up to date.",
    "Check for updates",
    "Checking for updates…",
};

}  // namespace pad2link::ui
