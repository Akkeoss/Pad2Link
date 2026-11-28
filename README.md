<p align="center"><img src="assets/branding/png/pad2link-256.png" alt="Logo de Pad2Link : une croix directionnelle et quatre boutons" width="128"></p>

# Pad2Link

*[English](README.en.md)*

**Pad2Link rend la manette Pro de la Nintendo Switch 2 compatible avec Windows, en Bluetooth
comme en USB : boutons, gyroscope, vibrations, casque et micro, tout fonctionne.**

La manette est reconnue comme la vraie (pas d'émulation de manette Xbox) : Windows, DirectInput,
les jeux SDL et Steam la voient telle qu'elle est, avec ses boutons GL, GR et C.

<p align="center"><img src="assets/screenshots/test.png" alt="La page Tester les entrées : le dessin de la manette, les boutons de dessus et de dos, les sticks, le gyroscope et l'accéléromètre" width="720"></p>

## État

Tout fonctionne au quotidien sur la machine de développement, en Bluetooth et en USB. Avant la
version 1.0 restent l'appairage depuis la fenêtre, la liaison rapide préparée automatiquement et
l'installeur : voir la [feuille de route](docs/ROADMAP.md).

## Comment ça marche

En USB, la manette se branche simplement. En Bluetooth, rien ne fonctionne d'origine sous
Windows : la manette parle un protocole Bluetooth LE propriétaire et refuse l'appairage standard.
Pad2Link parle ce protocole et présente la manette à Windows comme si elle était branchée en USB,
par une manette USB virtuelle ([usbip-win2](https://github.com/vadimgrn/usbip-win2), pilote signé
par Microsoft). Le chemin ajoute moins de 0,3 ms pour 99 % des rapports.

```
Manette ──Bluetooth LE──▶ pad2link-daemon ──USB/IP local──▶ manette USB virtuelle 057E:2069 ──▶ jeux
        └──câble USB────▶ Windows directement (Pad2Link lit la batterie et la prise jack)
```

## Fonctionnalités

- **Bluetooth et USB**, avec passage automatique de l'un à l'autre quand on branche le câble.
- **Entrées** : tous les boutons, sticks calibrés, gyroscope et accéléromètre, vibrations, LED
  du joueur.
- **Audio** : casque et micro branchés sur la manette, en Bluetooth comme en USB. Windows bascule
  sur le casque de la manette quand on le branche, puis revient à tes appareils quand on le
  débranche, avec un volume ramené à 70 % au plus pour tes oreilles.
- **Icône de la zone de notification** : batterie, état de la manette, menu. Un clic gauche ouvre
  la fenêtre.
- **Fenêtre** en français et en anglais :
  - **Manette** : fiche (firmware, numéro de série masqué, calibration…), Identifier, Éteindre ;
  - **Tester les entrées** : chaque bouton, les sticks, le mouvement, la fréquence des rapports,
    un test des vibrations ;
  - **Audio** : tonalité à gauche puis à droite dans le casque, volume, vumètre du micro ;
  - **Diagnostic** : liaison, latence, manette virtuelle, à copier pour signaler un problème ;
  - **Préférences** et **À propos**.

<p align="center">
  <img src="assets/screenshots/audio.png" alt="La page Audio" width="360">
  <img src="assets/screenshots/diagnostic.png" alt="La page Diagnostic" width="360">
</p>

Les réglages sont expliqués dans [docs/OPTIONS.md](docs/OPTIONS.md).

## Configuration requise

- Windows 11 et un adaptateur Bluetooth LE (pour le Bluetooth).
- [usbip-win2](https://github.com/vadimgrn/usbip-win2) pour la manette virtuelle en Bluetooth
  (l'installeur l'embarquera).
- Une Nintendo Switch 2 Pro Controller ; le son du casque en Bluetooth demande le firmware 2.0.0
  ou plus récent (testé avec le 2.1.11, mis à jour par une Switch 2).

## Essayer aujourd'hui

En attendant l'installeur :

1. Installer [usbip-win2](https://github.com/vadimgrn/usbip-win2/releases) (0.9.8.1 testé).
2. Compiler Pad2Link (voir plus bas).
3. Appairer la manette une fois, daemon fermé : `pad2link-cli pair --ble`, puis appuyer sur le
   bouton SYNC, sur le dessus de la manette. Attention, la manette ne garde qu'un appareil : une
   console devra l'appairer de nouveau.
4. Lancer `pad2link-daemon.exe`. Ensuite, un appui sur n'importe quel bouton reconnecte la manette
   au PC.

## Compiler

Tests de la bibliothèque de protocole (Linux ou WSL) :

```bash
sudo apt install cmake ninja-build g++ libgtest-dev
cmake --preset linux-debug && cmake --build --preset linux-debug && ctest --preset linux-debug
```

Applications Windows, compilées depuis WSL sans Visual Studio (clang-cl et lld-link, avec le
runtime MSVC et le SDK Windows téléchargés par [xwin](https://github.com/Jake-Shadle/xwin)). Les
tests s'exécutent sous Windows grâce à l'interop de WSL :

```bash
tools/setup-wsl-cross.sh --accept-msvc-license   # une seule fois : LLVM, xwin, vcpkg
tools/win-build.sh windows-cross-release          # ou windows-cross-debug
```

`--accept-msvc-license` vaut acceptation de la licence Microsoft du runtime et du SDK, qui restent
sur la machine et ne sont jamais redistribués. Avec Visual Studio Build Tools
(`tools/setup-windows.ps1`), `tools/win-build.sh windows-debug` compile avec MSVC, comme la CI.

Les exécutables : `pad2link-daemon` (l'icône et le pont Bluetooth), `pad2link-ui` (la fenêtre),
`pad2link-cli` (diagnostic et recherche).

## Structure

| Dossier | Contenu |
|---|---|
| `src/protocol` | Le protocole de la manette, portable (C++20, sans exceptions, sans allocation, sans en-têtes système) |
| `src/transport`, `src/usb_win`, `src/ble_win` | Les transports USB et Bluetooth LE |
| `src/usb_emu`, `src/bridge` | La manette USB virtuelle (serveur USB/IP) et le pont Bluetooth |
| `src/audio_win`, `src/session_win`, `src/ipc` | Audio Windows, sessions, tube du daemon |
| `apps/` | Le daemon, la fenêtre et le CLI |
| `tools/`, `fixtures/` | Capture USB, dessin de la manette, icônes ; captures de la vraie manette |
| `docs/` | Options, feuille de route, références, [recherche sur l'audio du casque](docs/research/audio-casque-bluetooth.md) |

## Contribuer

Les captures de la vraie manette sont précieuses : voir [docs/CAPTURE.md](docs/CAPTURE.md). Pour
signaler un problème, joins le texte de « Copier le diagnostic » (page Diagnostic) et le journal
(`%LOCALAPPDATA%\Pad2Link\logs`). Les commits suivent
[Conventional Commits](https://www.conventionalcommits.org/).

## Crédits

Pad2Link repose sur la rétro-ingénierie de ndeadly, Nadeflore, SDL, BlueRetro, jony25,
PicoSwitch2, switch2-pico, BetterJoy2 et d'autres : voir [docs/REFERENCES.md](docs/REFERENCES.md)
et [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

## Avertissement

Nintendo Switch est une marque de Nintendo. Pad2Link n'est ni affilié à Nintendo ni approuvé par
Nintendo ; le nom de la manette n'est cité que pour l'identifier. Le dessin de la manette est
original et ne reprend aucun logo de Nintendo. Pad2Link n'envoie jamais de commande de mise à jour
du firmware ni d'écriture en flash à la manette.

## Licence

[MIT](LICENSE). Les composants tiers et leurs licences : [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
