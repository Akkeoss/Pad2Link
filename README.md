<p align="center"><img src="assets/branding/png/pad2link-256.png" alt="Logo de Pad2Link : une croix directionnelle et quatre boutons" width="128"></p>

# Pad2Link

> Nom provisoire. Projet non affilié à Nintendo.

Prise en charge de la **Nintendo Switch 2 Pro Controller** sous Windows 11, **en Bluetooth et
en USB**, reconnue comme la vraie manette (pas d'émulation Xbox), avec une interface de test
et de configuration.

**État : pré-alpha.** La bibliothèque de protocole et ses tests existent ; rien n'est encore
utilisable au quotidien. Voir la feuille de route dans [docs/PLAN.md](docs/PLAN.md).

## Pourquoi

En USB, Steam gère déjà la manette. En Bluetooth, rien ne fonctionne sous Windows : la manette
parle un protocole Bluetooth LE propriétaire et refuse l'appairage standard de Windows.

Pad2Link réimplémente ce protocole et présente la manette à Windows comme si elle était
branchée en USB, via un périphérique USB virtuel ([usbip-win2](https://github.com/vadimgrn/usbip-win2),
pilote signé Microsoft). Steam, les jeux SDL, DirectInput et GameInput la voient alors comme la
vraie manette, avec une latence logicielle ajoutée visée sous 0,3 ms.

```
Manette ──Bluetooth LE──▶ pad2link-daemon ──USB/IP local──▶ manette USB virtuelle 057E:2069 ──▶ jeux
        └──câble USB────▶ (accès direct, tests et activation hors Steam)
```

## Fonctionnalités prévues

- Bluetooth LE et USB, bascule automatique sans doublon
- Reconnaissance native (VID `057E`, PID `2069`), tous les boutons dont GL, GR et C
- Vibrations HD, gyroscope, batterie, LED joueur
- Prise jack : casque et micro en USB ; micro en Bluetooth ; sortie casque en Bluetooth en
  cours de recherche
- Interface de test façon Steam : boutons, sticks, gyroscope 3D, vibrations, audio, latence

## Compiler

Tests de la bibliothèque de protocole (Linux / WSL) :

```bash
sudo apt install cmake ninja-build g++ libgtest-dev
cmake --preset linux-debug && cmake --build --preset linux-debug && ctest --preset linux-debug
```

Windows, compilé depuis WSL sans Visual Studio (clang-cl + lld-link, avec le runtime MSVC et le
SDK Windows téléchargés par [xwin](https://github.com/Jake-Shadle/xwin)). Les tests s'exécutent
sous Windows grâce à l'interop de WSL :

```bash
tools/setup-wsl-cross.sh --accept-msvc-license   # une seule fois : LLVM, xwin, vcpkg
tools/win-build.sh                                # windows-cross-debug, ou windows-cross-release
```

`--accept-msvc-license` vaut acceptation de la licence Microsoft du runtime et du SDK, qui restent
sur la machine et ne sont jamais redistribués. Avec Visual Studio Build Tools installé
(`tools/setup-windows.ps1`), `tools/win-build.sh windows-debug` compile avec MSVC, comme la CI.

## Contribuer

Les captures de la vraie manette sont précieuses, voir [docs/CAPTURE.md](docs/CAPTURE.md).
Les commits suivent [Conventional Commits](https://www.conventionalcommits.org/).

## Crédits

Ce projet repose sur la rétro-ingénierie de ndeadly, Nadeflore, jony25, SDL et d'autres :
voir [docs/REFERENCES.md](docs/REFERENCES.md) et [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

## Avertissement

Nintendo Switch est une marque de Nintendo. Pad2Link n'est ni affilié à Nintendo ni approuvé
par Nintendo ; le nom de la manette n'est cité que pour l'identifier. Pad2Link n'envoie jamais
de commande de mise à jour de firmware à la manette.

## Licence

[MIT](LICENSE)

---

## English

Pad2Link (working name) brings the **Nintendo Switch 2 Pro Controller** to Windows 11 over
**Bluetooth LE and USB**, exposed as the genuine controller (no Xbox emulation) through a
local virtual USB device, plus a Steam-like test and configuration UI. Pre-alpha: only the
portable protocol library and its tests exist so far. Not affiliated with Nintendo.
