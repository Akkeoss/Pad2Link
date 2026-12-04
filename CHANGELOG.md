# Journal des versions / Changelog

Une section par version : une ligne « FR » puis le texte en français, une ligne « EN » puis le
texte en anglais. Le texte d'une section devient les notes de la release sur GitHub et s'affiche
tel quel dans la fenêtre de mise à jour de Pad2Link : du texte simple, des listes avec « - », pas
de titres ni de liens dans une section. `tools/release.sh` refuse une version sans sa section (voir
[docs/RELEASE.md](docs/RELEASE.md)).

One section per version: an "FR" line then the French text, an "EN" line then the English text.
A section's text becomes the release notes on GitHub and is shown as is in Pad2Link's update
dialog: plain text, "-" lists, no headings or links inside a section.

## 1.1.0 (2026-12-04)

FR

Une version « confort », avec plusieurs réglages demandés.

- Thème clair, en plus du sombre : par défaut, la fenêtre suit le thème de Windows, même quand il change.
- Numéro de joueur au choix (1 à 8), affiché par les LED de la manette.
- Extinction automatique de la manette en Bluetooth quand personne ne s'en sert (15 minutes par défaut, réglable), pour économiser sa batterie. Elle reste allumée pendant l'utilisation du casque ou du micro.
- Traînée des sticks sur la page « Tester les entrées », pour voir leur course et leur dérive.
- La recherche des mises à jour peut être désactivée.
- Le B du dessin de la manette, redessiné, et les Préférences sur deux colonnes.

EN

A "comfort" release, with several requested settings.

- A light theme besides the dark one: by default, the window follows Windows' theme, even when it changes.
- A player number of your choice (1 to 8), shown by the controller's LEDs.
- The controller switches itself off over Bluetooth when nobody uses it (after 15 minutes by default, adjustable), to save its battery. It stays on while the headset or the microphone is in use.
- The sticks leave a trail on the "Test inputs" page, to see their reach and drift.
- The update checks can be turned off.
- The B on the controller drawing, redrawn, and Preferences in two columns.

## 1.0.1 (2026-12-04)

FR

Une version d'entretien, plus légère et plus économe.

- La fenêtre ne se redessine plus que quand quelque chose change : presque plus de processeur utilisé quand elle reste ouverte.
- Des programmes plus légers, et la désinstallation ne garde plus qu'un petit fichier de 2 Mo au lieu d'une copie complète de l'installeur.
- En cas de plantage, Pad2Link écrit un fichier de diagnostic dans le dossier des journaux, pour aider à trouver la cause.
- Première version compilée et publiée directement par GitHub.

EN

A maintenance release, lighter and thriftier.

- The window only redraws when something changes: almost no processor time while it stays open.
- Lighter programs, and the uninstallation now keeps a small 2 MB file instead of a whole copy of the installer.
- If it crashes, Pad2Link writes a diagnostic file into the log folder, to help find the cause.
- First version built and published by GitHub itself.

## 1.0.0 (2026-11-28)

FR

Première version publique. Pad2Link rend la manette Pro de la Nintendo Switch 2 compatible avec Windows, en Bluetooth comme en USB : boutons, gyroscope, vibrations, casque et micro.

- Un installeur pour ton compte, sans droits administrateur ; usbip-win2 installé avec le strict nécessaire.
- L'appairage depuis la fenêtre, et la liaison rapide à 7,5 ms pour le casque et le micro en Bluetooth.
- Casque et micro branchés sur la manette : Windows bascule tout seul, volume limité à 70 %.
- Une fenêtre en français et en anglais : Manette, Tester les entrées, Audio, Diagnostic, Préférences.
- Des mises à jour en ligne vérifiées (SHA-256), en un clic ou automatiques.

L'installeur n'est pas encore signé : si Windows SmartScreen avertit, clique sur « Informations complémentaires », puis « Exécuter quand même ».

EN

First public release. Pad2Link brings the Nintendo Switch 2 Pro Controller to Windows, over Bluetooth or USB: buttons, gyro, rumble, headset and microphone.

- An installer for your account, without administrator rights; usbip-win2 installed with the bare minimum.
- Pairing from the window, and the fast link at 7.5 ms for the headset and microphone over Bluetooth.
- A headset and microphone plugged into the controller: Windows switches by itself, volume capped at 70 %.
- A window in English and French: Controller, Test inputs, Audio, Diagnostics, Preferences.
- Online updates, checked (SHA-256), in one click or automatic.

The installer is not signed yet: if Windows SmartScreen warns, click "More info", then "Run anyway".
