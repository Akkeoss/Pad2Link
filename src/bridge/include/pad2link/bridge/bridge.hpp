// Bluetooth to virtual USB bridge: the controller reached over Bluetooth appears to Windows,
// Steam and games as a Switch 2 Pro Controller plugged over USB.
//
//   inputs   notification -> report ID added by the transport -> padded to 64 bytes -> virtual
//            interrupt IN, completed at once by the USB/IP server (no buffering, no polling)
//   commands host bulk OUT -> safety policy -> transport byte 00 -> 01 -> controller -> answer
//            01 -> 00 -> virtual bulk IN. USB-only commands are answered locally: 03/0A (select
//            report, which also moves the Bluetooth subscription) and 03/0D (start HID output).
//            Flash reads and firmware info are served from a cache filled over Bluetooth before
//            the virtual device appears: SDL reads calibration first and waits only 100 ms per
//            answer, without checking which block it got, so a late answer would shift every
//            following one (the left stick got the gyro block). Other commands get the
//            controller's answer if it comes within kForwardDeadlineMs, else the captured answer.
//   rumble   host output report 0x02 -> controller, newest report wins.
//   headset  the host opens the virtual headphones (interface 3, alternate setting 1) -> the
//            console's headset sequence to the controller (18/04 01, 18/03 07, 17/02), sent on
//            the command thread between host commands and never answered to the host -> the
//            app is told to stream (on_headset); closing them stops the stream, then 18/04 00.
//            The audio itself (PCM from the virtual device -> Opus -> ...2b06) is the app's.
//   micro    the host opens the virtual microphone (interface 4, alternate setting 1) -> the
//            transport adds the headset report (microphone on) -> 100-byte Opus packets to the
//            app (on_microphone), which decodes them into the virtual device. Closed: off again,
//            so that the radio only carries the microphone while someone records.
//
// DirectInput reads report 0x09 through the real HID descriptor (Y and Rz as 0..4095) and
// expects "up" to be the small values, but the controller sends "up" as the large ones, so both
// vertical axes looked upside down in joy.cpl (a reversed logical range in the descriptor is not
// understood by Windows). The bridge therefore inverts both vertical axes in report 0x09, unless
// the host itself selected report 0x09 with 03/0A: that is an SDL client, which reads the raw
// Nintendo values and inverts them itself. Report 0x05 (Steam) is never modified.
//
// Commands and rumble run on their own threads so that a Bluetooth round trip (tens of ms)
// never holds up the USB/IP connection. Portable: no OS headers.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "pad2link/protocol/headset_audio.hpp"
#include "pad2link/protocol/calibration.hpp"
#include "pad2link/protocol/commands.hpp"
#include "pad2link/transport/transport.hpp"
#include "pad2link/usb_emu/switch2_device.hpp"

namespace pad2link::bridge {

class Bridge {
public:
    static constexpr std::size_t kUsbReportSize = 64;
    static constexpr unsigned kPrefetchTimeoutMs = 1000;
    static constexpr unsigned kForwardDeadlineMs = 80;  // SDL waits 100 ms for an answer
    static constexpr unsigned kPowerReadMs = 250;

    using LogHandler = std::function<void(const std::string&)>;
    // true: the controller accepted the headset sequence, stream now; false: stop streaming.
    using HeadsetHandler = std::function<void(bool stream)>;
    // One 100-byte Opus packet (48 kHz mono, 20 ms), on the transport's thread.
    using MicrophoneHandler = std::function<void(const protocol::MicPacket&)>;
    // Every input report as the controller sends it (USB framing, before the vertical axes are
    // rewritten for DirectInput), on the transport's thread: keep it short.
    using InputHandler = std::function<void(const transport::InputReport&)>;

    Bridge(transport::Transport& controller, usb_emu::Switch2Device& device);
    ~Bridge();
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;

    // Starts the controller's input reports and hooks the virtual device.
    bool start(std::string& error);
    void stop();

    void on_log(LogHandler handler);
    // Called on the command thread. Set before start().
    void on_headset(HeadsetHandler handler);
    // Keeps the headphone output on (sequence sent, stream running on idle packets) even while the
    // host does not play on the virtual headphones: the controller opens its jack about 0.5 s
    // after the stream starts, which would cut the start of short sounds.
    void set_headset_ready(bool ready);
    // The controller plays its audio over USB (cable plugged in) while its Bluetooth link stays:
    // 18/04 00 would silence it there too (27/11/2026: no sound over USB after the handover), so
    // it is not sent, and 18/04 01 is sent again if it was.
    void set_usb_audio(bool usb);
    void on_microphone(MicrophoneHandler handler);
    // Set before start().
    void on_input(InputHandler handler);
    // Makes the controller noticeable: its LEDs blink and it vibrates three times, then the player
    // LEDs come back. On the command thread, between host commands.
    void identify(std::uint8_t player_leds);
    // Switches the controller off (06/02; a button switches it on again), on the command thread.
    void power_off();
    // The player LEDs (09/07, a kPlayerLedPatterns mask), on the command thread.
    void set_player_leds(std::uint8_t leds);
    // The left motor, then the right one (the test page's button), on the command thread.
    void test_rumble();
    // Logs every host command and how it was answered.
    void set_trace(bool enabled);
    // Vertical axes of report 0x09 in DirectInput's convention (on by default).
    void set_directinput_vertical_axes(bool enabled);

    struct Stats {
        std::size_t reports = 0;
        std::size_t commands_forwarded = 0;
        std::size_t commands_cached = 0;
        std::size_t commands_local = 0;
        std::size_t commands_blocked = 0;
        std::size_t commands_unanswered = 0;  // answered from the capture or acknowledged
        std::size_t rumble = 0;
        bool headset = false;     // the controller's headphone output is on
        bool microphone = false;  // the controller's microphone is streamed
        std::size_t microphone_packets = 0;
        std::size_t microphone_orphans = 0;  // half packets whose other half was lost
        // From the input reports, read at most every kPowerReadMs.
        std::optional<protocol::PowerInfo> power;  // report 0x09
        std::optional<std::uint16_t> battery_mv;   // report 0x05
        std::optional<std::uint8_t> headset_state;  // report 0x09: 0 none, 0x05/0x0D headphones, 0x07/0x0F + mic
        std::uint8_t report_id = 0;
        bool vertical_axes_corrected = false;  // report 0x09 currently rewritten for DirectInput
        // From the flash blocks read at start (user calibration first, factory otherwise).
        std::optional<protocol::StickCalibration> left_stick;
        std::optional<protocol::StickCalibration> right_stick;
        bool left_stick_user = false;  // the user's calibration rather than the factory's
        bool right_stick_user = false;
        std::optional<protocol::FirmwareInfo> firmware;
        std::optional<protocol::SerialNumber> serial;
    };
    [[nodiscard]] Stats stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pad2link::bridge
