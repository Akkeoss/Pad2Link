# Switch 2 controller haptics, headset-audio GATT format, and open-source driver support (as of 2026-11-27)

Scope: (a) the format of `cc483f51-...-b06` (handle 0x002C), `cc483f51-...-b05` (handle 0x0012) and
`3dacbc7e-...-b380` (handle 0x0032) plus commands 0x17/0x18; (b) what open-source stacks (Linux,
SDL, BlueZ, Steam, Android, emulators, PC bridges) do with Switch 2 controller audio and haptics.
All repo snapshots below were downloaded on 2026-11-27 unless a date is given.

## Q1. What is on handle 0x002C (cc483f51-9258-427d-a939-630c31f72b06), and how does it differ from 0x0012 rumble?

### Takeaway
Two independent open-source projects now document and implement handle 0x002C as **speaker audio
for the 3.5 mm jack, not haptics**. One of them (PicoSwitch2) took its format from decrypted
captures of a real Switch 2 console. The stream is **48 kHz stereo Opus, CELT-only, 96 kbit/s CBR,
20 ms frames of exactly 240 bytes (TOC `0xFC`)**. Each frame is split into **two 123-byte writes,
`00 04 78` + bytes 0..119 and then `00 02 78` + bytes 120..239, about 5 ms apart**. The stream only
starts after two setup commands on handle 0x0032. Earlier attempts used `[00][odd control byte][0x32]`
+ 50 bytes, copying the microphone format. Those made the controller buzz or beep and never reached
the jack, which matches what Pad2Link sees.

### Cited Findings
- ndeadly lists `cc483f51-9258-427d-a939-630c31f72b06`, handle `0x002c`, WRITENORESPONSE, as "Output Report (Headset Audio)", Pro only. Its own section is commented out (`<!-- #### 0x002c ... -->`), so ndeadly gives no format. The paired input `7492866c-...-c0f9` (0x002E) has a "Headset Audio Data ... 0x32 ... Unknown format" field at offset 0xF. The page also says: "Only available from controller firmware 2.0.0+", and "Pro controllers updated from factory firmware also expose additional attributes for headset audio." — [ndeadly bluetooth_interface.md](https://github.com/ndeadly/switch2_controller_research/blob/master/bluetooth_interface.md) (last repo commit 2026-09-08)
- PicoSwitch2 (a Pico 2 W that acts as a Pro Controller 2 to a real Switch 2 and relays to a genuine controller) says in its doc, with status "(2026-07-22): hardware validated": "Switch 2 USB speaker PCM reaches a genuine Pro Controller 2 headphone jack". Its handle table gives `0x002C` host→controller "Speaker Opus packet chunks" and `0x0032` host→controller "Audio/control setup commands". The handles come from "Live GATT discovery against PID `0x2069` and decrypted HCI captures". — [PicoSwitch2 docs/switch2/pro2-headset-audio.md](https://github.com/notsosaelin/PicoSwitch2/blob/main/docs/switch2/pro2-headset-audio.md)
- Same doc, on the format: "Each 20 ms transport interval carries one 240-byte, 48 kHz stereo Opus/CELT packet at 96 kbit/s. GATT divides that codec packet into two ordered writes: 1. `00 04 78` plus bytes `0..119`; byte zero is the Opus TOC (`FC`). 2. `00 02 78` plus bytes `120..239`; this is continuation data and has no TOC." Also: "The fixed idle packet is `FC FF FE` followed by 237 zero bytes". — [PicoSwitch2 pro2-headset-audio.md](https://github.com/notsosaelin/PicoSwitch2/blob/main/docs/switch2/pro2-headset-audio.md)
- How they validated the framing: "proven against all 1,846 packet pairs in the genuine capture: `0x04 + 0x02` decoded as 960 samples per channel with zero failures ... Reversing the order caused 98 decode failures and 1,710 duration mismatches." — [PicoSwitch2 pro2-headset-audio.md](https://github.com/notsosaelin/PicoSwitch2/blob/main/docs/switch2/pro2-headset-audio.md)
- PicoSwitch2 had a wrong model first: "The earlier interpretation of `0x04` and `0x02` as separate speaker and haptic codecs was incorrect. Encoding a complete 120-byte Opus packet into `0x04` and then appending 120 zero bytes in `0x02` made the controller decode the pair as a malformed 240-byte range-coded packet. That caused the repeatable, recognizable but severely distorted playback". — [PicoSwitch2 pro2-headset-audio.md](https://github.com/notsosaelin/PicoSwitch2/blob/main/docs/switch2/pro2-headset-audio.md)
- On timing and priming: "Transport primes the controller with eight exact idle packets. If PCM is late, the transport sends another fixed idle packet ... The first half is sent approximately 5 ms before the second while complete frames remain paced at 20 ms." — [PicoSwitch2 pro2-headset-audio.md](https://github.com/notsosaelin/PicoSwitch2/blob/main/docs/switch2/pro2-headset-audio.md)
- In the PicoSwitch2 firmware, a code comment calls 0x002C "host->controller speaker/haptic audio" (`#define SW2_PRO2_AUDIO_OUTPUT_HANDLE 0x002C`). The live path writes setup to 0x0032, waits 25 ms, writes the second setup frame, waits 10 ms, then streams `00 04 78`+half 1 and `00 02 78`+half 2. — [PicoSwitch2 firmware/src/hid_host/bt/btstack/btstack_host.c](https://github.com/notsosaelin/PicoSwitch2/blob/main/firmware/src/hid_host/bt/btstack/btstack_host.c) (CHANGELOG latest entry 2.6.1, 2026-11-22)
- BetterJoy2 (Windows, C#, WinRT BLE) implements the same format on its own: "Codec: **48 kHz stereo CELT-only Opus, 96 kbps CBR, 20 ms frames (960 samples/ch → 240 bytes, TOC `0xFC`)**, primed with 8 fixed idle packets (`FC FF FE` + 237 zero bytes). Framing: split into two 123-byte GATT writes per 20 ms interval — chunk 1 (`00 04 78` + `opus[0..119]`) at `+0 ms`, chunk 2 (`00 02 78` + `opus[120..239]`) at `+5 ms`." — [BetterJoy2 docs/SWITCH2_PROTOCOL_NOTES.md §9](https://github.com/undecimer/BetterJoy2/blob/master/docs/SWITCH2_PROTOCOL_NOTES.md) (snapshot dated 2026-11-19)
- BetterJoy2 encoder settings, in code: Concentus Opus, `OPUS_APPLICATION_RESTRICTED_LOWDELAY`, `Bitrate = 96000`, `UseVBR = false`, `ForceMode = MODE_CELT_ONLY`, `Bandwidth = OPUS_BANDWIDTH_FULLBAND`, `Complexity = 2`. It only sends a frame when `encodedLen == 240 && opusPacket[0] == 0xFC`, otherwise it sends the idle packet. — [BetterJoy2 Switch2AudioStreamer.cs](https://github.com/undecimer/BetterJoy2/blob/master/BetterJoy/Controller/Switch2/Switch2AudioStreamer.cs)
- BetterJoy2 also asks Windows for `BluetoothLEPreferredConnectionParameters.ThroughputOptimized` on connect, and writes audio with `GattWriteOption.WriteWithoutResponse`. — [BetterJoy2 Switch2BleTransport.cs](https://github.com/undecimer/BetterJoy2/blob/master/BetterJoy/Controller/Switch2/Switch2BleTransport.cs)
- BetterJoy2's README claims: "Switch 2 Pro Controller over both USB-C ... and BLE (including 3.5 mm headphone output) has been verified on Windows hardware." Over BLE, "plugging headphones into the 3.5 mm jack starts a low-latency Opus CELT loopback stream". It also says: "BLE microphone capture is not supported because the BLE mic packet codec is undocumented". — [BetterJoy2 README](https://github.com/undecimer/BetterJoy2)
- A failed attempt, documented: jony25 wrote a 440 Hz Opus tone to 0x002C in 17 layouts. They found "The second byte of the write is a control byte and its bit 0 enables playback. Every layout with bit 0 set at index 1 reacted". The structure that reacted was `[0x00][control][0x32][50 bytes]`, and "The reaction is **vibration plus a buzzing sound, never a clean tone and never audio in the headphones.**" Status: "unsolved". — [jony25 docs/AUDIO_RESEARCH.md](https://github.com/jony25/switch2-pro-controller-windows/blob/main/docs/AUDIO_RESEARCH.md)
- switch2-native-bridge failed the same way: "No audio has been sent successfully over Bluetooth. **Play test sounds** gets glitchy noises and rumble from the controller instead of its melody". It also says: "Bit 0 of the second byte of a packet on the audio channel seems to trigger a sound from the controller: every odd value up to 0x0F did and every even one didn't." — [JeremyDeJong/switch2-native-bridge README](https://github.com/JeremyDeJong/switch2-native-bridge)
- Microphone direction (0x002E), for comparison: "Two consecutive reports form **one 100-byte Opus packet every 20 ms**: 48 kHz, mono, CELT fullband, CBR (~40 kbps), TOC `0xF8`". The jack state is at 0x0D ("bit 3 marks the first chunk"). — [jony25 AUDIO_RESEARCH.md](https://github.com/jony25/switch2-pro-controller-windows/blob/main/docs/AUDIO_RESEARCH.md)
- Conflict on the jack-state values. ndeadly says "0x07/0x0F with a headset connected, 0x05/0x0D with headphones" ([ndeadly](https://github.com/ndeadly/switch2_controller_research/blob/master/bluetooth_interface.md)). PicoSwitch2 says "A headphone-only TRS plug nevertheless produced the `0x07/0x0F` pair", so the value does not prove there is a microphone ([PicoSwitch2](https://github.com/notsosaelin/PicoSwitch2/blob/main/docs/switch2/pro2-headset-audio.md)).
- Conflict on input reports. PicoSwitch2 says "`0x000E` normally continues alongside `0x002E`" ([PicoSwitch2](https://github.com/notsosaelin/PicoSwitch2/blob/main/docs/switch2/pro2-headset-audio.md)). switch2-native-bridge says "on firmware 2.1.4 the audio channel replaces the normal input stream while it's on" ([switch2-native-bridge](https://github.com/JeremyDeJong/switch2-native-bridge)).
- Handle 0x0012 (Pro, `cc483f51-...-b05`) is "Output Report 0x02". Its layout is Report ID `00`, then 0x10 bytes "HD Rumble Data Left", then 0x10 bytes "HD Rumble Data Right", then 9 reserved bytes. The layout is named but the bits are not documented. — [ndeadly hid_reports.md](https://github.com/ndeadly/switch2_controller_research/blob/master/hid_reports.md)
- SDL and Linux both encode one rumble frame as 5 bytes: `[0]=hf_lo8; [1]=(hi_amp>>4 & 0xFC)|(hf>>8 & 3); [2]=(hi_amp>>12)|(lf<<4); [3]=(lo_amp & 0xC0)|(lf>>4 & 0x3F); [4]=lo_amp>>8`. Each side's block starts with `0x50 | seq` (4-bit counter); the Pro puts the right side at offset 0x11. — [SDL_hidapi_switch2.c EncodeHDRumble/UpdateRumble](https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_switch2.c); [Linux hid-nintendo.c](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-nintendo.c)
- ProCon2Bridge sends "Three different 5 ms subframes ... per BLE packet". It warns: "The USB codec's bit layout must not be substituted for the LF-first BLE layout", and "No raw waveform, audio haptics or HD Rumble 2 enhancement beyond these parameters is claimed." — [ProCon2Bridge docs/HD-RUMBLE.md](https://github.com/yngvifreyr1810/ProCon2Bridge/blob/main/docs/HD-RUMBLE.md)

### Inferences
- The buzz and beep Pad2Link gets from 0x002C most likely come from the header, not the codec. jony25 and native-bridge found that an **odd** byte at index 1 triggers a controller sound or vibration. The console uses **0x04 and 0x02 (even)** with length byte **0x78 = 120**, not 0x32/50. The odd-bit behaviour may be a separate haptics or built-in-sound path behind the same characteristic; the PicoSwitch2 code comment "speaker/haptic audio" hints at this, but it is speculation.
- Possibly missing on Pad2Link's side: the 0x0032 setup (see Q2), the 8 idle priming frames, a fixed 240-byte CBR stereo CELT packet with TOC `0xFC` (LC3, LC3plus, PCM or mono or VBR Opus would not match), and the 120/120 split with ~5 ms between halves.
- At 96 kbit/s + 2×3 header bytes every 20 ms, the link carries ~98.4 kbit/s of audio payload at ATT level. That fits a 7.5 ms connection interval but leaves little margin: two 123-byte writes per 20 ms need an ATT MTU of at least 126 (123 + 3) or the stack must split them.
- No source shows a PCM or waveform haptics stream for the LRAs. "Audio haptics" on 0x002C remains unproven.

### Gaps
- No source explains what byte 1 bits other than 0x04/0x02 mean, or why odd values trigger haptic or beep output.
- No source says whether the console keeps writing 0x0012 rumble during audio, or how rumble and speaker writes interleave in one connection event.
- The required MTU and connection interval used by the console are not stated in the documents read.
- No independent third party has confirmed BetterJoy2's claim of working BLE audio. PicoSwitch2's validation is the project author's own.
- I did not open PicoSwitch2's raw capture files (CSV and pcap); they are referenced in its docs.

## Q2. Handle 0x0032 (3dacbc7e-6955-40b5-8eaf-6f9809e8b380) and commands 0x17 / 0x18

### Takeaway
0x0032 is a command channel for the audio path. It takes a 0x00 report-ID byte followed directly by a
normal 8-byte command header, with no rumble block in front. The console sends
**`00 18 91 01 03 00 01 00 00 07`**, waits ~25 ms, then sends
**`00 17 91 01 02 00 07 00 00 80 BB 00 00 02 F0 00`**, waits ~10 ms, then starts streaming on 0x002C.
The 0x17/02 payload reads as 48000 Hz (u32 LE `80 BB 00 00`), 2 channels (`02`), and a 240-byte
codec frame (u16 LE `F0 00`).

### Cited Findings
- ndeadly lists `3dacbc7e-6955-40b5-8eaf-6f9809e8b380`, handle `0x0032`, WRITENORESPONSE, as "Output Report (Unknown + Command)", Pro only; its own section is commented out. — [ndeadly bluetooth_interface.md](https://github.com/ndeadly/switch2_controller_research/blob/master/bluetooth_interface.md)
- ndeadly's commands.md: `0x17`/`0x02` "Unknown", example request `17 91 01 02 00 07 00 00` `80 bb 00 00 02 f0 00`, response `17 01 01 02 10 78 00 00`. `0x18`/`0x01` "Unknown", response data `00 00 40 f0 00 00 60 00`. `0x18`/`0x03` request `07`, response echoes `07`. `0x18`/`0x02` and `0x18`/`0x04` are listed without examples. — [ndeadly commands.md](https://github.com/ndeadly/switch2_controller_research/blob/master/commands.md)
- BetterJoy2 writes on 0x0032: "setup frames `00 18 91 01 03 00 01 00 00 07` (+25 ms) and `00 17 91 01 02 00 07 00 00 80 BB 00 00 02 F0 00` (+10 ms)". For USB it uses the sequence `18:01`, `18:03 (0x07)`, `17:02 (80 BB 00 00 02 F0 00)`, with code comments "query audio DSP params", "enable audio routing", "configure 48 kHz stereo". — [BetterJoy2 SWITCH2_PROTOCOL_NOTES.md](https://github.com/undecimer/BetterJoy2/blob/master/docs/SWITCH2_PROTOCOL_NOTES.md); [Ns2Protocol.cs](https://github.com/undecimer/BetterJoy2/blob/master/BetterJoy/Controller/Switch2/Ns2Protocol.cs)
- The PicoSwitch2 firmware has the same two byte arrays (`setup_one`, `setup_two`), written to handle `0x0032` with 25000 µs and 10000 µs waits before the first 0x002C write. — [PicoSwitch2 btstack_host.c](https://github.com/notsosaelin/PicoSwitch2/blob/main/firmware/src/hid_host/bt/btstack/btstack_host.c)
- PicoSwitch2: "The setup command's trailing `F0 00` is therefore the combined `0x00F0`/240-byte codec-frame size, not an independent stream size." — [PicoSwitch2 pro2-headset-audio.md](https://github.com/notsosaelin/PicoSwitch2/blob/main/docs/switch2/pro2-headset-audio.md)
- PicoSwitch2's command survey: "`0x17` (request decodes to **48000** — almost certainly an audio sample-rate config) and `0x18` — both plausibly the headset-audio subsystem". It describes the 0x18 meaning as a hypothesis ("audio/DSP or analog config"). — [PicoSwitch2 docs/switch2/command-surface.md](https://github.com/notsosaelin/PicoSwitch2/blob/main/docs/switch2/command-surface.md)
- jony25 suspected exactly this missing step: "The console first sends an undocumented command that enables headset playback (commands ... `0x16–0x18` are 'unknown' in the community docs)". — [jony25 AUDIO_RESEARCH.md](https://github.com/jony25/switch2-pro-controller-windows/blob/main/docs/AUDIO_RESEARCH.md)

### Inferences
- 18/03 with argument `07` matches the 0x07 jack-state value seen on 0x002E. It may select a route or mode (for example headset plus mic). This is speculation; no source decodes it.
- None of these commands is on Pad2Link's forbidden list (0x0D, 02/02, 02/03, 02/05, 03/07-09).
- The 0x17 header's length byte `07` (offset 5) matches the 7-byte payload, so 0x0032 uses the same command header as 0x0014 and 0x0016.

### Gaps
- No source says on which characteristic the 0x0032 command responses arrive (0x001A, 0x001E or 0x002E).
- 0x18/02, 0x18/04 and the 0x18/01 response fields (`40 f0`, `60 00`) have no documented meaning.
- No source confirms whether `17:02` accepts other rates or sizes (for example a lower bitrate or mono).

## Q3. Linux kernel (hid-nintendo / hid-switch2), BlueZ, joycond: audio, headset, haptics streams?

### Takeaway
Mainline Linux has had Switch 2 support in hid-nintendo since autumn 2026, **USB only**. It covers
input and a simulated basic rumble. It has **no audio, headset-jack or LRA waveform support**, and
it does not support Bluetooth because pairing needs custom handling and BlueZ work. I found nothing
on audio in joycond or BlueZ.

### Cited Findings
- Vicki Pfau's series "HID: nintendo: Add preliminary Switch 2 controller" reached v13 on Aug 12, 2026. Patch 2 says there is "currently no API for exposing full control of LRAs with evdev" and "it only simulates a basic rumble for now". Bluetooth pairing is "beyond the scope of this initial patch". A `NS2_BTN_U4_HEADSET` bit is defined but not mapped. The thread does not mention audio. — [linux-input v13 (ratatoskr mirror)](https://ratatoskr.run/linux-input/2026/08/17399481/t)
- An earlier separate "HID: switch2" driver (v2, Jan 2026) was later folded into hid-nintendo. — [linux-input v2 hid-switch2](https://ratatoskr.run/linux-input/2026/01/8938038/t)
- It is in mainline: torvalds/linux master has commits "HID: nintendo: Add preliminary Switch 2 controller driver", "HID: nintendo: Add rumble support for Switch 2 controllers" and "HID: nintendo: Add unified report format support" (dated 2026-10-06), plus a later fix "HID: nintendo-switch2-usb: Fix potential deadlock on teardown". Kconfig says: "Switch 2 controllers currently only support USB mode", and adds `NINTENDO_SWITCH2_USB` ("Wired Nintendo Switch 2 controller support"). — [torvalds/linux drivers/hid/Kconfig](https://github.com/torvalds/linux/blob/master/drivers/hid/Kconfig); [hid-nintendo.c](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-nintendo.c)
- The mainline driver caps rumble: `#define RUMBLE_MAX 450u`, with the comment "The highest rumble level for 'HD Rumble' is strong enough to potentially damage the controller". It uses fixed carriers `RUMBLE_HI_FREQ 0x187` and `RUMBLE_LO_FREQ 0x112`, "The units used are unknown". — [hid-nintendo.c](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-nintendo.c)
- There are Linux-side BLE audio planes in user space, not in the kernel: the PicoSwitch2 Linux companion lists "BlueZ planes in `Bluetooth/BluezCompanionAudio.cs`". That is the companion talking to the Pico dongle, not to the controller jack. — [PicoSwitch2 companions/linux/README.md](https://github.com/notsosaelin/PicoSwitch2/blob/main/companions/linux/README.md)

### Inferences
- A Linux path to the controller jack over BLE would need user-space GATT through BlueZ, with the same Opus CELT format as on Windows. The kernel exposes nothing for it.

### Gaps
- I did not find the exact mainline release (6.x/7.x tag) that first shipped the Switch 2 code; GitHub API rate limiting stopped the lookup.
- I did not search joycond or the BlueZ mailing list individually within the call budget, and found no hits about Switch 2 audio in general searches.

## Q4. SDL, Steam, Wine/Proton, Android, Dolphin, Cemu, Ryujinx forks: headset audio or haptic audio?

### Takeaway
SDL's Switch 2 HIDAPI driver is USB only, rejects Bluetooth outright, and has no audio or headset
code; its rumble is the same 5-byte encoded LF/HF frame. In this budget I found no Steam, Wine,
Android or emulator material about Switch 2 controller audio output.

### Cited Findings
- SDL: `HIDAPI_DriverSwitch2_InitBluetooth()` contains `// FIXME: Need to add Bluetooth support` and `return SDL_SetError("Nintendo Switch2 controllers not supported over Bluetooth");`. The driver claims the USB configuration interface through libusb. Grepping for headset, speaker or audio finds no audio code. — [SDL_hidapi_switch2.c](https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_switch2.c)
- SDL commit history for this file, newest first: "Add support for 'standard' Switch 2 report formats" (2026-11-17), sensor-counter fixes (2026-11-15), "Support SL/SR ..." (2026-02-24), "switch2: Preliminary rumble support" (2025-10-11). None mentions audio. — [SDL commits for SDL_hidapi_switch2.c](https://github.com/libsdl-org/SDL/commits/main/src/joystick/hidapi/SDL_hidapi_switch2.c)
- SDL's USB init sends `0a 91 00 08 00 14 00 00 01 ff ff ff ff ff ff ff ff 35 00 46 00 ...` ("Set rumble data?"). ndeadly calls 0x0A/0x08 "Send raw vibration data ... Format not yet fully understood". — [SDL_hidapi_switch2.c](https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_switch2.c); [ndeadly commands.md](https://github.com/ndeadly/switch2_controller_research/blob/master/commands.md)
- ndeadly: 0x0A/0x02 "Play vibration sample" has built-in samples that include beeps, for example 0x2 "High frequency buzz, followed by beep-beep alarm sound" and 0x6 "Short, high-frequency beep". jony25 thinks these explain the "sounds" heard in failed audio tests. — [ndeadly commands.md](https://github.com/ndeadly/switch2_controller_research/blob/master/commands.md); [jony25 AUDIO_RESEARCH.md](https://github.com/jony25/switch2-pro-controller-windows/blob/main/docs/AUDIO_RESEARCH.md)
- switch2-native-bridge presents BLE controllers to Steam "as wired Switch 2 Pro Controllers". It notes that headphone audio works over USB, where the controller is its own Windows Headphones/Microphone device, but not over Bluetooth. — [switch2-native-bridge](https://github.com/JeremyDeJong/switch2-native-bridge)
- USB audio has no hidden haptic channel: "The genuine Pro Controller 2 USB descriptor rules out a hidden haptic-audio channel: its speaker endpoint is ordinary 48 kHz, 16-bit, two-channel PCM. Nintendo actuator commands remain on independent HID report `0x02`." — [PicoSwitch2 docs/archive/AUDIO-INVESTIGATION.md](https://github.com/notsosaelin/PicoSwitch2/blob/main/docs/archive/AUDIO-INVESTIGATION.md)

### Inferences
- Since SDL and Steam handle Switch 2 controllers only over USB, Steam Input most likely does not touch BLE audio. Steam changelogs were not checked, so this is not verified.

### Gaps
- Steam client beta changelogs, Wine/Proton, Android (InputDevice / Bluetooth audio), Dolphin, Cemu and Ryujinx forks were not checked individually. My general searches found no Switch 2 controller audio material for them. This is an absence of results, not a confirmed absence.

## Q5. Nintendo patents on sending audio or haptic waveforms to controller actuators or headphones

### Takeaway
I found no Nintendo patent that describes a wire format for streaming audio or haptics to a
controller's actuators or headphone jack over Bluetooth.

### Cited Findings
- US 12,083,420 "Vibration control system", assigned to Nintendo (filed Feb 2022, granted Sep 10, 2024), describes wireless communication with left and right controllers and a linear vibration motor that "is not limited to this" (piezo or voice coil are possible). The search snippet shows no packet format. — [Justia US 12,083,420](https://patents.justia.com/patent/12083420)

### Gaps
- I did not read the full text of US 12,083,420, nor search later Nintendo filings (2025-2026) about Switch 2 audio jacks or "audio haptics".
