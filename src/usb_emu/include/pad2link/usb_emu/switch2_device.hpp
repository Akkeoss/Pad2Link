// Model of the Switch 2 Pro Controller as a USB device, cloned from the real one: descriptors,
// standard/HID/MS OS control requests, and the four endpoints.
//   0x81 interrupt IN   input reports (0x05 / 0x09, report ID first)
//   0x01 interrupt OUT  output report 0x02 (rumble)
//   0x02 bulk OUT       commands (Steam/SDL initialisation, LEDs, ...)
//   0x82 bulk IN        command responses
// A source (the Bluetooth bridge, or a fake one for tests) feeds input reports and responses
// and receives commands and rumble. Thread-safe. Portable: no OS headers.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <vector>

#include "pad2link/protocol/bytes.hpp"
#include "pad2link/usb_emu/usbip.hpp"

namespace pad2link::usb_emu {

struct ControlResult {
    bool stall = false;
    std::vector<std::uint8_t> data;  // IN data (already truncated to wLength)
};

class Switch2Device {
public:
    using Bytes = std::vector<std::uint8_t>;
    using HostDataHandler = std::function<void(protocol::ByteSpan)>;
    using DataReadyHandler = std::function<void(std::uint32_t endpoint)>;

    // MS OS 1.0 extended property advertised for interface 1: the device interface GUID that
    // WinUSB registers and libusb (SDL) looks up. Same value as the real controller's.
    static constexpr const char* kDeviceInterfaceGuid = "{6F13725E-EF0E-4FD3-AE5F-B2DE989EC825}";
    static constexpr std::size_t kMaxQueuedReports = 2;  // newest wins: no latency build-up

    Switch2Device();

    [[nodiscard]] const ExportedDevice& exported() const noexcept { return exported_; }

    // EP0. `out_data` is the data stage of a host-to-device request.
    [[nodiscard]] ControlResult control(const SetupPacket& setup, protocol::ByteSpan out_data);

    // Host to device data on endpoint 1 (output report) or 2 (command).
    void out_transfer(std::uint32_t endpoint, protocol::ByteSpan data);

    // Device to host data for endpoint 1 (one report) or 2 (up to max_length response bytes),
    // or nullopt when nothing is queued.
    [[nodiscard]] std::optional<Bytes> take_in(std::uint32_t endpoint, std::size_t max_length);

    // --- Source side --------------------------------------------------------------------
    void on_command(HostDataHandler handler);
    void on_output_report(HostDataHandler handler);
    void push_input_report(protocol::ByteSpan report);
    void push_command_response(protocol::ByteSpan response);

    // --- Server side: called (outside the device lock) when an IN endpoint has data -------
    void on_data_ready(DataReadyHandler handler);

private:
    [[nodiscard]] ControlResult get_descriptor(const SetupPacket& setup) const;
    [[nodiscard]] ControlResult vendor_request(const SetupPacket& setup) const;
    void notify(std::uint32_t endpoint);

    ExportedDevice exported_;
    Bytes extended_properties_;

    mutable std::mutex mutex_;
    std::deque<Bytes> reports_;
    std::deque<std::uint8_t> responses_;
    HostDataHandler command_handler_;
    HostDataHandler output_report_handler_;
    DataReadyHandler data_ready_handler_;
};

// Builds a string descriptor (UTF-16LE) for ASCII text.
[[nodiscard]] std::vector<std::uint8_t> make_string_descriptor(const char* text);

// MS OS 1.0 extended properties descriptor with one REG_SZ property.
[[nodiscard]] std::vector<std::uint8_t> make_extended_properties(const char* name, const char* value);

}  // namespace pad2link::usb_emu
