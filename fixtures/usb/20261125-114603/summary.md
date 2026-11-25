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
- Firmware manette : 2.1.11 (Pro Controller) -> audio Bluetooth POSSIBLE (>= 2.0.0)
- Rapports HID : 376 reçus, ~125 Hz, IDs ['0x09']
