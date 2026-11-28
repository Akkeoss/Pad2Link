// Bluetooth LE back end for Windows (C++/WinRT), without Windows pairing: the controller
// rejects SMP and drops the link if Windows tries it. The GATT channels are reached through
// BluetoothLEDevice::FromBluetoothAddressAsync on an unpaired device, as switch2-native-bridge
// does. No Windows/WinRT header leaks from this file.
#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "pad2link/protocol/advertisement.hpp"
#include "pad2link/transport/transport.hpp"

namespace pad2link::ble_win {

struct AdapterInfo {
    std::uint64_t address = 0;  // 48-bit, most significant byte first
    bool low_energy = false;
};

// Default Bluetooth adapter, or nullopt (no adapter, or radio unavailable). Fills `error`.
[[nodiscard]] std::optional<AdapterInfo> default_adapter(std::string& error);

// Link parameters of a connected Bluetooth LE device (read-only diagnostics).
struct LinkInfo {
    std::string name;
    std::uint64_t address = 0;
    std::optional<double> interval_ms;
    std::optional<std::uint16_t> latency;      // connection events the peripheral may skip
    std::optional<double> supervision_timeout_ms;
    std::string phy;                            // "1M", "2M", "Coded" or empty if unknown
};

// Every Bluetooth LE device currently connected to this PC (paired ones like keyboards and
// mice, and the controller while Pad2Link holds it).
[[nodiscard]] std::vector<LinkInfo> connected_le_links(std::string& error);

// The connection parameter presets of BluetoothLEPreferredConnectionParameters (Windows 11),
// as this Windows build defines them.
struct ConnectionPreset {
    std::string name;
    double min_interval_ms = 0, max_interval_ms = 0;
    unsigned latency = 0;
    double timeout_ms = 0;
};
[[nodiscard]] std::vector<ConnectionPreset> connection_presets(std::string& error);

// Experiment: asks Windows for ThroughputOptimized parameters on the OTHER connected LE devices
// (keyboard, mouse...) so that every link runs at the controller's 15 ms rhythm and the adapter
// can interleave them without collisions. The requests last until this object is destroyed (or
// the process exits); Windows then renegotiates each device's own parameters.
class LinkAlignment {
public:
    LinkAlignment() = default;
    LinkAlignment(const LinkAlignment&) = delete;
    LinkAlignment& operator=(const LinkAlignment&) = delete;
    virtual ~LinkAlignment() = default;
    [[nodiscard]] virtual std::size_t aligned_count() const noexcept = 0;
};

[[nodiscard]] std::unique_ptr<LinkAlignment> align_other_links(std::uint64_t controller_address, std::string& error);

struct FoundController {
    std::uint64_t address = 0;
    protocol::ControllerAdvertisement advertisement;
    std::int16_t rssi_dbm = 0;
    bool connectable = false;
    bool directed = false;  // addressed to one host: only that host can connect
};

// Waits for a Switch 2 Pro Controller advertisement: a discovery advertisement (SYNC button),
// or a reconnection to `host_address` (ignored when 0). Reconnections to another host (a
// console) are skipped unless `other_hosts` is true. Returns nullopt on timeout or error
// (`error` says which). `cancelled`, polled a few times per second, ends the scan early (e.g.
// Enter in the CLI).
[[nodiscard]] std::optional<FoundController> scan_for_controller(std::chrono::milliseconds timeout,
                                                                 std::uint64_t host_address, std::string& error,
                                                                 const std::function<bool()>& cancelled = {},
                                                                 bool other_hosts = false);

// Diagnostics: reports every Nintendo advertisement seen for `duration`, unfiltered (any product,
// any host). The callback runs on a WinRT thread.
bool scan_all_advertisements(std::chrono::milliseconds duration,
                             const std::function<void(const FoundController&)>& on_advertisement, std::string& error,
                             const std::function<bool()>& cancelled = {});

struct GattDescriptorInfo {
    std::string uuid;
    std::uint16_t handle = 0;
};

struct GattCharacteristicInfo {
    std::string uuid;
    std::uint16_t handle = 0;
    std::string properties;  // "read notify write-no-response..."
    std::vector<GattDescriptorInfo> descriptors;
};

struct GattServiceInfo {
    std::string uuid;
    std::uint16_t handle = 0;
    std::vector<GattCharacteristicInfo> characteristics;
};

struct GattTable {
    std::vector<GattServiceInfo> services;
    std::uint16_t max_pdu_size = 0;  // negotiated ATT MTU
};

// Diagnostics: connects without pairing and lists every service, characteristic and descriptor.
// Nothing is read, written or subscribed.
[[nodiscard]] std::optional<GattTable> list_gatt_table(std::uint64_t address, std::string& error);

enum class InputChannel {
    Unified05,  // report 0x05, documented IMU (ab7de9be-...-7fd2)
    Pro09,      // report 0x09 (7492866c-...-c0f8), enabled with 85 00 on the report rate descriptor
    // Report 0x09 with the headset audio inserted (7492866c-...-c0f9, firmware >= 2.0.0), set
    // up like Pro09. Delivered without report ID and flagged `headset`: decode with
    // protocol::parse_pro_headset_report.
    ProHeadset09,
};

class BleTransport : public transport::Transport {
public:
    // Asks Windows for the shortest connection interval (Windows 11 API). The request stays
    // active for the life of the transport. Returns false if the system does not support it.
    virtual bool request_low_latency() = 0;
    // Current connection interval in milliseconds, if Windows exposes it.
    [[nodiscard]] virtual std::optional<double> connection_interval_ms() = 0;
    // Windows holds a pairing with the controller (the fast link): it then sets the interval itself,
    // after the GATT services are set up on a first connection.
    [[nodiscard]] virtual bool windows_paired() = 0;

    // The controller is gone (no input report for a while: switched off or out of range) while
    // Windows may not know yet. From now on connected() is false and every operation fails at
    // once, instead of each GATT call waiting for its timeout (about 7.7 s, 27/11/2026).
    virtual void abandon() = 0;

    // Report 0x05 (the documented IMU) besides report 0x09, passed to `handler` in USB framing on
    // a WinRT thread while it is set (empty: off). With report 0x05 selected, it already is the
    // input and nothing is added. Costs a second notification per connection event: for the
    // test page, not for games.
    virtual bool set_imu(transport::ReportHandler handler) = 0;

    // Diagnostics: subscribes to a notifying characteristic of the controller service, besides
    // the input channel; several may be listened to at once (listening again to the same one
    // replaces its handler). `report_rate`, when set, is first written to its
    // "report rate" descriptor (679d5510-...), as the console does with 85 00 for report 0x09.
    // `handler` gets the raw notification and its arrival time, on a WinRT thread.
    using RawHandler = std::function<void(protocol::ByteSpan, transport::Clock::time_point)>;
    virtual bool listen(std::string_view uuid, std::optional<std::array<std::uint8_t, 2>> report_rate,
                        RawHandler handler) = 0;
    virtual void stop_listening() = 0;  // every listener

    // Experiment: uncached GATT service discovery. Windows asks for 7.5-20 ms while it discovers
    // services (HCI trace, 25/11/2026); repeating it may keep that range.
    virtual bool rediscover_services() = 0;

    // Research: write to a characteristic of the controller service or of the 00c5af5d service
    // (without response unless `with_response`). ...b380 is accepted only with its command
    // header (bytes 1-8) all zero. Refuses the
    // characteristics that carry commands (commands, rumble + command, large command, unknown +
    // command): commands only go through command(), which callers check with check_host_command.
    virtual bool write_characteristic(std::string_view uuid, protocol::ByteSpan data, bool with_response = false) = 0;

    // Research: sends `request` embedded in a combined report (rumble + command ...b379, or
    // unknown + command ...b380): `prefix`, then the command, then `padding` zero bytes, and waits
    // for the command's response like command(). The command must pass check_host_command.
    [[nodiscard]] virtual std::optional<std::vector<std::uint8_t>> command_through(std::string_view uuid,
                                                                                   protocol::ByteSpan prefix,
                                                                                   protocol::ByteSpan request,
                                                                                   std::size_t padding,
                                                                                   unsigned timeout_ms) = 0;
};

// Connects to the controller and enables its command channel. Input reports start with
// Transport::start(). Returns nullptr and fills `error` on failure.
[[nodiscard]] std::unique_ptr<BleTransport> connect_ble_transport(std::uint64_t address, InputChannel input,
                                                                  std::string& error);

}  // namespace pad2link::ble_win
