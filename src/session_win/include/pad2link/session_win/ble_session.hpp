// A controller over Bluetooth, bridged to the virtual USB controller, for as long as it runs:
// scan (a controller paired with this PC, or one in SYNC mode), connect, start-up, bridge +
// USB/IP server + usbip-win2 attach, headset and microphone audio; after a disconnection, scan
// again. Shared by the daemon and `pad2link-cli bridge`. Windows only.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "pad2link/bridge/bridge.hpp"
#include "pad2link/session_win/fast_link.hpp"
#include "pad2link/usb_emu/server.hpp"

namespace pad2link::session_win {

struct BleSessionOptions {
    double scan_seconds = 0;  // per scan; 0: until stopped
    unsigned long port = usb_emu::UsbipServer::kDefaultPort;
    int player = 1;  // player LEDs, 1..8
    bool attach = true;  // run usbip-win2's client to attach the virtual controller
    bool align_others = false;  // ask the other Bluetooth LE links for 15 ms (the mouse may lag)
    // ThroughputOptimized (15 ms). Unset: only when the link is slower than 10 ms after the
    // start-up (no fast-link bond with Windows).
    std::optional<bool> low_latency;
    bool pro_report = true;  // start on report 0x09 (DirectInput); Steam switches to 0x05
    bool trace = false;      // log every host command
    bool raw_y = false;      // keep report 0x09's Nintendo vertical axes for DirectInput too
    bool reconnect = true;   // scan again after a disconnection
    // While a headset is plugged, keep the controller's headphone output on even when Windows
    // plays nothing: sounds then start at once (the jack opens about 0.5 s after the stream
    // starts), for some battery. Changed at run time with set_keep_headset_ready().
    bool keep_headset_ready = false;
    bool status_lines = false;  // log detailed statistics every 2 s (CLI)
};

struct BleSessionStatus {
    enum class State { Starting, Scanning, Connected, Stopped };
    State state = State::Starting;
    std::uint64_t address = 0;  // controller, when connected
    bool attached = false;      // the virtual controller is attached (Windows sees it)
    // The real controller is plugged over USB: Windows uses it (and its headset) directly, the
    // virtual one is withdrawn; the Bluetooth link stays for the battery and the jack.
    bool usb = false;
    double connection_interval_ms = 0;
    double report_hz = 0;
    usb_emu::LatencySummary latency;  // Bluetooth notification -> virtual controller -> host
    bridge::Bridge::Stats bridge;  // battery, jack, headset and microphone streams...

    // The connected controller's host, from its pairing zone (read-only, at the connection): it
    // keeps one, which a button press reconnects to.
    enum class Host { Unknown, ThisPc, Other, None };
    Host host = Host::Unknown;
    std::uint64_t other_host = 0;  // its address, when Other
    // A pairing asked with request_pairing(), kept across connections.
    enum class Pairing { Idle, Waiting, Done, Failed, Expired };
    Pairing pairing = Pairing::Idle;
    // A pairing completed since the session started: the controller's key for this PC changed,
    // so a fast link written before holds the old one.
    bool repaired = false;
    // Windows holds a pairing with the connected controller (the fast link taken): it sets the
    // connection interval itself, 7.5 ms once the GATT services are set up.
    bool windows_paired = false;
    // Windows sent sound to the headset or recorded its microphone in the last few seconds (the
    // silence that keeps the output ready does not count).
    bool audio_in_use = false;
};

[[nodiscard]] std::string format_address(std::uint64_t address);

class BleSession {
public:
    using LogHandler = std::function<void(const std::string&)>;
    using StatusHandler = std::function<void(const BleSessionStatus&)>;

    explicit BleSession(BleSessionOptions options);
    ~BleSession();
    BleSession(const BleSession&) = delete;
    BleSession& operator=(const BleSession&) = delete;

    void on_log(LogHandler handler);
    // Every input report of the connected controller (see Bridge::on_input). Set before run().
    void on_input(bridge::Bridge::InputHandler handler);
    // Report 0x05 (the documented IMU) while set_imu(true), when report 0x09 is the input (see
    // BleTransport::set_imu); with report 0x05 selected, it comes through on_input. Set before run().
    void on_imu(bridge::Bridge::InputHandler handler);
    // For the test page: costs a second notification per connection event, so only while watched.
    void set_imu(bool wanted);
    // The connected controller blinks and vibrates (Bridge::identify). False when none is connected.
    bool identify();
    // 06/02 to the connected controller (Bridge::power_off). False when none is connected.
    bool power_off();
    // Each motor in turn (Bridge::test_rumble). False when none is connected.
    bool test_rumble();
    // On every state change and every 2 s while connected, on run()'s thread.
    void on_status(StatusHandler handler);

    void set_keep_headset_ready(bool keep);
    // The player number (1..8) the LEDs show, at once if a controller is connected.
    void set_player(int player);

    // Nintendo pairing with this PC: at once if the connected controller's host is not this PC,
    // otherwise the next controller that connects (pressing its SYNC button) within kPairingWait.
    // The controller keeps one host: a console it was paired with will have to pair it again.
    static constexpr std::chrono::minutes kPairingWait{3};
    // `force` (diagnostics): pairs even a controller whose host already is this PC (a new key).
    void request_pairing(bool force = false);
    void cancel_pairing();
    // The connected controller's fast link entry: this PC's adapter, its address and the key it
    // keeps for this PC (from its pairing zone), when this PC is its host. Stays in the daemon.
    [[nodiscard]] std::optional<FastLink> fast_link() const;

    // Blocks until `stopping()` is true (polled every 50 ms) or, without reconnect, the first
    // connection ends or the scan times out. False when it could not even start (no Bluetooth
    // adapter, no controller found): last_error() says why.
    bool run(const std::function<bool()>& stopping);

    [[nodiscard]] BleSessionStatus status() const;
    [[nodiscard]] std::string last_error() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pad2link::session_win
