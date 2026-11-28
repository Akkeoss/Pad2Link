# Références et crédits

Pad2Link s'appuie sur le travail de rétro-ingénierie de la communauté. Aucune de ces sources
n'est officielle ; Nintendo ne publie pas ce protocole.

## Protocole

- [ndeadly/switch2_controller_research](https://github.com/ndeadly/switch2_controller_research) :
  interface Bluetooth (GATT), commandes, rapports HID, organisation de la flash, descripteurs USB.
- [Nadeflore/switch2-controllers](https://github.com/Nadeflore/switch2-controllers) : premiers
  outils PC pour les Joy-Con 2.
- [SDL `SDL_hidapi_switch2.c`](https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_switch2.c)
  (licence zlib) : séquence d'initialisation USB, calibration des sticks, encodage HD rumble.
- [darthcloud/BlueRetro](https://github.com/darthcloud/BlueRetro) : carte des canaux GATT, format
  de vibration LRA.

## Audio (prise jack)

- [jony25/switch2-pro-controller-windows](https://github.com/jony25/switch2-pro-controller-windows),
  `docs/AUDIO_RESEARCH.md` : micro en Bluetooth (Opus 48 kHz, paquets de 20 ms), essais sur la
  sortie casque.
- [notsosaelin/PicoSwitch2](https://github.com/notsosaelin/PicoSwitch2) et
  [joshbirnholz/switch2-pico](https://github.com/joshbirnholz/switch2-pico) : le format de la
  sortie casque en Bluetooth (commandes `18/04`, `18/03`, `17/02`, Opus stéréo de 240 octets en
  deux écritures), tiré de captures de la console.
- [undecimer/BetterJoy2](https://github.com/undecimer/BetterJoy2) : la même sortie casque sous
  Windows.

## Projets voisins

- [JeremyDeJong/switch2-native-bridge](https://github.com/JeremyDeJong/switch2-native-bridge) :
  pont Bluetooth vers une manette USB virtuelle (C#, HIDMaestro).
- [caqlayan/procon2-mac](https://github.com/caqlayan/procon2-mac) : équivalent macOS (DriverKit).
- [trevlars/switch2-controllers-linux](https://github.com/trevlars/switch2-controllers-linux) :
  pont L2CAP brut sous Linux.

## Briques Windows

- [vadimgrn/usbip-win2](https://github.com/vadimgrn/usbip-win2) (BSD-2) : pilote USB/IP client,
  certifié WHLK, utilisé pour exposer la manette virtuelle.
- [BluetoothLEDevice.RequestPreferredConnectionParameters](https://learn.microsoft.com/en-us/uwp/api/windows.devices.bluetooth.bluetoothledevice.requestpreferredconnectionparameters)
  : réglage de l'intervalle de connexion BLE (Windows 11).
