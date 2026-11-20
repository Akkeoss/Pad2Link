# Capturer la manette en USB

Cette capture sert à cloner fidèlement la manette (descripteurs USB, calibration, format
des rapports) et à vérifier la version de son firmware. Elle ne fait que **lire** : aucune
écriture en mémoire flash, aucune mise à jour de firmware, aucun appairage.

Le numéro de série est masqué par défaut dans les fichiers produits (`--keep-serial` pour le
garder). Les fichiers vont dans `fixtures/usb/<date>-<heure>/`.

## 1. Passer la manette à WSL (PowerShell **administrateur**)

```powershell
usbipd list                          # repère la ligne 057e:2069, par ex. BUSID 2-3
usbipd bind --busid 2-3              # une seule fois par port USB
usbipd attach --wsl --busid 2-3
```

Tant que la manette est attachée à WSL, Windows et Steam ne la voient plus.

## 2. Lancer la capture (terminal WSL, à la racine du dépôt)

```bash
lsusb -d 057e:2069                                          # doit afficher la manette
sudo python3 tools/usb-capture/capture.py                   # descripteurs seulement
sudo python3 tools/usb-capture/capture.py --init --rumble --guided
```

Le mode guidé demande d'appuyer sur chaque bouton (y compris GL, GR et C), de faire tourner
les sticks, de brancher un casque si tu en as un, puis de bouger la manette (gyroscope).
Tape `p` puis Entrée pour passer une étape.

## 3. Rendre la manette à Windows

```powershell
usbipd detach --busid 2-3
```

## 4. Côté Windows (manette branchée normalement)

Ces relevés sont automatisables depuis WSL par Claude ; à titre indicatif :

```powershell
pnputil /enum-devices /connected /deviceid "USB\VID_057E&PID_2069"   # pilotes liés à MI_00 / MI_01
joy.cpl                                                               # visible sans Steam ?
```

Optionnel : capture du trafic de Steam avec [USBPcap](https://desowin.org/usbpcap/) +
Wireshark (filtre `usb.idVendor == 0x057e`) pendant que Steam démarre la manette, fait vibrer
et pendant qu'un son est joué dans un casque branché sur la manette.
