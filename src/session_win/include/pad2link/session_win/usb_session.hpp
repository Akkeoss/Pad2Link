// The real controller plugged over USB, for the daemon. Windows uses it directly (no virtual
// controller); this session:
//  - sends the USB start-up (SDL's sequence) when the cable goes in. It also drops the Bluetooth
//    link the controller keeps with the cable plugged in: until then its audio stays on Bluetooth
//    and the USB headset is silent (27/11/2026);
//  - reads the battery and the jack from its input reports (the HID interface is shared);
//  - selects report 0x09 again once Steam has let the command interface go: Steam leaves the
//    controller on report 0x05, where DirectInput sees nothing.
// The command interface (WinUSB, exclusive) is only held for those few commands, so that Steam
// can take it. Windows only.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "pad2link/protocol/calibration.hpp"
#include "pad2link/protocol/commands.hpp"
#include "pad2link/protocol/report.hpp"
#include "pad2link/transport/transport.hpp"

namespace pad2link::session_win {

struct UsbSessionStatus {
    bool plugged = false;  // the real controller is plugged over USB
    bool ready = false;    // its input reports flow (the start-up is done, by us or by Steam)
    std::uint8_t report_id = 0;  // the report it streams: 0x09, or 0x05 with Steam
    std::optional<protocol::PowerInfo> power;  // report 0x09
    std::optional<std::uint16_t> battery_mv;   // report 0x05
    std::optional<std::uint8_t> headset_state;  // report 0x09
    // Read during the start-up (not when Steam holds the command interface).
    std::optional<protocol::StickCalibration> left_stick;
    std::optional<protocol::StickCalibration> right_stick;
    bool left_stick_user = false;  // the user's calibration rather than the factory's
    bool right_stick_user = false;
    std::optional<protocol::FirmwareInfo> firmware;
    std::optional<protocol::SerialNumber> serial;
};

class UsbSession {
public:
    using LogHandler = std::function<void(const std::string&)>;
    using StatusHandler = std::function<void(const UsbSessionStatus&)>;
    // Every input report (USB framing), on the HID reader's thread: keep it short.
    using InputHandler = std::function<void(const transport::InputReport&)>;

    UsbSession();
    ~UsbSession();
    UsbSession(const UsbSession&) = delete;
    UsbSession& operator=(const UsbSession&) = delete;

    void on_log(LogHandler handler);
    // On every change (plugged, ready, battery, jack), on run()'s thread.
    void on_status(StatusHandler handler);
    // Set before run().
    void on_input(InputHandler handler);
    // The plugged controller blinks and vibrates, on run()'s thread (the LEDs only when the command
    // interface is free). False when none is plugged.
    // The player number (1..8) the LEDs show, at once if a controller is plugged in (not while
    // another program, Steam, holds its command interface).
    void set_player(int player);
    bool identify();
    // The left motor, then the right one, on run()'s thread. False when none is plugged.
    bool test_rumble();

    // Blocks until `stopping()` is true (polled every 250 ms).
    void run(const std::function<bool()>& stopping);

    [[nodiscard]] UsbSessionStatus status() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pad2link::session_win
