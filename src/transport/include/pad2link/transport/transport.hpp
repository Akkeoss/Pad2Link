// Transport abstraction: one physical controller reached over USB or Bluetooth LE.
//
// The USB back end (src/usb_win) and the Bluetooth back end (src/ble_win) implement it; the
// controller setup (setup.hpp), the bridge and the UI only talk to this interface.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "pad2link/protocol/bytes.hpp"
#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/rumble.hpp"

namespace pad2link::transport {

using Clock = std::chrono::steady_clock;

// One input report, report ID first (USB framing; the Bluetooth back end adds the ID).
struct InputReport {
    protocol::ByteSpan bytes;
    Clock::time_point received;
    // Bluetooth headset report (report 0x09 with audio inserted, no report ID): not a USB-framed
    // report, see protocol::parse_pro_headset_report.
    bool headset = false;
};

// Called on the transport's reader thread: keep it short and never block.
using ReportHandler = std::function<void(const InputReport&)>;

inline constexpr unsigned kDefaultCommandTimeoutMs = 1000;

class Transport {
public:
    Transport() = default;
    Transport(const Transport&) = delete;
    Transport& operator=(const Transport&) = delete;
    virtual ~Transport() = default;

    [[nodiscard]] virtual protocol::Transport kind() const noexcept = 0;

    // Commands may need an exclusive resource: over USB, the WinUSB interface 1 that Steam
    // also wants. acquire_commands() fails (and last_error() says why) when another program
    // holds it; release_commands() hands it back so that program can take it.
    [[nodiscard]] virtual bool acquire_commands() = 0;
    virtual void release_commands() = 0;
    [[nodiscard]] virtual bool has_commands() const noexcept = 0;

    // Sends one framed command (protocol::CommandBuffer) and returns the controller's
    // response, or nullopt on timeout, error or without command access.
    [[nodiscard]] virtual std::optional<std::vector<std::uint8_t>> command(protocol::ByteSpan request,
                                                                           unsigned timeout_ms) = 0;

    // HD rumble for both motors. Works without command access.
    virtual bool rumble(const protocol::HdRumble& left, const protocol::HdRumble& right) = 0;

    // Forwards an already encoded rumble report in USB framing (output report 0x02, as Steam
    // sends it to the virtual controller); the Bluetooth back end re-frames it (byte 0 = 0x00).
    virtual bool rumble_report(protocol::ByteSpan usb_report) = 0;

    // Chooses which input report the controller streams: 0x09 (Pro) or 0x05 (unified, IMU).
    // USB sends 03/0A (needs command access); Bluetooth switches characteristic.
    virtual bool switch_input_report(std::uint8_t report_id) = 0;

    // Delivers input reports on a background thread until stop() or destruction.
    virtual bool start(ReportHandler handler) = 0;
    virtual void stop() = 0;

    // False once the controller was unplugged or went out of range.
    [[nodiscard]] virtual bool connected() const noexcept = 0;

    // Human-readable reason of the last failure (empty if none).
    [[nodiscard]] virtual std::string last_error() const = 0;
};

}  // namespace pad2link::transport
