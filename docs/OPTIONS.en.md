# Pad2Link options

*[Français](OPTIONS.md)*

Pad2Link runs in the background, with an icon in the notification area next to the clock. Left-click
the icon to open Pad2Link's window, right-click it for its menu. Hover over it to see the
version, the controller's state, the battery level, and whether the headset or the microphone is
in use.

Settings are saved in `%APPDATA%\Pad2Link\settings.toml`.

## Language

*Default: Windows' language.*

French or English, for Pad2Link's window and its icon's menu. The choice applies at once,
without restarting.

## Theme

*Default: Windows' theme.*

Dark or light, for Pad2Link's window. With "Windows theme", it follows the mode chosen for apps
(Settings > Personalization > Colors), even when it changes while the window is open. The
installer always follows Windows' theme.

## Player number

*Default: player 1.*

The number the controller's LEDs show, from 1 to 8. The change applies at once, over Bluetooth as
over USB. When Steam uses the controller, it picks the number itself from the player's place in
the game.

## Automatic power-off

*Default: after 15 minutes.*

Over Bluetooth, the controller switches itself off when nobody uses it for the chosen time (5, 10,
15 or 30 minutes, one hour, or never), to save its battery. Any button switches it on and
reconnects it. A use is a button, a stick being moved, or the controller's headset and
microphone while Windows uses them (music, a call). Plugged in by cable, it does not switch off.

## Sound on the controller when a headset is plugged in

*On by default.*

When you plug a headset into the controller's jack, Windows switches to the controller's
headphones by itself, and to its microphone if the headset has one. Unplug it, switch the
controller off or quit Pad2Link, and Windows goes back to your usual devices (speakers, sound
card…).

- Pad2Link remembers your usual devices, from one session to the next. If you pick another
  output yourself while the controller is connected without a headset, it remembers that choice.
- Without a headset, Pad2Link keeps Windows from making the controller the default output: the
  sound would go nowhere.
- All three Windows roles follow: general sounds, multimedia, and communications (Discord,
  Teams…).

Turn it off if you prefer to choose the output yourself in Windows' sound settings.

## Keep the headset output ready (instant sound)

*On by default.*

When nothing plays, the controller's headphone output goes to sleep. When a sound starts again,
the controller takes about half a second to reopen its jack, and the start of the sound is lost.
You notice it mostly on short sounds, such as notifications or sound effects.

With this option, as long as a headset is plugged in, Pad2Link keeps the controller's output
awake by sending it silence. Sounds then play at once, in full.

- The cost: the controller's radio stays busy while the headset is plugged in, which uses a
  little more battery. Without a headset, the option does nothing.
- Over Bluetooth, the controller's reports then often arrive in pairs: the jitter shown goes from
  about 3 ms to 7 ms (Diagnostics page), with no noticeable effect in games.
- Turn it off to save battery if clipped sound starts do not bother you.

## Start with Windows

*On by default when installing (the installer's box).*

Pad2Link starts when you sign in to Windows, so the controller is ready as soon as you press a
button. No administrator rights are needed: the setting belongs to your account.

## Look for updates

*On by default.*

When it starts, then once a day, Pad2Link looks for a new release on GitHub: a plain request,
sending nothing about you. Off, it only looks when you ask ("Check for updates", About page).

## Install updates automatically

*Off by default. Needs the update checks.*

Off, a new version found is announced by a notification, and the window offers **Update** or
**Later**. On, Pad2Link installs it by itself: it checks the download (SHA-256), closes, updates
and starts again within seconds, without an administrator prompt. The update dialog has the same
box.

## Open the log folder

Opens the folder where Pad2Link records what it does (`%LOCALAPPDATA%\Pad2Link\logs`):
connections, low battery, audio switches, errors. Useful when reporting a problem. Nothing is
sent anywhere.

## Pairing and the fast link (Controller page)

**Pair with this PC** records this PC in the controller: from then on, any button reconnects it.
Click, then press the SYNC button on top of the controller. The controller keeps one device only: a
console it was paired with will have to pair it again.

**The fast link** brings the controller to 7.5 ms instead of 15 ms: the headset sound and the
microphone need it over Bluetooth. Windows records the controller as a paired device, with the
pairing's key: accept Windows' prompt (administrator rights), then restart once. If you pair the
controller again, Pad2Link offers to update the fast link (otherwise the controller may no longer
connect). "Disable" makes Windows forget the
controller (as "Remove device" in its Settings does) and removes these settings, without a restart.

## Good to know

- **Battery**: Windows cannot show this controller's battery in its Bluetooth settings, because
  the controller does not expose the standard battery service. Pad2Link shows it in its icon
  (approximate percentage, charging) and warns you at about 15 %.
- **Reconnection**: when the controller is switched off or out of range, Pad2Link notices within
  a second and waits for it. Press a button to reconnect it.
- **Headset volume**: each time a headset is plugged into the controller, Pad2Link brings its
  volume down to 70 % if it was higher, to spare your ears (over USB and Bluetooth). A lower
  volume stays as it is, and you can turn it up afterwards.
- **USB cable**: plugging the cable in switches the controller to USB within a few seconds (the virtual controller goes away, the sound goes through the cable). When you unplug it, the controller switches off: press a button to reconnect it over Bluetooth.
