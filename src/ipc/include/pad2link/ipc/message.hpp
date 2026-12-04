// Messages between the daemon and its clients (the UI, `pad2link-cli daemon`), over a named pipe
// private to the user's Windows session. A message is "key=value" lines ended by an empty line,
// UTF-8; backslash, line feed and carriage return are escaped in values (\\, \n, \r). Requests
// carry "command"; replies carry "ok" (1 or 0) and, when 0, "error". Portable, no OS headers.
//
// Requests (flags are 0 or 1):
//   command=status    -> version, pairing (idle|waiting|done|failed|expired), update (none|checking|
//                        available|downloading|ready|failed) with update_version, update_notes,
//                        update_page, update_size, update_dismissed, update_progress (percent),
//                        update_error when they apply; link (none|bluetooth|usb);
//                        no link: state (starting|scanning|stopped);
//                        a link: battery (percent, when known) and charging, jack
//                        (none|headphones|headset, when known), audio_switched (Windows' default
//                        devices are on the controller), stick_l and stick_r (calibration: x
//                        neutral,max,min,y neutral,max,min, when read);
//                        Bluetooth: address, attached (the virtual controller), headset_stream,
//                        microphone, connection_interval_ms, report_hz;
//                        when read: firmware, dsp, bt_patch (x.y.z), controller_type, serial,
//                        stick_l_source / stick_r_source (factory|user), host (this_pc|other|
//                        none: the controller's paired host, Bluetooth), fast_link (active|
//                        applying|available|restart|outdated|removed|working) and
//                        fast_link_result (the administrator step's last outcome)
//   command=pair      -> ok: Nintendo pairing with this PC, at once for the connected controller,
//                        or the next one in SYNC mode within 3 minutes (not over USB)
//   command=pair_cancel -> ok
//   command=update_check | update_install | update_dismiss -> ok: look for a newer release now,
//                        download and run its setup (--update), or put it off ("Later")
//   command=fast_link | fast_link_off -> ok: the fast link written or removed by pad2link-fastlink,
//                        after Windows' elevation prompt (see session_win/fast_link.hpp)
//   command=identify  -> ok: the controller blinks its LEDs and vibrates three times
//   command=power_off -> ok: 06/02 sent (Bluetooth only)
//   command=rumble_test -> ok: the left motor, then the right one
//   command=settings  -> auto_audio_switch, keep_headset_ready, start_with_windows, auto_update, check_updates,
//                        language (auto|fr|en: the window's and the icon's), theme (auto|dark|light:
//                        the window's; auto follows Windows' app theme), player (1..8: the LEDs),
//                        auto_off (0|5|10|15|30|60: minutes without use before 06/02; 0: never)
//   command=set, name=<a settings key>, value=0|1 (language: auto|fr|en, theme: auto|dark|light,
//                        player: 1..8, auto_off: minutes)
//                        -> the new settings
//   command=watch     -> ok=1, then the daemon pushes "event" messages until the client leaves:
//                        event=input: link (bluetooth|usb), report (05|09), buttons (hex, the
//                        protocol's button bits), lx ly rx ry (raw 12-bit stick values), hz and
//                        jitter_ms (the reports' rate and interval spread, over the last second),
//                        t (ms); when known, gyro (pitch,yaw,roll in degrees per second) and
//                        accel (x,y,z in g), in SDL's axes (protocol/motion.hpp)
//   command=diagnostic -> version, link, usbip (usbip-win2's version, or missing), steam (0|1),
//                        input_hz and jitter_ms (measured by the daemon); report (05|09);
//                        Bluetooth: interval_ms, attached, vertical_axes, latency_median_ms /
//                        latency_p99_ms / latency_max_ms (notification -> host, last 2 s),
//                        commands_forwarded / cached / local / blocked / unanswered (Steam's
//                        commands), headset_stream, microphone, microphone_packets /
//                        microphone_orphans, imu_listener
//   command=motion    -> ok: the motion for 3 s (over Bluetooth, report 0x05 is listened to
//                        besides 0x09, a second notification per connection event); the test
//                        page renews it every second while it shows
// Unknown keys are ignored, so that both sides can add some.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pad2link::ipc {

using Message = std::vector<std::pair<std::string, std::string>>;  // in order

// Pipe name for a Windows session: "\\.\pipe\Pad2Link.<session id>" (pipe names are machine-wide).
[[nodiscard]] std::string pipe_name(unsigned long session_id);

[[nodiscard]] std::string encode(const Message& message);

// The first value of `key`.
[[nodiscard]] std::optional<std::string> get(const Message& message, std::string_view key);

// Reassembles messages from a byte stream received in pieces.
class Decoder {
public:
    void feed(std::string_view bytes);
    // The next complete message, if any.
    [[nodiscard]] std::optional<Message> next();
    // Bytes received and not yet part of a complete message (a peer that never ends one).
    [[nodiscard]] std::size_t buffered() const { return buffer_.size(); }

private:
    std::string buffer_;
};

}  // namespace pad2link::ipc
