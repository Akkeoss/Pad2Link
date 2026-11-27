# Switch 2 Pro Controller hardware, audio DSP and likely headset audio format (research as of 2026-11-27)

Scope note: the Switch 2 Pro Controller's model number is **BEE-008** (FCC ID **BKEBEE008**), not HEG-013. "HEG" is the console's prefix (the console's FCC test report is filed under BKEHEG001). Sources below.

## 1. Teardowns: which chips are on the Pro Controller 2 board?

### Takeaway
Every source that names chips puts a **MediaTek MT3689BCA** "Bluetooth SoC" (ARM-based, also used in both Joy-Con 2) on the main board, plus an **NXP PN7160** NFC controller. I found no public teardown that names a separate audio codec, DSP, flash chip or LRA driver on the Pro Controller 2. The FCC internal photos have their chip markings blanked out.

### Cited Findings
- The controller is model BEE-008. Its main board is "BEE-FKC-MAIN-01", and its listed components are "SoC: MediaTek MT3689BCA" and "NFC: NXP PN71602". No other parts are listed — [switchbrew, Switch 2: Pro Controller](https://switchbrew.org/wiki/Switch_2:_Pro_Controller)
- "The main controller IC on the primary PCB is an ARM-based MediaTek MT3689BCA Bluetooth SoC", "also used in the Switch 2's Joy-Cons". The teardown source is credited as "VK's Channel, YouTube". Published 2025-06-14 — [Hackaday](https://hackaday.com/2025/06/14/the-switch-2-pro-controller-prepare-for-glue-and-fragile-parts)
- iFixit's Switch 2 Chip ID guide (2025-06-10) covers the console and the Joy-Con 2, not the Pro Controller. Joy-Con 2: "MediaTek MT3689BCA Bluetooth SoC", Analog Devices MAX98388 class-D audio amplifier, NXP PN7160B1HN/C100 NFC controller, TI BQ25618 charger, TDK ICM-42607-PN IMU, AKM AK09919C compass. Console: "MediaTek MT3681AEN Wi-Fi and Bluetooth controller", plus a Realtek ALC5658 audio codec and an Intelligo IG2200 audio/voice processor on the console board — [iFixit Nintendo Switch 2 Chip ID](https://www.ifixit.com/Teardown/Nintendo+Switch+2+Chip+ID/188725)
- switch2brew lists the same set for Joy-Con 2 boards BEE-JCL-MAIN-01 and BEE-JCR-MAIN-01: MT3689BCA SoC, ICM-42670-P IMU, AK09919C compass, BQ25618 PMIC, MAX98388 amplifier, and PN71602 NFC on the right Joy-Con only. It lists no flash, codec or DSP — [switch2brew Joy-Con 2](https://switch2brew.org/wiki/Joy-Con_2)
- GameTraderZero's teardown names no chips. It says the audio jack and amiibo antenna are now replaceable, unlike the previous Pro Controller where these were "often integrated into the main board", and that the battery is about 20% smaller. Undated; image metadata suggests about June 2025 — [GameTraderZero](https://gametraderzero.com/pages/switch-2-pro-controller-tear-down-what-s-new-about-nintendo-s-new-controller)
- iFixit's Pro Controller teardown focuses on repairability: potentiometer sticks, not Hall effect, and a hard-to-replace battery. The coverage I found names no chips — [Notebookcheck on iFixit teardown](https://www.notebookcheck.net/iFixit-slams-Nintendo-Switch-2-Pro-Controller-repairability-build-quality-and-lack-of-Hall-effect-sticks.1056513.0.html); [iFixit device page](https://www.ifixit.com/Device/Nintendo_Switch_2_Pro_Controller)
- The EE Times Japan / TechanaLye (Fomalhaut Techno Solutions) Switch 2 teardown (2025-06-25) covers the console main board, not the controllers — [EE Times Japan](https://eetimes.itmedia.co.jp/ee/articles/2506/26/news019_2.html)
- I viewed the FCC internal photos myself (exhibit "04 STC_Internal Photo", released 2025-06-05). The front of the "Wireless module PCB" carries a large square package labelled "Bluetooth IC" with a crystal next to it, and a QFN labelled "NFC IC". The rear carries an unlabelled QFN of about 48 pins in the middle of the board, plus power parts. All markings are blank or illegible at this resolution. The PCB silkscreen shows Japanese radio certification "R 007-AM0217" and "総務省指定 第EC-24009号" — [FCC internal photos BKEBEE008](https://fccid.io/BKEBEE008/Internal-Photos/04-STC-Internal-Photo-8159882)
- A GitHub issue asks whether mtkclient can dump the MT3689BCA, describing it as a "non-Android MediaTek IoT SoC" that appears to run an RTOS, likely on ARM Cortex-M. This is a community question, not a confirmed result. I saw it only as a search snippet; the page returned 404 when fetched — [mtkclient issue #1500](https://github.com/bkerler/mtkclient/issues/1500)
- Project-internal (Pad2Link `docs/PLAN.md`, read-only flash read over USB): the controller flash holds a DSP region at offset `0x175000` that starts with `DSPH`. It is about 200 KB with an entropy of 7.4 bits/byte, and its only readable string is `MT3616A0 DSP`. The main firmware is encrypted. The flash is 2 MB according to the project.

### Inferences
- The "Bluetooth IC" in the FCC photo is most likely the MT3689BCA. If the 2 MB flash is not visible as a separate package, it is probably inside the MT3689 package (SiP) or stacked. This is unverified.
- The unidentified rear QFN of about 48 pins might be the headphone/mic audio codec, a haptics (HD Rumble 2) driver, or a co-processor. Nothing in the sources identifies it. The Joy-Con 2 uses an Analog Devices MAX98388 class-D amplifier to drive its actuator, so the Pro Controller may use a similar part for its LRAs.
- The DSP image's self-identification as "MT3616A0 DSP" while the SoC is marked MT3689BCA suggests that the MT3689 reuses the DSP subsystem, or at least the DSP firmware base, of MediaTek's MT3616. The MT3616 is the DualSense chip (section 3).

### Gaps
- No die shot, TechInsights report or board-level chip ID exists for the Pro Controller 2 in public sources I could find. TechInsights results were not accessible.
- The headphone jack circuitry is not identified anywhere: no codec part number, amplifier or detection IC. Nintendo only specifies a "3.5mm 4-pole stereo mini-plug (CTIA standard)" ([Nintendo support](https://support.nintendo.com/sg/switch2/accessory/controller/pro-controller/index.html)).
- No 4Gamer or Chinese teardown blog naming Pro Controller 2 chips was found.

## 2. FCC filings for the Pro Controller 2 (BKEBEE008)

### Takeaway
The FCC filing (grant 2025-03-31) shows a dual-mode radio: **Bluetooth LE with both 1M and 2M PHY**, Bluetooth BR/EDR (GFSK, π/4-DQPSK, 8-DPSK) and 13.56 MHz NFC. It says nothing about audio or LE Audio. The block diagram, operational description and schematics are under long-term confidentiality.

### Cited Findings
- Grantee Nintendo Co., Ltd., TCB UL Verification Services. Three grants dated 2025-03-31: DTS 2402–2480 MHz (0.0047 W), DSS 2402–2480 MHz (0.0047 W), and a 13.56 MHz low-power transmitter. Grant note: "This device has a 1 MHz and 2 MHz bandwidth mode for Bluetooth Low Energy." Exhibits "07 LTC_Block Diagram", "08 LTC_Operational Description" and "09 LTC_Schematics" are listed without download (long-term confidential). Internal and external photos and user manuals were released 2025-06-05 — [fccid.io BKEBEE008](https://fccid.io/BKEBEE008)
- DTS test report No. 15116658S-A by UL Japan (Shonan EMC Lab), issued October 29, 2024. "Description of EUT: Game controller", "Model Number of EUT: BEE-008", sample "Engineering prototype", received May 21, 2024, tested June 24 to October 4, 2024 — [FCC DTS test report](https://fccid.io/BKEBEE008/Test-Report/03-FCC-Test-Report-DTS-8159835)
- Radio specification in the same report: "Bluetooth (Low Energy) … Type of Modulation GFSK … Antenna Gain 3.24 dBi"; "Bluetooth (BR/BDR) … FHSS (GFSK, π/4 DQPSK, 8 DPSK)"; "RFID … 13.56 MHz … ASK". Rating: DC 5 V from the connector, DC 3.87 V from the Li-ion battery — [FCC DTS test report](https://fccid.io/BKEBEE008/Test-Report/03-FCC-Test-Report-DTS-8159835)
- Operating modes tested: "Bluetooth Low Energy (BT LE) 1M-PHY Uncoded PHY (1M-PHY), Maximum Packet Size, PRBS9" and "… 2M-PHY Uncoded PHY (2M-PHY) …". Test firmware: "InspectionFwPackage Version: V0.15.0 (Date: 2024.05 21, Storage location: EUT memory)". No Coded PHY was tested, and no audio, isochronous or LE Audio mode is mentioned — [FCC DTS test report](https://fccid.io/BKEBEE008/Test-Report/03-FCC-Test-Report-DTS-8159835)
- The FCC filing was reported in April 2025 as revealing the Pro Controller's headphone jack — [TechRadar](https://www.techradar.com/gaming/nintendos-latest-fcc-filing-hints-at-a-nintendo-switch-2-pro-controller-featuring-a-headphone-jack); [Notebookcheck](https://www.notebookcheck.net/Nintendo-Switch-2-Pro-Controller-pictured-with-headphone-jack-in-new-FCC-filing.991113.0.html)

### Inferences
- The 2M PHY is certified, so the console could use LE 2M for headset audio throughput. Opus stereo at 160 kbps, as on the DualSense, would fit easily. The FCC data does not show which PHY the console actually uses.
- FCC tests cover every mode the radio can emit, so the BR/EDR certification shows only that the MT3689 is dual-mode. It does not prove that the console uses Classic Bluetooth for audio. Per the project, the console link is BLE.
- An FCC report would never list LE Audio or ISO channels anyway: it tests RF modes, not profiles. Its absence is not evidence either way.

### Gaps
- The operational description, block diagram and schematics would name the audio path, but they are confidential and not public.
- I did not open the DSS reports, SAR reports or user manual exhibits beyond the metadata. The DSS reports returned 403 through WebFetch; the PDFs can be downloaded with a browser user agent.

## 3. What are the MT3616 / MT3689 / MT36xx chips and their DSP? Codecs, LE Audio, SDK, other products

### Takeaway
**MT3616** is the MediaTek SoC inside Sony's DualSense, rebranded as SIE CXD90064GG and reportedly running an ARM Cortex-M4 plus an "N9" DSP core. The DualSense streams headset and speaker audio over Bluetooth as **Opus** (CELT, 48 kHz). MT3689 (Switch 2 controllers) and MT3681 (Switch 2 console) are custom or undocumented parts. I found no public datasheet or SDK and no official codec list for any of them, and no MT36xx in earbuds. The claims that they are "LE Audio capable" come from a blog and are unsourced.

### Cited Findings
- psdevwiki (search snippet; the page returned 403 to my fetches): "SIE CXD9006GG Main MCU+DSP (a rebranded MediaTek MT3616XXX (No more info about this chip yet except it runs ARM Cortex M4 & N9 DSP Core)" — [PS5 Developer wiki, DualSense](https://www.psdevwiki.com/ps5/DualSense)
- An Actronika teardown blog identified the DualSense main microcontroller as "SIE CXD90064GG", "a rebranded MediaTek MT3616 System-in-Package". This comes from a search snippet; the actronika.com domain now serves spam, so the original cannot be re-checked. A GIMX GitHub thread treats CXD90064 and MT3616 as the same chip based on matching PCB layouts (search snippet) — [Actronika blog](https://www.actronika.com/post/whats-under-the-hood-of-the-dualsense); [GIMX issue #672](https://github.com/matlo/GIMX/issues/672?timeline_page=1)
- DualSense Bluetooth audio, reverse engineered by the community: "Opus, 48 kHz stereo, CBR 160 kbps → exactly 200 bytes/frame"; "512 input samples → resampled to 480 → sent every 10.667 ms"; output report 0x36 (398 bytes) with sub-packets config 0x11, state 0x10, haptics 0x12, speaker 0x13. "Headphone jack: sub-packet 0x16 replaces 0x13". Microphone: "48 kHz mono Opus in 10 ms frames" in input report 0x31. "Sony's official position is that the DualSense speaker only works over USB." Credited upstream: DS5_Bridge and DS5Dongle — [LinuxAudio4Dualsense5](https://github.com/ebraminio/LinuxAudio4Dualsense5)
- A second project, decoding a captured PS5 console stream: speaker report 0x39 holds a "config packet, two Opus frames (packet 0x15), two haptic blocks, and the frame counter". 0x16 is the Opus packet for the headset jack. The captured TOC byte reads as "CELT, fullband, 10 ms, stereo". The older DS4 used SBC (report 0x17, four SBC frames) — [dualwave](https://github.com/jpbjesus/dualwave)
- ninpatentswatch (2025-06-12, page dated 2025-08-27): "MediaTek MT3681AEN (Switch 2's Bluetooth chip) and MT3689BCA (controller's Bluetooth chip) are supposedly LE Audio capable". No source is given for that claim — [ninpatentswatch, No LE Audio](https://ninpatentswatch.com/2025/08/27/le-audio/)
- A Spanish forum thread (search snippet only, not fetched) said MT36xx model numbers are often assigned to custom products and that public information on MT3681 and MT3689 is scarce — [elotrolado.net thread](https://www.elotrolado.net/hilo_switch-2-hilo-para-conversar-sobre-la-nueva-consola-de-nintendo-noticias-rumores-hardware-etc_2298311_s27300)
- Searches for "MT3616" and "MT3689" datasheets returned only the console and controller references above and unrelated parts (Skyworks MT3616-97/99 RF parts, Eclipse Magnetics MT3616) — [Octopart MT3616](https://octopart.com/mt3616-eclipse+magnetics-113861471)
- Family context, MediaTek: the MT2533D (2017) Bluetooth 4.2 headset SiP pairs an ARM Cortex-M4 MCU (up to 208 MHz) with a separate audio DSP (128 KB IRAM, 250 KB DRAM, 96 KB SRAM) for speech enhancement. MediaTek audio SoCs have used a Cortex-M4 plus DSP split for years — [CNX Software](https://www.cnx-software.com/2017/01/09/mediatek-mt2533d-is-a-bluetooth-4-2-sip-for-smart-headphones-hands-free-systems/)
- Family context, Airoha (MediaTek subsidiary): the AB1585 is described as a flagship chip with LE Audio, Bluetooth 5.3 and "a built-in HiFi 5 DSP". The AB1565/AB1568 "supports the latest LE Audio and Bluetooth 5.3". Airoha's LE Audio qualification was announced in 2022 — [TechPowerUp, Airoha LE Audio certification](https://techpowerup.com/297166/airoha-sets-10-year-milestone-with-bluetooth-le-audio-certification); [audioXpress](https://audioxpress.com/news/airoha-confirms-bluetooth-le-audio-certification-and-chips-to-be-available-h1-2023)
- Public Airoha SDK documentation (the older IoT SDK for RTOS Bluetooth developer's guide) lists A2DP SBC and AAC. The BT Audio SDK for AB155x exists, but its codec documentation sits behind Airoha's developer portal — [Airoha IoT SDK for RTOS Bluetooth Developer's Guide](https://usermanual.wiki/Document/AirohaIoTSDKforRTOSBluetoothDevelopersGuide.1327173731/html)
- Cadence licensed Fraunhofer's LC3 for its Tensilica HiFi DSPs, the cores commonly used in BT audio SoCs. The HiFi 1 adds instructions targeting LC3 — [eeNews Europe](https://www.eenewseurope.com/en/cadence-tensilica-hifi-dsps-with-lc3-for-bluetooth-le-audio/); [All About Circuits](https://www.allaboutcircuits.com/news/cadences-hifi-1-digital-signal-processor-leverages-new-lc3-codec-for-improved-audio-systems/)

### Inferences
- MediaTek's MT36xx line looks like a game-controller family: the MT3616 in the DualSense and the MT3689 in the Joy-Con 2 and Pro Controller 2, with the MT3681 as the console-side Wi-Fi/BT combo. These parts are not sold in earbuds as far as public sources show. The `MT3616A0 DSP` string in the Pro Controller 2 flash fits a shared DSP firmware base between the DualSense chip and the Nintendo chip.
- The DualSense's MT3616 DSP demonstrably runs Opus (CELT, 48 kHz, 10 ms frames) in both directions over Bluetooth, and the Pro Controller 2 microphone uplink is also Opus CELT fullband (TOC `0xF8`, 20 ms, mono, 48 kHz; project finding). So the controller's DSP almost certainly contains an Opus/CELT decoder. Opus is therefore the strongest candidate for the downlink, ahead of LC3. A generic Cadence/Airoha BT-audio DSP could also have an LC3 decoder, but nothing ties LC3 to this firmware.
- "N9" in the psdevwiki description may refer to an Andes N9-class core, which MediaTek uses as an MCU in its Wi-Fi/BT firmware, rather than a Cadence HiFi DSP. This is unconfirmed.

### Gaps
- No MT3616, MT3689 or MT3681 datasheet, product brief or SDK document is public. No public codec list exists for their DSP.
- I found no evidence of LC3, LC3plus, SBC, mSBC or AAC support on the MT36xx DSP, and none of an LE Audio ISO (CIS/BIS) implementation in the Nintendo controllers.
- The psdevwiki DualSense page and the Actronika page could not be fetched directly: one returned 403, the other's domain has been taken over by spam. Their quotes come from search snippets.

## 4. Statements, press or measurements about the controller's headphone audio codec over Bluetooth

### Takeaway
Nintendo has never named a codec. Nintendo's only official statement is the "Stable / Low Latency" audio mode for a wirelessly connected Pro Controller (system 21.0.0, 2025-11-11). The only article that names LC3 for the controller is ninpatentswatch's September 2026 post. It infers LC3 from circumstantial evidence and measured nothing on the controller itself. Community reverse engineering points to Opus.

### Cited Findings
- Nintendo's 21.0.0 notes (2025-11-11): "The ability to change the audio mode for a wirelessly connected Nintendo Switch 2 Pro Controller was added." Low Latency "will reduce audio latency when compared to 'Stable'" but "may be more subject to interference in some wireless environments." The mode requires a controller firmware update — [Nintendo Life](https://www.nintendolife.com/news/2025/11/psa-dont-forget-to-update-your-switch-2-pro-controller); [Nintendo support, audio settings](https://www.nintendo.com/en-za/Support/Troubleshooting/How-to-Adjust-the-Audio-Settings-on-Nintendo-Switch-2-2843845.html)
- ninpatentswatch, 2025-06-12: "I confirmed that Switch 2's Bluetooth audio does not support LE Audio and its low latency LC3 codec yet". Sony's app showed AAC with a WH-1000XM6. The controller's wired jack showed "noticeable latency", which the author read as evidence that it does not use LC3. The latency judgement is subjective, with no numbers — [ninpatentswatch, No LE Audio](https://ninpatentswatch.com/2025/08/27/le-audio/)
- ninpatentswatch, 2026-09-08, reversing the earlier view: the Pro Controller 2 jack likely uses LC3 because (a) the MediaTek chips are "capable of LC3", (b) the Stable/Low Latency choice resembles some LC3 products, and (c) Rhythm Heaven Groove timing through the controller "feels like" the non-GMAP LC3 setups tested. No latency was measured on the controller. Reference measurements via FlooGoo FlooCast: LC3 non-GMAP 42.5 ms, LC3 GMAP (FMA120 with WH-1000XM6) 22.5 ms, aptX Adaptive 45.0 ms; system BT audio is SBC/AAC at "100-250ms". The post gives no frame duration, bitrate, Opus, LC3plus or CIS/BIS details — [ninpatentswatch, Low Latency Bluetooth Audio Solutions for Switch 2](https://ninpatentswatch.com/2026/09/08/low-latency-bluetooth-audio-solutions-for-switch-2/)
- switch2-native-bridge (patch notes up to 0.9.3, 2026-11-02): "Headphone jack audio doesn't work over Bluetooth" but does over USB, where the controller appears as Windows Headphones and Microphone devices. "The controller's Bluetooth audio format is undocumented". "The silence frames on that channel look like Opus (F8 FF FE)". "Working it out needs a capture of a real Switch 2 sending audio to the controller." "On firmware 2.1.4 the audio channel replaces the normal input stream while it's on" — [switch2-native-bridge](https://github.com/JeremyDeJong/switch2-native-bridge)
- Low-quality sources (SEO guides, an Alibaba buying guide, a Nintendo Reporters piece) assert LC3 support or quote latencies for Switch 2 without any measurement — [Nintendo Reporters](https://www.nintendoreporters.com/en/news/nintendo-switch-2/how-bluetooth-52-on-nintendo-switch-2-unlocks-a-better-handheld-audio-experience/)

### Inferences
- `F8 FF FE` is the standard 3-byte libopus digital-silence packet. TOC `0xF8` means CELT-only, fullband, 20 ms, mono, one frame. Together with the project's decoded Opus microphone uplink, this shows the controller's BLE audio channel carries Opus at least in the controller-to-host direction. Whether the downlink uses the same configuration is not established.
- A Stable/Low Latency switch does not imply LC3. On an Opus-over-GATT/L2CAP design it could equally map to a jitter-buffer depth, an Opus frame duration (20 ms vs 10 ms or 5 ms), the connection interval, or retransmission and flush settings. Nintendo's interference caveat fits less buffering or fewer retries.

### Gaps
- No latency measurement of the Pro Controller 2 jack (Stable vs Low Latency) has been published.
- No public capture of console-to-controller headset audio over BLE exists, by the bridge author's own statement.
- I found no Nintendo patent that names the codec. A targeted Google Patents search on controller headphone audio was not completed within the tool budget.

## 5. Synthesis: what format does the console most likely use for headset audio to the Pro Controller 2?

### Takeaway
On the current evidence, **Opus (CELT mode, 48 kHz) carried in the proprietary BLE GATT/HID-style audio channel** is far more likely than LE Audio LC3 or LC3plus over ISO channels. The evidence is the shared MT3616 DSP lineage with the DualSense, whose BT headset audio is Opus 48 kHz stereo CELT in 10 ms frames at CBR 160 kbps, and the controller's own Opus uplink. The LC3 hypothesis rests only on circumstantial blog reasoning.

### Cited Findings
- DualSense (MT3616) headset jack audio over BT = Opus packet 0x16, 48 kHz stereo CELT, 10 ms TOC, CBR 160 kbps, 200 bytes per frame — [LinuxAudio4Dualsense5](https://github.com/ebraminio/LinuxAudio4Dualsense5); [dualwave](https://github.com/jpbjesus/dualwave)
- Pro Controller 2 BLE audio-channel silence frames "look like Opus (F8 FF FE)" — [switch2-native-bridge](https://github.com/JeremyDeJong/switch2-native-bridge)
- LC3 for the controller is inferred, not measured — [ninpatentswatch 2026-09-08](https://ninpatentswatch.com/2026/09/08/low-latency-bluetooth-audio-solutions-for-switch-2/)
- The FCC filing shows LE 1M and 2M PHY and nothing audio-specific — [FCC DTS test report](https://fccid.io/BKEBEE008/Test-Report/03-FCC-Test-Report-DTS-8159835)

### Inferences
- Parameters worth trying first, by analogy with the DualSense: Opus CELT fullband, 48 kHz, **stereo**, 10 ms frames, CBR around 160 kbps, i.e. about 200 bytes per 10 ms frame. RFC 6716 TOC byte = (config << 3) | (stereo << 2) | code: CELT FB 5 ms = config 29 gives `0xE8` mono / `0xEC` stereo; 10 ms = config 30 gives `0xF0` / `0xF4`; 20 ms = config 31 gives `0xF8` / `0xFC`. The DualSense capture's "CELT, fullband, 10 ms, stereo" corresponds to TOC `0xF4`. That is too large for one small report, so it is probably split across several notifications or writes like the 2 × 50-byte uplink. The DualSense precedent also suggests a frame period derived from 512-sample blocks resampled to 480 (10.667 ms cadence).
- The project's own observed audio-setup command (`17/02` = `80 bb 00 00 02 f0 00` → 48000 Hz, 2 channels, 240 samples) would match **48 kHz stereo with 5 ms (240-sample) frames**. That is consistent with Opus CELT 5 ms (config 29) and with a "Low Latency" mode, and inconsistent with LC3, whose standard frames are 7.5 or 10 ms. LC3plus allows 5 ms and 2.5 ms, but the project already tested LC3plus 5 ms without result. This is my inference, not a sourced fact.
- LE Audio ISO (CIS) is unlikely to be the transport. The controller's input and audio share one stream ("the audio channel replaces the normal input stream"), and the mic arrives as GATT notifications, which points to a proprietary ACL-based channel rather than isochronous channels.

### Gaps
- No direct capture of console-to-controller audio exists to confirm the codec, frame size, channel count, bitrate or packet layout.
- No documentation of the `MT3616A0 DSP` firmware exists. Its compressed or packed image (200 KB, entropy 7.4) names no codec. Searching a decompressed image for the Opus/CELT tables (e.g. `eband5ms`, the CELT 48 kHz mode tables) or LC3 tables would settle which decoders exist.
