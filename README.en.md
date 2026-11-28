<p align="center"><img src="assets/branding/png/pad2link-256.png" alt="Pad2Link logo: a D-pad and four buttons" width="128"></p>

# Pad2Link

*[Français](README.md)*

**Pad2Link brings the Nintendo Switch 2 Pro Controller to Windows, over Bluetooth or USB:
buttons, gyro, rumble, headset and microphone all work.**

The controller is seen as the genuine one (no Xbox controller emulation): Windows, DirectInput,
SDL games and Steam see it as it is, with its GL, GR and C buttons.

<p align="center"><img src="assets/screenshots/test.png" alt="The Test inputs page: the controller drawing, the top and back buttons, the sticks, the gyroscope and the accelerometer" width="720"></p>

## Status

Everything works day to day on the development machine, over Bluetooth and USB. Before version
1.0: pairing from the window, the fast link set up automatically and the installer. See the
[roadmap](docs/ROADMAP.md) (in French).

## How it works

Over USB, the controller is simply plugged in. Over Bluetooth, nothing works out of the box on
Windows: the controller speaks a proprietary Bluetooth LE protocol and refuses the standard
pairing. Pad2Link speaks that protocol and presents the controller to Windows as if it were
plugged over USB, through a virtual USB controller ([usbip-win2](https://github.com/vadimgrn/usbip-win2),
a driver signed by Microsoft). The path adds less than 0.3 ms for 99 % of the reports.

```
Controller ──Bluetooth LE──▶ pad2link-daemon ──local USB/IP──▶ virtual USB controller 057E:2069 ──▶ games
           └──USB cable────▶ Windows directly (Pad2Link reads the battery and the jack)
```

## Features

- **Bluetooth and USB**, switching from one to the other when the cable is plugged in.
- **Inputs**: every button, calibrated sticks, gyroscope and accelerometer, rumble, player LEDs.
- **Audio**: a headset and microphone plugged into the controller, over Bluetooth as over USB.
  Windows switches to the controller's headset when it is plugged in and back to your own devices
  when it is unplugged, with the volume brought down to 70 % at most for your ears.
- **Notification area icon**: battery, the controller's state, a menu. A left click opens the
  window.
- **Window** in French and English:
  - **Controller**: information sheet (firmware, serial number hidden, calibration…), Identify,
    Switch off;
  - **Test inputs**: every button, the sticks, the motion, the report rate, a rumble test;
  - **Audio**: a tone on the left then on the right in the headset, volume, microphone meter;
  - **Diagnostics**: link, latency, virtual controller, to copy into a problem report;
  - **Preferences** and **About**.

<p align="center">
  <img src="assets/screenshots/audio.png" alt="The Audio page" width="360">
  <img src="assets/screenshots/diagnostic.png" alt="The Diagnostics page" width="360">
</p>

The settings are explained in [docs/OPTIONS.en.md](docs/OPTIONS.en.md).

## Requirements

- Windows 11 and a Bluetooth LE adapter (for Bluetooth).
- [usbip-win2](https://github.com/vadimgrn/usbip-win2) for the virtual controller over Bluetooth
  (the installer will include it).
- A Nintendo Switch 2 Pro Controller; the headset sound over Bluetooth needs firmware 2.0.0 or
  later (tested with 2.1.11, updated by a Switch 2).

## Trying it today

Until the installer:

1. Install [usbip-win2](https://github.com/vadimgrn/usbip-win2/releases) (0.9.8.1 tested).
2. Build Pad2Link (see below).
3. Pair the controller once, with the daemon closed: `pad2link-cli pair --ble`, then press the
   SYNC button on top of the controller. Beware, the controller keeps one device only: a console
   will have to pair it again.
4. Start `pad2link-daemon.exe`. From then on, any button reconnects the controller to the PC.

## Building

Protocol library tests (Linux or WSL):

```bash
sudo apt install cmake ninja-build g++ libgtest-dev
cmake --preset linux-debug && cmake --build --preset linux-debug && ctest --preset linux-debug
```

Windows applications, cross-compiled from WSL without Visual Studio (clang-cl and lld-link,
against the MSVC runtime and Windows SDK downloaded by [xwin](https://github.com/Jake-Shadle/xwin)).
The tests run on Windows through WSL interop:

```bash
tools/setup-wsl-cross.sh --accept-msvc-license   # once: LLVM, xwin, vcpkg
tools/win-build.sh windows-cross-release          # or windows-cross-debug
```

`--accept-msvc-license` accepts Microsoft's licence for the runtime and the SDK, which stay on the
machine and are never redistributed. With Visual Studio Build Tools (`tools/setup-windows.ps1`),
`tools/win-build.sh windows-debug` builds with MSVC, like the CI.

The executables: `pad2link-daemon` (the icon and the Bluetooth bridge), `pad2link-ui` (the
window), `pad2link-cli` (diagnostics and research).

## Layout

| Folder | Contents |
|---|---|
| `src/protocol` | The controller's protocol, portable (C++20, no exceptions, no allocation, no system headers) |
| `src/transport`, `src/usb_win`, `src/ble_win` | The USB and Bluetooth LE transports |
| `src/usb_emu`, `src/bridge` | The virtual USB controller (USB/IP server) and the Bluetooth bridge |
| `src/audio_win`, `src/session_win`, `src/ipc` | Windows audio, sessions, the daemon's pipe |
| `apps/` | The daemon, the window and the CLI |
| `tools/`, `fixtures/` | USB capture, controller drawing, icons; captures of the real controller |
| `docs/` | Options, roadmap, references, [headset audio research](docs/research/audio-casque-bluetooth.md) (in French) |

## Contributing

Captures of the real controller are valuable: see [docs/CAPTURE.md](docs/CAPTURE.md). To report a
problem, attach the text from "Copy the diagnostics" (Diagnostics page) and the log
(`%LOCALAPPDATA%\Pad2Link\logs`). Commits follow
[Conventional Commits](https://www.conventionalcommits.org/).

## Credits

Pad2Link builds on the reverse engineering of ndeadly, Nadeflore, SDL, BlueRetro, jony25,
PicoSwitch2, switch2-pico, BetterJoy2 and others: see [docs/REFERENCES.md](docs/REFERENCES.md)
and [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

## Disclaimer

Nintendo Switch is a trademark of Nintendo. Pad2Link is neither affiliated with nor endorsed by
Nintendo; the controller's name is only used to identify it. The controller drawing is original
and carries no Nintendo logo. Pad2Link never sends a firmware update or a flash write command to
the controller.

## Licence

[MIT](LICENSE). Third-party components and their licences: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
