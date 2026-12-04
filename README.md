<p align="center"><img src="assets/branding/png/pad2link-256.png" alt="Logo de Pad2Link : une croix directionnelle et quatre boutons" width="128"></p>

<h1 align="center">Pad2Link</h1>

<p align="center">
  <a href="https://github.com/Akkeoss/Pad2Link/releases/latest"><img src="https://img.shields.io/github/v/release/Akkeoss/Pad2Link?label=version" alt="Dernière version"></a>
  <a href="https://github.com/Akkeoss/Pad2Link/actions/workflows/ci.yml"><img src="https://github.com/Akkeoss/Pad2Link/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <img src="https://img.shields.io/badge/Windows-11-0078D4" alt="Windows 11">
  <a href="LICENSE"><img src="https://img.shields.io/badge/licence-MIT-green" alt="Licence MIT"></a>
</p>

<p align="center"><i><a href="README.en.md">English</a></i></p>

**Pad2Link rend la manette Pro de la Nintendo Switch 2 compatible avec Windows, en Bluetooth
comme en USB : boutons, gyroscope, vibrations, casque et micro, tout fonctionne.**

La manette est reconnue comme la vraie, sans émulation de manette Xbox : Windows, DirectInput, les
jeux SDL et Steam la voient telle qu'elle est, avec ses boutons GL, GR et C.

<p align="center"><img src="assets/screenshots/fr/test.png" alt="La page Tester les entrées : le dessin de la manette avec A et R enfoncés, ZL et GR appuyés, les sticks, le gyroscope et l'accéléromètre" width="760"></p>

## Points forts

- **Bluetooth et USB** : brancher le câble fait passer la manette en USB, le retirer la ramène en
  Bluetooth d'un appui sur un bouton.
- **Toutes les entrées** : chaque bouton, sticks calibrés avec la calibration de la manette,
  gyroscope et accéléromètre, vibrations, LED du joueur au numéro de ton choix. La page de test
  montre chaque appui, et la traînée des sticks révèle leur course et leur dérive.
- **Casque et micro** branchés sur la manette, en Bluetooth comme en USB. Windows bascule sur le
  casque quand on le branche et revient à tes appareils quand on le retire, avec un volume ramené à
  70 % au plus pour tes oreilles.
- **Réactive** : moins de 0,3 ms ajoutées pour 99 % des rapports, et un échange toutes les 7,5 ms
  avec la liaison rapide.
- **Simple** : un installeur sans droits administrateur, l'appairage depuis la fenêtre, une icône
  dans la zone de notification avec la batterie, l'extinction automatique de la manette oubliée,
  des mises à jour en un clic. En français et en anglais, en thème clair ou sombre.

## Installation

1. Télécharge `Pad2Link-x.y.z-setup.exe` depuis la
   [dernière version](https://github.com/Akkeoss/Pad2Link/releases/latest).
2. Lance-le et clique sur **Installer**. Pad2Link s'installe pour ton compte, sans droits
   administrateur. Le pilote [usbip-win2](https://github.com/vadimgrn/usbip-win2) (signé par
   Microsoft), qui sert à la manette en Bluetooth, s'installe ensuite après l'autorisation de
   Windows.
3. Redémarre Windows quand l'installeur te le demande.

> [!NOTE]
> L'installeur n'est pas encore signé : Windows SmartScreen peut afficher « Windows a protégé votre
> ordinateur ». Clique sur **Informations complémentaires**, puis **Exécuter quand même**.

<p align="center"><img src="assets/screenshots/fr/setup.png" alt="L'installeur de Pad2Link : le logo, le bouton Installer et la case Démarrer avec Windows" width="440"></p>

## Premiers pas

1. À la fin de l'installation, la fenêtre de Pad2Link s'ouvre sur la page **Manette**. Plus tard,
   un clic sur l'icône de la zone de notification la rouvre.
2. **Appairer la manette** (Bluetooth, une seule fois) : clique sur **Appairer avec ce PC**, puis
   appuie sur le bouton SYNC, sur le dessus de la manette. La manette ne garde qu'un appareil : une
   console avec laquelle elle était appairée devra l'appairer de nouveau.
3. **Activer la liaison rapide** (recommandé) : elle fait passer la manette à 7,5 ms au lieu de
   15 ms, ce dont le casque et le micro ont besoin en Bluetooth. Windows demande son autorisation,
   puis il faut redémarrer une fois. Un clic sur **Désactiver** la retire aussitôt.
4. Ensuite, un appui sur n'importe quel bouton reconnecte la manette. Pour l'USB, il suffit de la
   brancher.

## La fenêtre

<table>
  <tr>
    <td width="50%"><img src="assets/screenshots/fr/controller.png" alt="La page Manette : fiche de la manette, Identifier, Éteindre, liaison rapide"></td>
    <td width="50%"><img src="assets/screenshots/fr/audio.png" alt="La page Audio : prise jack, test du son et du micro, volume"></td>
  </tr>
  <tr>
    <td><b>Manette</b> : firmware, batterie, calibration, numéro de série masqué ; Identifier,
    Éteindre, appairage et liaison rapide.</td>
    <td><b>Audio</b> : une tonalité à gauche puis à droite dans le casque, le volume, le vumètre
    du micro.</td>
  </tr>
  <tr>
    <td><img src="assets/screenshots/fr/diagnostic.png" alt="La page Diagnostic : fréquence des rapports, intervalle Bluetooth, latence, manette virtuelle"></td>
    <td><img src="assets/screenshots/fr/preferences.png" alt="La page Préférences : langue, thème, numéro de joueur, extinction automatique, bascule audio, sortie casque prête, démarrage avec Windows, mises à jour"></td>
  </tr>
  <tr>
    <td><b>Diagnostic</b> : liaison, latence, manette virtuelle ; à copier pour signaler un
    problème.</td>
    <td><b>Préférences</b> : langue, thème clair ou sombre, numéro de joueur, extinction
    automatique, bascule audio, démarrage avec Windows, mises à jour. Expliquées dans
    <a href="docs/OPTIONS.md">docs/OPTIONS.md</a>.</td>
  </tr>
</table>

## Mises à jour

Pad2Link regarde une fois par jour si une nouvelle version est publiée ici (une simple requête à
GitHub, rien sur toi). Si oui, une notification l'annonce et la fenêtre propose **Mettre à jour** :
le téléchargement est vérifié (SHA-256), puis Pad2Link se ferme, se met à jour et redémarre en
quelques secondes, sans invite administrateur. Les mises à jour peuvent aussi s'installer toutes
seules, ou la recherche se couper pour ne vérifier qu'à la demande, depuis la page **À propos**.
Les nouveautés de chaque version sont dans [CHANGELOG.md](CHANGELOG.md).

## Désinstallation

Depuis les **Applications installées** de Windows. La désinstallation retire la liaison rapide
(Windows oublie la manette), et propose de retirer aussi usbip-win2 et tes réglages.

## Configuration requise

- Windows 11, 64 bits, et un adaptateur Bluetooth LE pour le Bluetooth.
- Une Nintendo Switch 2 Pro Controller. Le son du casque en Bluetooth demande le firmware 2.0.0 ou
  plus récent (testé avec le 2.1.11, mis à jour par une Switch 2).

## Comment ça marche

En USB, Windows utilise la manette directement. En Bluetooth, rien ne fonctionne d'origine : la
manette parle un protocole Bluetooth LE propriétaire et refuse l'appairage standard. Pad2Link parle
ce protocole et présente la manette à Windows comme si elle était branchée en USB, par une manette
USB virtuelle (usbip-win2).

```
Manette ──Bluetooth LE──▶ pad2link-daemon ──USB/IP local──▶ manette USB virtuelle 057E:2069 ──▶ jeux
        └──câble USB────▶ Windows directement (Pad2Link lit la batterie et la prise jack)
```

La **liaison rapide** enregistre la manette dans Windows comme un appareil appairé, avec la clé de
l'appairage Nintendo : Windows lui demande alors un intervalle de 7,5 ms au lieu de 15 ms.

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
`pad2link-setup` (l'installeur, qui embarque celui d'usbip-win2, téléchargé et vérifié par CMake),
`pad2link-fastlink` (l'étape administrateur de la liaison rapide) et `pad2link-cli` (diagnostic et
recherche).

Chaque push compile aussi Pad2Link sur GitHub (MSVC, tests) et garde l'installeur deux semaines
dans les artefacts du run. Pour publier une version : [docs/RELEASE.md](docs/RELEASE.md).

## Structure

| Dossier | Contenu |
|---|---|
| `src/protocol` | Le protocole de la manette, portable (C++20, sans exceptions, sans allocation, sans en-têtes système) |
| `src/transport`, `src/usb_win`, `src/ble_win` | Les transports USB et Bluetooth LE |
| `src/usb_emu`, `src/bridge` | La manette USB virtuelle (serveur USB/IP) et le pont Bluetooth |
| `src/audio_win`, `src/session_win`, `src/ipc`, `src/update` | Audio Windows, sessions et liaison rapide, tube du daemon, versions |
| `apps/` | Le daemon, la fenêtre (`ui`, `ui_host`), l'installeur, la liaison rapide et le CLI |
| `tools/`, `fixtures/` | Capture USB, dessin de la manette, icônes, captures d'écran ; captures de la vraie manette |
| `docs/` | Options, feuille de route, références, [recherche sur l'audio du casque](docs/research/audio-casque-bluetooth.md) |

## Contribuer

Les captures de la vraie manette sont précieuses : voir [docs/CAPTURE.md](docs/CAPTURE.md). Pour
signaler un problème, ouvre un [signalement](https://github.com/Akkeoss/Pad2Link/issues/new/choose) :
le formulaire demande le texte de **Copier le diagnostic** (page Diagnostic) et le journal
(`%LOCALAPPDATA%\Pad2Link\logs`). Si Pad2Link plante, il y écrit aussi un fichier `.dmp` : signale
qu'il existe, sans le joindre publiquement (il peut contenir des bribes de sa mémoire). Les captures
d'écran de ce README se refont avec
`tools/screenshots/capture.ps1`. Les commits suivent
[Conventional Commits](https://www.conventionalcommits.org/). La suite est dans la
[feuille de route](docs/ROADMAP.md).

## Crédits

Pad2Link est créé et maintenu par [Akkeoss](https://github.com/Akkeoss). Il repose sur la
rétro-ingénierie de ndeadly, Nadeflore, SDL, BlueRetro, jony25, PicoSwitch2, switch2-pico,
BetterJoy2 et d'autres : voir [docs/REFERENCES.md](docs/REFERENCES.md) et
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

## Avertissement

Nintendo Switch est une marque de Nintendo. Pad2Link n'est ni affilié à Nintendo ni approuvé par
Nintendo ; le nom de la manette n'est cité que pour l'identifier. Le dessin de la manette est
original et ne reprend aucun logo de Nintendo. Pad2Link n'envoie jamais de commande de mise à jour
du firmware ni d'écriture en flash à la manette.

## Licence

[MIT](LICENSE) © 2026 Akkeoss. Les composants tiers et leurs licences : [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
