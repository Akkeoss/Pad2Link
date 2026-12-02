# Journal des versions / Changelog

Une section par version, en français puis en anglais. Le texte d'une section devient les notes de
la release sur GitHub et s'affiche tel quel dans la fenêtre de mise à jour de Pad2Link : du texte
simple, des listes avec « - », pas de titres ni de liens dans une section. `tools/release.sh`
refuse une version sans sa section (voir [docs/RELEASE.md](docs/RELEASE.md)).

One section per version, in French then English. A section's text becomes the release notes on
GitHub and is shown as is in Pad2Link's update dialog: plain text, "-" lists, no headings or links
inside a section.

## 1.0.0 (2026-11-28)

Première version publique. Pad2Link rend la manette Pro de la Nintendo Switch 2 compatible avec Windows, en Bluetooth comme en USB : boutons, gyroscope, vibrations, casque et micro.

- Un installeur pour ton compte, sans droits administrateur ; usbip-win2 installé avec le strict nécessaire.
- L'appairage depuis la fenêtre, et la liaison rapide à 7,5 ms pour le casque et le micro en Bluetooth.
- Casque et micro branchés sur la manette : Windows bascule tout seul, volume limité à 70 %.
- Une fenêtre en français et en anglais : Manette, Tester les entrées, Audio, Diagnostic, Préférences.
- Des mises à jour en ligne vérifiées (SHA-256), en un clic ou automatiques.

L'installeur n'est pas encore signé : si Windows SmartScreen avertit, clique sur « Informations complémentaires », puis « Exécuter quand même ».

First public release. Pad2Link brings the Nintendo Switch 2 Pro Controller to Windows, over Bluetooth or USB: buttons, gyro, rumble, headset and microphone.

- An installer for your account, without administrator rights; usbip-win2 installed with the bare minimum.
- Pairing from the window, and the fast link at 7.5 ms for the headset and microphone over Bluetooth.
- A headset and microphone plugged into the controller: Windows switches by itself, volume capped at 70 %.
- A window in English and French: Controller, Test inputs, Audio, Diagnostics, Preferences.
- Online updates, checked (SHA-256), in one click or automatic.

The installer is not signed yet: if Windows SmartScreen warns, click "More info", then "Run anyway".
