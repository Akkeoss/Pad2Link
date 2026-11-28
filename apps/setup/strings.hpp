// The setup's texts, in French when Windows is, in English otherwise.
#pragma once

namespace pad2link::setup {

struct Text {
    const wchar_t* title_install;
    const wchar_t* title_uninstall;
    const wchar_t* title_update;
    const char* tagline;
    const char* install;
    const char* update;
    const char* reinstall;
    const char* autostart;
    const char* footer;        // usbip-win2 still to install
    const char* footer_ready;  // usbip-win2 already there
    const char* licence;
    const char* installing;
    const char* installing_sub;
    const char* installing_sub_ready;
    const char* step_files;
    const char* step_shortcut;
    const char* step_usbip;
    const char* step_usbip_present;
    const char* step_usbip_missing;
    const char* step_launch;
    const char* updating;
    const char* step_update_files;
    const char* cancel;
    const char* close;
    const char* failed;  // followed by the reason
    const char* uninstall_question;
    const char* uninstall_text;
    const char* remove_data;
    const char* remove_usbip;
    const char* remove_usbip_note;
    const char* step_remove_usbip;
    const char* uninstall;
    const char* uninstalling;
    const char* step_stop;
    const char* step_fast_link;
    const char* step_entries;
    const char* step_remove;
    const char* step_data;
    const char* uninstalled;
    const char* restart;
    const char* fast_link_kept;
    const char* restart_usbip;
};

inline const Text kFrench{
    L"Installer Pad2Link",
    L"Désinstaller Pad2Link",
    L"Mise à jour de Pad2Link",
    "La manette Pro de la Switch 2 sur Windows, en Bluetooth comme en USB.",
    "Installer",
    "Mettre à jour",
    "Réinstaller",
    "Démarrer avec Windows",
    "Installé pour toi, sans droits administrateur. usbip-win2 (pilote signé) s'installe ensuite pour le Bluetooth.",
    "Installé pour toi, sans droits administrateur. usbip-win2 est déjà installé.",
    "Licence MIT",
    "Installation de Pad2Link",
    "Quelques secondes ; usbip-win2 demande l'autorisation de Windows.",
    "Quelques secondes.",
    "Fichiers copiés",
    "Raccourci et démarrage avec Windows",
    "usbip-win2, pilote signé (autorisation de Windows)",
    "usbip-win2 déjà installé",
    "usbip-win2 non installé : le Bluetooth en a besoin (github.com/vadimgrn/usbip-win2)",
    "Lancement de Pad2Link",
    "Mise à jour de Pad2Link",
    "Fichiers mis à jour",
    "Annuler",
    "Fermer",
    "L'installation n'a pas abouti : ",
    "Désinstaller Pad2Link ?",
    "Pad2Link, son raccourci et son démarrage avec Windows seront retirés, ainsi que la liaison rapide si elle "
    "est active.",
    "Supprimer aussi mes réglages et mes journaux",
    "Désinstaller aussi usbip-win2",
    "Pad2Link s'en sert pour le Bluetooth ; d'autres logiciels peuvent aussi l'utiliser. Retiré à la fin, avec "
    "l'autorisation de Windows ; les appareils USB (souris, adaptateur Bluetooth) peuvent se couper une seconde.",
    "usbip-win2 désinstallé (autorisation de Windows)",
    "Désinstaller",
    "Désinstallation de Pad2Link",
    "Pad2Link fermé",
    "Liaison rapide retirée (autorisation de Windows)",
    "Raccourci, démarrage avec Windows et entrée des applications retirés",
    "Fichiers supprimés",
    "Réglages et journaux supprimés",
    "Pad2Link est désinstallé.",
    "Redémarre Windows pour finir de retirer la liaison rapide.",
    "La liaison rapide n'a pas été retirée (autorisation refusée) : réinstalle Pad2Link pour la désactiver.",
    "Redémarre Windows quand tu peux pour terminer l'installation d'usbip-win2.",
};

inline const Text kEnglish{
    L"Pad2Link Setup",
    L"Uninstall Pad2Link",
    L"Pad2Link update",
    "The Switch 2 Pro Controller on Windows, over Bluetooth or USB.",
    "Install",
    "Update",
    "Reinstall",
    "Start with Windows",
    "Installed for you, without administrator rights. usbip-win2 (a signed driver) is installed next, for Bluetooth.",
    "Installed for you, without administrator rights. usbip-win2 is already installed.",
    "MIT licence",
    "Installing Pad2Link",
    "A few seconds; usbip-win2 asks for Windows' permission.",
    "A few seconds.",
    "Files copied",
    "Shortcut and start with Windows",
    "usbip-win2, a signed driver (Windows' permission)",
    "usbip-win2 already installed",
    "usbip-win2 not installed: Bluetooth needs it (github.com/vadimgrn/usbip-win2)",
    "Starting Pad2Link",
    "Updating Pad2Link",
    "Files updated",
    "Cancel",
    "Close",
    "Setup did not complete: ",
    "Uninstall Pad2Link?",
    "Pad2Link, its shortcut and its start with Windows will be removed, and the fast link if it is enabled.",
    "Also remove my settings and logs",
    "Also uninstall usbip-win2",
    "Pad2Link uses it for Bluetooth; other software may use it too. Removed at the end, with Windows' permission; "
    "USB devices (mouse, Bluetooth adapter) may drop for a second.",
    "usbip-win2 uninstalled (Windows' permission)",
    "Uninstall",
    "Uninstalling Pad2Link",
    "Pad2Link closed",
    "Fast link removed (Windows' permission)",
    "Shortcut, start with Windows and installed apps entry removed",
    "Files removed",
    "Settings and logs removed",
    "Pad2Link is uninstalled.",
    "Restart Windows to finish removing the fast link.",
    "The fast link was not removed (permission refused): reinstall Pad2Link to disable it.",
    "Restart Windows when you can to finish installing usbip-win2.",
};

}  // namespace pad2link::setup
