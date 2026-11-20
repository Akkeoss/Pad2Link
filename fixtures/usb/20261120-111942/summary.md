# Capture USB Switch 2 Pro Controller

- bcdUSB 0200, bcdDevice 0101 (version matérielle/firmware USB)
- Interfaces :
-   #0 alt 0 HID sub 0x00 : 0x81 interrupt 64o/4, 0x01 interrupt 64o/4
-   #1 alt 0 Vendor sub 0x00 : 0x02 bulk 64o/0, 0x82 bulk 64o/0
- Chaînes USB : {'manufacturer': 'Nintendo', 'product': 'Pro Controller', 'serial': '<redacted>'}
- MS OS 1.0 : présent (vendor code 0x01)
- Descripteur de rapport HID : 97 octets (via sysfs) - Generic Desktop / Joystick-Gamepad (visible par DirectInput)
- Firmware manette : 1.1.5 (Pro Controller) -> audio Bluetooth IMPOSSIBLE (< 2.0.0)
- Rapports HID : 376 reçus, ~125 Hz, IDs ['0x09']
- Vibration (rapport 0x02 USB) : OK
- Boutons : tous conformes au mapping
- Stick gauche : x 377..3613, y 570..3663
- Stick droit : x 515..3659, y 439..3685
- Octet casque observé : ['0x1']
- IMU : 188 rapports 0x09 et 188 rapports 0x05 enregistrés
