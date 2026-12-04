<p align="center"><img src="assets/branding/png/pad2link-256.png" alt="Pad2Link logo: a D-pad and four buttons" width="128"></p>

<h1 align="center">Pad2Link</h1>

<p align="center">
  <a href="https://github.com/Akkeoss/Pad2Link/releases/latest"><img src="https://img.shields.io/github/v/release/Akkeoss/Pad2Link?label=version" alt="Latest version"></a>
  <a href="https://github.com/Akkeoss/Pad2Link/actions/workflows/ci.yml"><img src="https://github.com/Akkeoss/Pad2Link/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <img src="https://img.shields.io/badge/Windows-11-0078D4" alt="Windows 11">
  <a href="LICENSE"><img src="https://img.shields.io/badge/licence-MIT-green" alt="MIT licence"></a>
</p>

<p align="center"><i><a href="README.md">Français</a></i></p>

**Pad2Link brings the Nintendo Switch 2 Pro Controller to Windows, over Bluetooth or USB:
buttons, gyro, rumble, headset and microphone all work.**

The controller is seen as the genuine one, without Xbox controller emulation: Windows,
DirectInput, SDL games and Steam see it as it is, with its GL, GR and C buttons.

<p align="center"><img src="assets/screenshots/en/test.png" alt="The Test inputs page: the controller drawing with A and R pressed, ZL and GR held, the sticks, the gyroscope and the accelerometer" width="760"></p>

## Highlights

- **Bluetooth and USB**: plugging the cable in moves the controller to USB; unplugged, a button
  press brings it back over Bluetooth.
- **Every input**: every button, sticks calibrated with the controller's own calibration,
  gyroscope and accelerometer, rumble, player LEDs showing the number you choose. The test page
  shows every press, and the sticks' trail reveals their reach and drift.
- **Headset and microphone** plugged into the controller, over Bluetooth as over USB. Windows
  switches to the headset when it is plugged in and back to your own devices when it is unplugged,
  with the volume brought down to 70 % at most for your ears.
- **Responsive**: less than 0.3 ms added for 99 % of the reports, and an exchange every 7.5 ms with
  the fast link.
- **Simple**: an installer without administrator rights, pairing from the window, a notification
  area icon with the battery, a forgotten controller switched off by itself, one-click updates. In
  English and French, with a light or dark theme.

## Installation

1. Download `Pad2Link-x.y.z-setup.exe` from the
   [latest release](https://github.com/Akkeoss/Pad2Link/releases/latest).
2. Run it and click **Install**. Pad2Link is installed for your account, without administrator
   rights. The [usbip-win2](https://github.com/vadimgrn/usbip-win2) driver (signed by Microsoft),
   used for the controller over Bluetooth, is installed next, after Windows' permission.
3. Restart Windows when the installer asks for it.

> [!NOTE]
> The installer is not signed yet: Windows SmartScreen may show "Windows protected your PC". Click
> **More info**, then **Run anyway**.

<p align="center"><img src="assets/screenshots/en/setup.png" alt="Pad2Link's installer: the logo, the Install button and the Start with Windows box" width="440"></p>

## Getting started

1. When the installation ends, Pad2Link's window opens on the **Controller** page. Later, a click
   on the notification area icon opens it again.
2. **Pair the controller** (Bluetooth, once): click **Pair with this PC**, then press the SYNC
   button on top of the controller. The controller keeps one device only: a console it was paired
   with will have to pair it again.
3. **Enable the fast link** (recommended): it brings the controller to 7.5 ms instead of 15 ms,
   which the headset and the microphone need over Bluetooth. Windows asks for its permission, then
   one restart is needed. **Disable** removes it at once.
4. From then on, any button reconnects the controller. For USB, just plug it in.

## The window

<table>
  <tr>
    <td width="50%"><img src="assets/screenshots/en/controller.png" alt="The Controller page: the controller's sheet, Identify, Switch off, fast link"></td>
    <td width="50%"><img src="assets/screenshots/en/audio.png" alt="The Audio page: jack, sound and microphone tests, volume"></td>
  </tr>
  <tr>
    <td><b>Controller</b>: firmware, battery, calibration, serial number hidden; Identify, Switch
    off, pairing and fast link.</td>
    <td><b>Audio</b>: a tone on the left then on the right in the headset, the volume, the
    microphone meter.</td>
  </tr>
  <tr>
    <td><img src="assets/screenshots/en/diagnostic.png" alt="The Diagnostics page: report rate, Bluetooth interval, latency, virtual controller"></td>
    <td><img src="assets/screenshots/en/preferences.png" alt="The Preferences page: language, theme, player number, automatic power-off, audio switch, headset output kept ready, start with Windows, updates"></td>
  </tr>
  <tr>
    <td><b>Diagnostics</b>: link, latency, virtual controller; to copy into a problem
    report.</td>
    <td><b>Preferences</b>: language, light or dark theme, player number, automatic power-off,
    audio switch, start with Windows, updates. Explained in
    <a href="docs/OPTIONS.en.md">docs/OPTIONS.en.md</a>.</td>
  </tr>
</table>

## Updates

Once a day, Pad2Link looks for a new release here (a plain request to GitHub, nothing about you).
When there is one, a notification says so and the window offers **Update**: the download is
checked (SHA-256), then Pad2Link closes, updates and starts again in a few seconds, without an
administrator prompt. Updates can also install themselves, or the checks be turned off to look
only on demand, from the **About** page. What each version brings is in [CHANGELOG.md](CHANGELOG.md).

## Uninstalling

From Windows' **Installed apps**. Uninstalling removes the fast link (Windows forgets the
controller) and offers to remove usbip-win2 and your settings too.

## Requirements

- Windows 11, 64-bit, and a Bluetooth LE adapter for Bluetooth.
- A Nintendo Switch 2 Pro Controller. The headset sound over Bluetooth needs firmware 2.0.0 or
  later (tested with 2.1.11, updated by a Switch 2).

## How it works

Over USB, Windows uses the controller directly. Over Bluetooth, nothing works out of the box: the
controller speaks a proprietary Bluetooth LE protocol and refuses the standard pairing. Pad2Link
speaks that protocol and presents the controller to Windows as if it were plugged over USB,
through a virtual USB controller (usbip-win2).

```
Controller ──Bluetooth LE──▶ pad2link-daemon ──local USB/IP──▶ virtual USB controller 057E:2069 ──▶ games
           └──USB cable────▶ Windows directly (Pad2Link reads the battery and the jack)
```

The **fast link** records the controller in Windows as a paired device, with the key of the
Nintendo pairing: Windows then asks it for a 7.5 ms interval instead of 15 ms.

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
window), `pad2link-setup` (the installer, which carries usbip-win2's, downloaded and checked by
CMake), `pad2link-fastlink` (the fast link's administrator step) and `pad2link-cli` (diagnostics
and research).

Every push also builds Pad2Link on GitHub (MSVC, tests) and keeps the installer for two weeks in
the run's artifacts. Releasing a version: [docs/RELEASE.md](docs/RELEASE.md) (in French).

## Layout

| Folder | Contents |
|---|---|
| `src/protocol` | The controller's protocol, portable (C++20, no exceptions, no allocation, no system headers) |
| `src/transport`, `src/usb_win`, `src/ble_win` | The USB and Bluetooth LE transports |
| `src/usb_emu`, `src/bridge` | The virtual USB controller (USB/IP server) and the Bluetooth bridge |
| `src/audio_win`, `src/session_win`, `src/ipc`, `src/update` | Windows audio, sessions and fast link, the daemon's pipe, versions |
| `apps/` | The daemon, the window (`ui`, `ui_host`), the installer, the fast link and the CLI |
| `tools/`, `fixtures/` | USB capture, controller drawing, icons, screenshots; captures of the real controller |
| `docs/` | Options, roadmap, references, [headset audio research](docs/research/audio-casque-bluetooth.md) (in French) |

## Contributing

Captures of the real controller are valuable: see [docs/CAPTURE.md](docs/CAPTURE.md). To report a
problem, open an [issue](https://github.com/Akkeoss/Pad2Link/issues/new/choose): the form asks for
the text from **Copy the diagnostics** (Diagnostics page) and the log
(`%LOCALAPPDATA%\Pad2Link\logs`). If Pad2Link crashes, it also writes a `.dmp` file there: say it
exists, without attaching it publicly (it may hold bits of its memory). This README's screenshots
are made again with
`tools/screenshots/capture.ps1`. Commits follow
[Conventional Commits](https://www.conventionalcommits.org/). What comes next is in the
[roadmap](docs/ROADMAP.md) (in French).

## Credits

Pad2Link is made and maintained by [Akkeoss](https://github.com/Akkeoss). It builds on the
reverse engineering of ndeadly, Nadeflore, SDL, BlueRetro, jony25, PicoSwitch2, switch2-pico,
BetterJoy2 and others: see [docs/REFERENCES.md](docs/REFERENCES.md) and
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

## Disclaimer

Nintendo Switch is a trademark of Nintendo. Pad2Link is neither affiliated with nor endorsed by
Nintendo; the controller's name is only used to identify it. The controller drawing is original
and carries no Nintendo logo. Pad2Link never sends a firmware update or a flash write command to
the controller.

## Licence

[MIT](LICENSE) © 2026 Akkeoss. Third-party components and their licences: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
