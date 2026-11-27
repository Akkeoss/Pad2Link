# Capture USB Switch 2 Pro Controller

- bcdUSB 0200, bcdDevice 0201 (version matérielle/firmware USB)
- Interfaces :
-   #0 alt 0 HID sub 0x00 : 0x81 interrupt 64o/4, 0x01 interrupt 64o/4
-   #1 alt 0 Vendor sub 0x00 : 0x02 bulk 64o/0, 0x82 bulk 64o/0
-   #2 alt 0 Audio sub 0x01 : -
-   #3 alt 0 Audio sub 0x02 : -
-   #3 alt 1 Audio sub 0x02 : 0x03 isochronous 192o/1
-   #4 alt 0 Audio sub 0x02 : -
-   #4 alt 1 Audio sub 0x02 : 0x83 isochronous 192o/1
- Chaînes USB : {'manufacturer': 'Nintendo', 'product': 'Switch 2 Pro Controller', 'serial': '<redacted>'}
- MS OS 1.0 : présent (vendor code 0x01)
- Descripteur de rapport HID : 97 octets (via sysfs) - Generic Desktop / Joystick-Gamepad (visible par DirectInput)
- Audio : unité 2 (source 1) [{'channel': 0, 'mute': {'cur': '00'}, 'volume': {'cur': '00 00', 'min': 'f0 d8', 'max': '0f 27', 'res': '01 00'}}]
- Audio : unité 5 (source 4) [{'channel': 0, 'mute': {'cur': '00'}, 'volume': {'cur': '00 00', 'min': '40 f0', 'max': '00 00', 'res': '01 00'}}]
- Audio : endpoint 0x03 (interface 3 alt 1), fréquence error: [Errno 32] Pipe error
- Audio : endpoint 0x83 (interface 4 alt 1), fréquence error: [Errno 32] Pipe error
