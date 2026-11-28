// Identifiers, UUIDs and constants for the Nintendo Switch 2 Pro Controller.
//
// Sources (reverse-engineered, not official):
//   - ndeadly/switch2_controller_research (bluetooth_interface.md, commands.md, memory_layout.md)
//   - SDL src/joystick/hidapi/SDL_hidapi_switch2.c (zlib)
#pragma once

#include <cstddef>
#include <cstdint>

namespace pad2link::protocol {

// --- Identity -----------------------------------------------------------------------------

inline constexpr std::uint16_t kNintendoVendorId = 0x057E;
inline constexpr std::uint16_t kSwitch2ProProductId = 0x2069;
inline constexpr std::uint16_t kNintendoBleCompanyId = 0x0553;  // BLE manufacturer data ID

// Official product name (nominative use, to identify the device in the UI).
inline constexpr const char* kControllerDisplayName = "Nintendo Switch 2 Pro Controller";

// --- Command framing ----------------------------------------------------------------------

enum class Transport : std::uint8_t {
    Usb = 0x00,
    Bluetooth = 0x01,
};

inline constexpr std::uint8_t kDirHostToDevice = 0x91;
inline constexpr std::uint8_t kDirDeviceToHost = 0x01;

// Command IDs (byte 0 of the command header).
namespace cmd {
inline constexpr std::uint8_t kNfc = 0x01;
inline constexpr std::uint8_t kFlash = 0x02;
inline constexpr std::uint8_t kInit = 0x03;
inline constexpr std::uint8_t kPower = 0x06;  // power: 06/02 off (verified), 06/03 reboot (never sent)
inline constexpr std::uint8_t kUnknown07 = 0x07;
inline constexpr std::uint8_t kChargingGrip = 0x08;
inline constexpr std::uint8_t kPlayerLeds = 0x09;
inline constexpr std::uint8_t kVibration = 0x0A;
inline constexpr std::uint8_t kBattery = 0x0B;
inline constexpr std::uint8_t kFeatureSelect = 0x0C;
inline constexpr std::uint8_t kFirmwareUpdate = 0x0D;  // NEVER forwarded: can brick the controller
inline constexpr std::uint8_t kFirmwareInfo = 0x10;
inline constexpr std::uint8_t kUnknown11 = 0x11;
inline constexpr std::uint8_t kPairing = 0x15;
inline constexpr std::uint8_t kAudioStream = 0x17;  // headset stream format (Bluetooth)
inline constexpr std::uint8_t kAudioOutput = 0x18;  // headset output mode and switch (Bluetooth)
}  // namespace cmd

// Subcommands (byte 3), grouped by command.
namespace sub {
// cmd::kFlash
inline constexpr std::uint8_t kFlashReadBlock = 0x01;   // fixed 0x40 bytes
inline constexpr std::uint8_t kFlashWriteBlock = 0x02;  // dangerous
inline constexpr std::uint8_t kFlashEraseSector = 0x03; // dangerous
inline constexpr std::uint8_t kFlashReadMemory = 0x04;  // variable length
inline constexpr std::uint8_t kFlashWriteMemory = 0x05; // dangerous
// cmd::kInit
inline constexpr std::uint8_t kInitBluetoothWake = 0x01;
inline constexpr std::uint8_t kInitBluetoothCancel = 0x02;
inline constexpr std::uint8_t kInitEnableUsbHidReports = 0x03;
inline constexpr std::uint8_t kInitSetPairingInfo = 0x07;   // dangerous
inline constexpr std::uint8_t kInitClearPairingInfo = 0x08; // dangerous
inline constexpr std::uint8_t kInitStorePairingInfo = 0x09; // dangerous
inline constexpr std::uint8_t kInitSelectReport = 0x0A;
inline constexpr std::uint8_t kInitUsb = 0x0D;
// cmd::kPower. 06/02 switches the controller off: verified over Bluetooth on 28/11/2026 (the link drops
// at once, unanswered; a button press switches it on again). ndeadly saw the console send it to USB
// controllers when it sleeps docked. 06/03 "Reboot controller?" follows a firmware update: never sent.
inline constexpr std::uint8_t kPowerOff = 0x02;
// cmd::kPlayerLeds
inline constexpr std::uint8_t kLedsSetMask = 0x07;
inline constexpr std::uint8_t kLedsFlash = 0x08;
// cmd::kVibration
inline constexpr std::uint8_t kVibrationPlaySample = 0x02;
inline constexpr std::uint8_t kVibrationRaw = 0x08;
// cmd::kFeatureSelect
inline constexpr std::uint8_t kFeatureInfo = 0x01;
inline constexpr std::uint8_t kFeatureSetMask = 0x02;
inline constexpr std::uint8_t kFeatureClearMask = 0x03;
inline constexpr std::uint8_t kFeatureEnable = 0x04;
inline constexpr std::uint8_t kFeatureDisable = 0x05;
// cmd::kFirmwareInfo
inline constexpr std::uint8_t kFirmwareVersion = 0x01;
// cmd::kPairing
inline constexpr std::uint8_t kPairExchangeAddresses = 0x01;
inline constexpr std::uint8_t kPairConfirmLtk = 0x02;
inline constexpr std::uint8_t kPairFinalize = 0x03;
inline constexpr std::uint8_t kPairExchangeKeys = 0x04;
// cmd::kAudioStream (17/01 and 17/03 without their data crash the controller)
inline constexpr std::uint8_t kAudioStreamFormat = 0x02;
// cmd::kAudioOutput (18/02 without its data crashes the controller)
inline constexpr std::uint8_t kAudioOutputQuery = 0x01;
inline constexpr std::uint8_t kAudioOutputMode = 0x03;
inline constexpr std::uint8_t kAudioOutputSwitch = 0x04;
}  // namespace sub

// Feature bits for cmd::kFeatureSelect.
namespace feature {
inline constexpr std::uint8_t kButtons = 0x01;
inline constexpr std::uint8_t kSticks = 0x02;
inline constexpr std::uint8_t kImu = 0x04;
inline constexpr std::uint8_t kUnknown08 = 0x08;
inline constexpr std::uint8_t kMouse = 0x10;  // Joy-Con only
inline constexpr std::uint8_t kRumble = 0x20;
inline constexpr std::uint8_t kMagnetometer = 0x80;

inline constexpr std::uint8_t kUsbDefault = 0x27;       // what SDL enables over USB
inline constexpr std::uint8_t kBluetoothDefault = 0x2F; // what the console enables over BLE
}  // namespace feature

// --- Reports ------------------------------------------------------------------------------

namespace report_id {
inline constexpr std::uint8_t kRumbleOutput = 0x02;
inline constexpr std::uint8_t kUnified = 0x05;
inline constexpr std::uint8_t kPro = 0x09;
}  // namespace report_id

// --- Bluetooth LE GATT (custom 128-bit UUIDs) ----------------------------------------------

namespace gatt {
inline constexpr const char* kService = "ab7de9be-89fe-49ad-828f-118f09df7fd0";
inline constexpr const char* kSystemService = "00c5af5d-1964-4e30-8f51-1956f96bd280";  // usage unknown
inline constexpr const char* kSystemWrite = "00c5af5d-1964-4e30-8f51-1956f96bd282";    // the console writes 01 00 first
inline constexpr const char* kInputUnified = "ab7de9be-89fe-49ad-828f-118f09df7fd2";     // report 0x05
inline constexpr const char* kInputPro = "7492866c-ec3e-4619-8258-32755ffcc0f8";         // report 0x09
inline constexpr const char* kInputProHeadset = "7492866c-ec3e-4619-8258-32755ffcc0f9";  // 0x09 + mic audio (fw >= 2.0.0)
inline constexpr const char* kRumbleOutput = "cc483f51-9258-427d-a939-630c31f72b05";
inline constexpr const char* kHeadsetOutput = "cc483f51-9258-427d-a939-630c31f72b06";    // format unknown (research)
inline constexpr const char* kCommandWrite = "649d4ac9-8eb7-4e6c-af44-1ea54fe5f005";
inline constexpr const char* kRumbleAndCommand = "3dacbc7e-6955-40b5-8eaf-6f9809e8b379";
inline constexpr const char* kUnknownAndCommand = "3dacbc7e-6955-40b5-8eaf-6f9809e8b380";  // carries a command too
inline constexpr const char* kUnknownOutput = "ab7de9be-89fe-49ad-828f-118f09df7fdf";       // write, format unknown
inline constexpr const char* kUnknownInput = "ab7de9be-89fe-49ad-828f-118f09df7fde";        // notify, format unknown
inline constexpr const char* kUnknownNotify = "d3bd69d2-841c-4241-ab15-f86f406d2a80";       // notify, format unknown
inline constexpr const char* kLargeCommand = "4147423d-fdae-4df7-a4f7-d23e5df59f8d";
inline constexpr const char* kCommandResponse = "c765a961-d9d8-4d36-a20a-5315b111836a";
inline constexpr const char* kExtendedResponse = "506d9f7d-4278-4e95-a549-326ba77657e0";
inline constexpr const char* kReportRateDescriptor = "679d5510-5a24-4dee-9557-95df80486ecb";

// Extended responses carry this many zero bytes before the command header.
inline constexpr std::size_t kExtendedResponsePrefix = 0x0E;
}  // namespace gatt

// --- USB ----------------------------------------------------------------------------------

namespace usb {
inline constexpr std::uint8_t kHidInterface = 0;
inline constexpr std::uint8_t kCommandInterface = 1;  // vendor class, bulk
inline constexpr std::uint8_t kHidInEndpoint = 0x81;
inline constexpr std::uint8_t kHidOutEndpoint = 0x01;
inline constexpr std::uint8_t kBulkOutEndpoint = 0x02;
inline constexpr std::uint8_t kBulkInEndpoint = 0x82;
inline constexpr std::size_t kPacketSize = 64;
}  // namespace usb

// --- Flash layout -------------------------------------------------------------------------

namespace flash {
inline constexpr std::uint32_t kFactoryInfo = 0x13000;          // serial at +2 (16 chars)
inline constexpr std::uint32_t kFactoryGyroBias = 0x13040;      // float32 at +4/+8/+12
inline constexpr std::uint32_t kFactoryLeftStick = 0x13080;     // stick calibration at +0x28
inline constexpr std::uint32_t kFactoryRightStick = 0x130C0;    // stick calibration at +0x28
inline constexpr std::uint32_t kFactoryAccelBias = 0x13100;     // float32 at +12/+16/+20
inline constexpr std::uint32_t kUserMotionCalibration = 0x1FC000;
inline constexpr std::uint32_t kUserLeftStick = 0x1FC040;       // magic B2 A1, calibration at +2
inline constexpr std::uint32_t kUserRightStick = 0x1FC080;      // per SDL (research doc says 0x1FC060: to verify)
inline constexpr std::uint32_t kPairingInfo = 0x1FA000;

inline constexpr std::size_t kBlockSize = 0x40;
inline constexpr std::size_t kStickCalibrationOffset = 0x28;
inline constexpr std::size_t kMaxReadUsb = 0x50;
inline constexpr std::size_t kMaxReadBluetooth = 0x4F;
inline constexpr std::uint8_t kUserCalibrationMagic0 = 0xB2;
inline constexpr std::uint8_t kUserCalibrationMagic1 = 0xA1;
}  // namespace flash

}  // namespace pad2link::protocol
