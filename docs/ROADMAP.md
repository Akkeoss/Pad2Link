# Feuille de route

## Ce qui fonctionne

- **Bluetooth LE** : connexion, appairage Nintendo, reconnexion par un simple bouton. La manette
  apparaît à Windows comme si elle était branchée en USB, par une manette USB virtuelle
  ([usbip-win2](https://github.com/vadimgrn/usbip-win2)) : Windows, DirectInput, les jeux SDL et
  Steam la prennent pour la vraie (VID `057E`, PID `2069`).
- **USB** : la manette branchée est utilisée directement. Brancher le câble pendant une session
  Bluetooth fait passer la manette en USB, sans doublon.
- **Entrées** : tous les boutons (dont GL, GR et C), sticks calibrés avec la calibration de la
  manette, gyroscope et accéléromètre, vibrations, batterie, LED du joueur.
- **Audio** : casque et micro branchés sur la manette, en USB comme en Bluetooth. Windows bascule
  tout seul sur le casque de la manette quand on le branche, avec un volume ramené à 70 % au plus.
- **Latence logicielle** : de la notification Bluetooth à la remise du rapport à Windows, 99 % des
  rapports passent en moins de 0,3 ms (mesure affichée dans la page Diagnostic).
- **Application** : une icône dans la zone de notification (batterie, état, menu) et une fenêtre
  en français et en anglais : Manette, Tester les entrées, Audio, Diagnostic, Préférences, À propos.
- **Appairage depuis la fenêtre**, avec un avertissement quand il remplace celui d'une console (la
  manette ne garde qu'un seul appareil).
- **Liaison rapide** (7,5 ms au lieu de 15 ms, nécessaire au son du casque et au micro en
  Bluetooth) : Windows enregistre la manette comme un appareil appairé, avec la clé de
  l'appairage Nintendo, après l'invite d'élévation et un redémarrage. Pad2Link la met à jour quand
  la manette est appairée de nouveau.

## Avant la version 1.0

- **Installeur** : Pad2Link et usbip-win2 en une seule installation, démarrage avec Windows.
- **Mise à jour en ligne** : le daemon propose les nouvelles versions publiées sur GitHub.

## Plus tard

- Lecteur NFC (amiibo).
- Joy-Con 2 et manette GameCube Nintendo Switch Online : l'architecture prévoit plusieurs
  manettes.
- Linux et macOS ; un dongle (ESP32, nRF52840) qui réutiliserait la bibliothèque de protocole.
- Un pilote USB virtuel propre au projet, à la place d'usbip-win2.

## Limites connues

- Windows n'affiche pas la batterie de la manette dans ses paramètres Bluetooth : la manette
  n'expose pas le service batterie standard. Pad2Link l'affiche dans son icône.
- L'intervalle Bluetooth ne descend pas sous 7,5 ms sous Windows (la console utilise 5 ms).
- En retirant le câble, la manette s'éteint : un appui sur un bouton la reconnecte en Bluetooth.
- Pad2Link n'envoie jamais de commande de mise à jour du firmware, d'écriture en flash ni de
  modification de l'appairage autre que l'appairage Nintendo demandé par l'utilisateur.
