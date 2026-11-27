// USB/IP server exporting one Switch2Device on 127.0.0.1 (never on the network). usbip-win2 on
// Windows, or the Linux usbip client in WSL, attaches it; the operating system then sees a
// controller plugged into a virtual USB port.
//
// IN transfers are completed as soon as the device has data (no polling, no buffering beyond
// the device's two-report queue): this is the low-latency path of the Bluetooth bridge.
// Isochronous transfers (the audio streams) are completed in real time, one packet per 1 ms
// frame, when their last packet is due: that pace drives the host's audio stream.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "pad2link/usb_emu/switch2_device.hpp"

namespace pad2link::usb_emu {

class UsbipServer {
public:
    // usbipd-win already listens on 3240 on this kind of PC: Pad2Link uses another port.
    static constexpr std::uint16_t kDefaultPort = 3241;

    using LogHandler = std::function<void(const std::string&)>;

    UsbipServer(Switch2Device& device, std::uint16_t port);
    ~UsbipServer();
    UsbipServer(const UsbipServer&) = delete;
    UsbipServer& operator=(const UsbipServer&) = delete;

    // Binds 127.0.0.1:port and accepts clients on a background thread.
    bool start(std::string& error);
    void stop();

    void on_log(LogHandler handler);

    // Clock of the USB frame numbers (1 ms frames) returned as start_frame of isochronous URBs.
    // The host's audio driver computes latency = its current frame - start_frame, so both must
    // run on the same clock: usbip-win2 0.9.8.1 reports the Windows interrupt time in ms
    // (KeQueryInterruptTime / 10 000). Out of step, Windows' Sound Recorder saved 0-second,
    // silent recordings (27/11/2026). Default: milliseconds since the client attached.
    using FrameClock = std::function<std::uint32_t()>;
    void set_frame_clock(FrameClock clock);

    struct Stats {
        std::size_t control = 0;
        std::size_t in_completed = 0;
        std::size_t out = 0;
        std::size_t unlinked = 0;
        std::size_t iso = 0;  // isochronous URBs completed
    };
    [[nodiscard]] Stats stats() const;
    [[nodiscard]] bool client_attached() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pad2link::usb_emu
