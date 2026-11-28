// BleTransport: GATT client for the controller's custom service.
//   commands   write without response on 649d4ac9-...-f005
//   responses  notifications on c765a961-...-836a (header at 0), and on the extended response
//              506d9f7d-...-57e0 (zero prefix before the header) which the console uses
//   inputs     notifications on the report 0x05 or 0x09 characteristic; the report ID, absent
//              over Bluetooth, is prepended so that consumers see USB framing
//   rumble     write without response on cc483f51-...-2b05: 00 + left block + right block
//   imu        report 0x05 listened to besides report 0x09 on request (set_imu: the test page)
// WinRT calls are blocking (.get()) on the caller's thread; notifications arrive on the WinRT
// thread pool.
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "pad2link/ble_win/ble_transport.hpp"
#include "pad2link/protocol/headset_audio.hpp"
#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/report.hpp"
#include "pad2link/protocol/rumble.hpp"
#include "pad2link/protocol/safety.hpp"
#include "pad2link/transport/setup.hpp"
#include "winrt_util.hpp"

namespace pad2link::ble_win {

namespace {

namespace proto = pad2link::protocol;
using namespace winrt::Windows::Devices::Bluetooth;
using namespace winrt::Windows::Devices::Bluetooth::GenericAttributeProfile;

using Characteristic = GattCharacteristic;

class WinRtBleTransport final : public BleTransport {
public:
    WinRtBleTransport(BluetoothLEDevice device, GattSession session, InputChannel input)
        : device_(std::move(device)), session_(std::move(session)), input_channel_(input), host_channel_(input) {}

    ~WinRtBleTransport() override {
        stop();
        stop_listening();
        try {
            if (response_) {
                response_.ValueChanged(response_token_);
            }
            if (extended_response_) {
                extended_response_.ValueChanged(extended_token_);
            }
            device_.ConnectionStatusChanged(status_token_);
            low_latency_request_ = nullptr;
            session_.MaintainConnection(false);
            session_.Close();
            device_.Close();
        } catch (const winrt::hresult_error&) {
            // The link may already be gone; nothing else to release.
        }
    }

    WinRtBleTransport(const WinRtBleTransport&) = delete;
    WinRtBleTransport& operator=(const WinRtBleTransport&) = delete;

    // Finds the characteristics and enables the response notifications.
    bool setup(std::string& error) {
        try {
            status_token_ = device_.ConnectionStatusChanged(
                [this](const BluetoothLEDevice& device, const winrt::Windows::Foundation::IInspectable&) {
                    connected_ = device.ConnectionStatus() == BluetoothConnectionStatus::Connected;
                    if (!connected_) {
                        set_error("controller disconnected");
                    }
                });
            const auto services =
                device_.GetGattServicesForUuidAsync(parse_uuid(proto::gatt::kService), BluetoothCacheMode::Uncached)
                    .get();
            if (services.Status() != GattCommunicationStatus::Success || services.Services().Size() == 0) {
                error = "controller GATT service not found (" + status_text(services.Status()) + ")";
                return false;
            }
            const auto characteristics =
                services.Services().GetAt(0).GetCharacteristicsAsync(BluetoothCacheMode::Uncached).get();
            if (characteristics.Status() != GattCommunicationStatus::Success) {
                error = "cannot list the controller characteristics (" + status_text(characteristics.Status()) + ")";
                return false;
            }
            for (const auto& c : characteristics.Characteristics()) {
                all_characteristics_.push_back(c);
                const auto uuid = c.Uuid();
                if (uuid == parse_uuid(proto::gatt::kCommandWrite)) {
                    command_ = c;
                } else if (uuid == parse_uuid(proto::gatt::kCommandResponse)) {
                    response_ = c;
                } else if (uuid == parse_uuid(proto::gatt::kExtendedResponse)) {
                    extended_response_ = c;
                } else if (uuid == parse_uuid(proto::gatt::kRumbleOutput)) {
                    rumble_ = c;
                } else if (uuid == parse_uuid(proto::gatt::kInputUnified)) {
                    input_unified_ = c;
                } else if (uuid == parse_uuid(proto::gatt::kInputPro)) {
                    input_pro_ = c;
                } else if (uuid == parse_uuid(proto::gatt::kInputProHeadset)) {
                    input_pro_headset_ = c;
                }
            }
            if (!command_ || !response_) {
                error = "command characteristics missing";
                return false;
            }
            // The 00c5af5d service (usage unknown; the console writes 01 00 to ...d282 first).
            const auto system = device_.GetGattServicesForUuidAsync(parse_uuid(proto::gatt::kSystemService),
                                                                    BluetoothCacheMode::Uncached)
                                    .get();
            if (system.Status() == GattCommunicationStatus::Success && system.Services().Size() > 0) {
                const auto chars = system.Services().GetAt(0).GetCharacteristicsAsync(BluetoothCacheMode::Uncached).get();
                if (chars.Status() == GattCommunicationStatus::Success) {
                    for (const auto& c : chars.Characteristics()) {
                        all_characteristics_.push_back(c);
                    }
                }
            }
            response_token_ = response_.ValueChanged(
                [this](const Characteristic&, const GattValueChangedEventArgs& args) { on_response(args, 0); });
            if (!enable_notifications(response_, error)) {
                return false;
            }
            if (extended_response_) {
                extended_token_ = extended_response_.ValueChanged(
                    [this](const Characteristic&, const GattValueChangedEventArgs& args) {
                        on_response(args, proto::gatt::kExtendedResponsePrefix);
                    });
                std::string ignored;
                (void)enable_notifications(extended_response_, ignored);
            }
            connected_ = device_.ConnectionStatus() == BluetoothConnectionStatus::Connected;
            return true;
        } catch (const winrt::hresult_error& e) {
            error = describe("GATT setup failed", e);
            return false;
        }
    }

    proto::Transport kind() const noexcept override { return proto::Transport::Bluetooth; }
    bool acquire_commands() override { return connected(); }
    void release_commands() override {}
    bool has_commands() const noexcept override { return connected(); }

    std::optional<std::vector<std::uint8_t>> command(proto::ByteSpan request, unsigned timeout_ms) override {
        std::lock_guard command_lock(command_mutex_);
        {
            std::lock_guard lock(response_mutex_);
            pending_.assign(request.begin(), request.end());
            response_bytes_.reset();
        }
        if (!write(command_, request.data(), request.size(), "command write")) {
            return std::nullopt;
        }
        std::unique_lock lock(response_mutex_);
        if (!response_ready_.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                                      [this] { return response_bytes_.has_value(); })) {
            pending_.clear();
            lock.unlock();
            set_error("command timed out");
            return std::nullopt;
        }
        pending_.clear();
        return std::move(response_bytes_);
    }

    bool rumble(const proto::HdRumble& left, const proto::HdRumble& right) override {
        if (!rumble_) {
            set_error("rumble characteristic missing");
            return false;
        }
        std::array<std::uint8_t, proto::kRumbleReportMinSize> report{};
        std::uint8_t sequence = 0;
        {
            std::lock_guard lock(rumble_mutex_);
            sequence = rumble_sequence_;
            rumble_sequence_ = static_cast<std::uint8_t>((rumble_sequence_ + 1) & 0x0F);
        }
        if (proto::build_pro_rumble_report(report, proto::Framing::WithoutReportId, sequence, left, right) == 0) {
            return false;
        }
        return write(rumble_, report.data(), report.size(), "rumble write");
    }

    bool rumble_report(proto::ByteSpan usb_report) override {
        if (!rumble_) {
            set_error("rumble characteristic missing");
            return false;
        }
        if (usb_report.size() < proto::kRumbleReportMinSize || usb_report[0] != proto::report_id::kRumbleOutput) {
            set_error("not a rumble output report");
            return false;
        }
        std::array<std::uint8_t, proto::kRumbleReportMinSize> report{};
        std::copy_n(usb_report.begin(), report.size(), report.begin());
        report[0] = 0x00;  // Bluetooth framing: no report ID
        return write(rumble_, report.data(), report.size(), "rumble write");
    }

    bool switch_input_report(std::uint8_t report_id) override {
        InputChannel channel{};
        if (report_id == proto::report_id::kUnified) {
            channel = InputChannel::Unified05;
        } else if (report_id == proto::report_id::kPro) {
            channel = InputChannel::Pro09;
        } else {
            set_error("unknown input report");
            return false;
        }
        std::lock_guard lock(input_mutex_);
        host_channel_ = channel;
        return apply_input_locked();
    }

    // The microphone is in the headset report (...c0f9): report 0x09 with the audio inserted.
    // With report 0x09 selected, that report replaces the plain one (same notification count)
    // and is split here; with report 0x05 selected, it is listened to besides (two
    // notifications per connection event).
    bool set_microphone(transport::MicrophoneHandler handler) override {
        std::lock_guard lock(input_mutex_);
        if (host_channel_ == InputChannel::ProHeadset09 || !input_pro_headset_) {
            set_error("no headset microphone on this connection (firmware < 2.0.0?)");
            return false;
        }
        {
            std::lock_guard mic(microphone_mutex_);
            microphone_handler_ = std::move(handler);
            microphone_on_ = static_cast<bool>(microphone_handler_);
        }
        return apply_input_locked();
    }

    bool set_imu(transport::ReportHandler handler) override {
        std::lock_guard lock(input_mutex_);
        if (!input_unified_) {
            set_error("report 0x05 characteristic missing");
            return false;
        }
        {
            std::lock_guard imu(imu_mutex_);
            imu_handler_ = std::move(handler);
            imu_on_ = static_cast<bool>(imu_handler_);
        }
        return apply_input_locked();
    }

    bool start(transport::ReportHandler handler) override {
        std::lock_guard lock(input_mutex_);
        if (input_) {
            return false;  // already started
        }
        handler_ = std::move(handler);
        return start_input();
    }

    void stop() override {
        std::lock_guard lock(input_mutex_);
        stop_input();
    }

    bool connected() const noexcept override { return connected_.load(); }

    void abandon() override {
        abandoned_ = true;
        connected_ = false;
        set_error("controller gone (no input report)");
    }

    std::string last_error() const override {
        std::lock_guard lock(error_mutex_);
        return error_;
    }

    bool request_low_latency() override {
        try {
            low_latency_request_ =
                device_.RequestPreferredConnectionParameters(BluetoothLEPreferredConnectionParameters::ThroughputOptimized());
            return low_latency_request_ != nullptr;
        } catch (const winrt::hresult_error& e) {
            set_error(describe("connection parameters request failed", e));
            return false;
        }
    }

    std::optional<double> connection_interval_ms() override {
        try {
            const auto parameters = device_.GetConnectionParameters();
            return parameters.ConnectionInterval() * 1.25;  // units of 1.25 ms
        } catch (const winrt::hresult_error&) {
            return std::nullopt;
        }
    }

    bool windows_paired() override {
        try {
            return device_.DeviceInformation().Pairing().IsPaired();
        } catch (const winrt::hresult_error&) {
            return false;
        }
    }

    bool listen(std::string_view uuid, std::optional<std::array<std::uint8_t, 2>> report_rate,
                RawHandler handler) override {
        std::lock_guard lock(listen_mutex_);
        const auto wanted = parse_uuid(uuid);
        stop_listener_locked(wanted);
        const auto found = std::find_if(all_characteristics_.begin(), all_characteristics_.end(),
                                        [&wanted](const Characteristic& c) { return c.Uuid() == wanted; });
        if (found == all_characteristics_.end()) {
            set_error("characteristic not found in the controller service");
            return false;
        }
        try {
            if (report_rate) {
                const auto descriptors =
                    found->GetDescriptorsForUuidAsync(parse_uuid(proto::gatt::kReportRateDescriptor),
                                                      BluetoothCacheMode::Uncached)
                        .get();
                if (descriptors.Status() != GattCommunicationStatus::Success || descriptors.Descriptors().Size() == 0) {
                    set_error("no report rate descriptor on this characteristic");
                    return false;
                }
                const auto status = descriptors.Descriptors()
                                        .GetAt(0)
                                        .WriteValueWithResultAsync(to_buffer(report_rate->data(), report_rate->size()))
                                        .get();
                if (status.Status() != GattCommunicationStatus::Success) {
                    set_error("report rate write failed (" + status_text(status.Status()) + ")");
                    return false;
                }
            }
            // The handler is shared with the WinRT delegate, which may still run while stopping.
            auto shared = std::make_shared<RawHandler>(std::move(handler));
            const auto token = found->ValueChanged([shared](const Characteristic&, const GattValueChangedEventArgs& args) {
                const auto received_at = transport::Clock::now();
                const auto bytes = to_bytes(args.CharacteristicValue());
                if (*shared) {
                    (*shared)(proto::ByteSpan(bytes.data(), bytes.size()), received_at);
                }
            });
            std::string error;
            if (!enable_notifications(*found, error)) {
                found->ValueChanged(token);
                set_error(error);
                return false;
            }
            listeners_.push_back(Listener{*found, token});
            return true;
        } catch (const winrt::hresult_error& e) {
            set_error(describe("cannot listen to the characteristic", e));
            return false;
        }
    }

    void stop_listening() override {
        std::lock_guard lock(listen_mutex_);
        while (!listeners_.empty()) {
            stop_listener_locked(listeners_.back().characteristic.Uuid());
        }
    }

    bool write_characteristic(std::string_view uuid, proto::ByteSpan data, bool with_response) override {
        if (abandoned_) {
            set_error("characteristic write: controller gone");
            return false;
        }
        const auto wanted = parse_uuid(uuid);
        // ...b380 carries its command header right after the report ID (report-scan,
        // 25/11/2026): allowed only with that header all zero, i.e. without any command.
        const bool b380_without_command =
            wanted == parse_uuid(proto::gatt::kUnknownAndCommand) && data.size() >= 9 &&
            std::all_of(data.begin() + 1, data.begin() + 9, [](std::uint8_t b) { return b == 0; });
        for (const char* forbidden : {proto::gatt::kCommandWrite, proto::gatt::kRumbleAndCommand, proto::gatt::kLargeCommand,
                                      proto::gatt::kUnknownAndCommand}) {
            if (wanted == parse_uuid(forbidden) && !b380_without_command) {
                set_error("refused: this characteristic carries controller commands");
                return false;
            }
        }
        const auto found = std::find_if(all_characteristics_.begin(), all_characteristics_.end(),
                                        [&wanted](const Characteristic& c) { return c.Uuid() == wanted; });
        if (found == all_characteristics_.end()) {
            set_error("characteristic not found in the controller service");
            return false;
        }
        if (!with_response) {
            return write(*found, data.data(), data.size(), "characteristic write");
        }
        try {
            const auto result = found->WriteValueWithResultAsync(to_buffer(data.data(), data.size()),
                                                                 GattWriteOption::WriteWithResponse)
                                    .get();
            if (result.Status() != GattCommunicationStatus::Success) {
                set_error("characteristic write failed (" + status_text(result.Status()) + ")");
                return false;
            }
            return true;
        } catch (const winrt::hresult_error& e) {
            set_error(describe("characteristic write", e));
            return false;
        }
    }

    std::optional<std::vector<std::uint8_t>> command_through(std::string_view uuid, proto::ByteSpan prefix,
                                                             proto::ByteSpan request, std::size_t padding,
                                                             unsigned timeout_ms) override {
        const auto wanted = parse_uuid(uuid);
        if (wanted != parse_uuid(proto::gatt::kRumbleAndCommand) && wanted != parse_uuid(proto::gatt::kUnknownAndCommand)) {
            set_error("only the combined command reports (...b379, ...b380) are allowed");
            return std::nullopt;
        }
        if (!proto::check_host_command(request).allowed()) {
            set_error("command refused by the safety check");
            return std::nullopt;
        }
        const auto found = std::find_if(all_characteristics_.begin(), all_characteristics_.end(),
                                        [&wanted](const Characteristic& c) { return c.Uuid() == wanted; });
        if (found == all_characteristics_.end()) {
            set_error("characteristic not found in the controller service");
            return std::nullopt;
        }
        std::vector<std::uint8_t> report(prefix.begin(), prefix.end());
        report.insert(report.end(), request.begin(), request.end());
        report.resize(report.size() + padding, 0x00);
        std::lock_guard command_lock(command_mutex_);
        {
            std::lock_guard lock(response_mutex_);
            pending_.assign(request.begin(), request.end());
            response_bytes_.reset();
        }
        if (!write(*found, report.data(), report.size(), "combined report write")) {
            return std::nullopt;
        }
        std::unique_lock lock(response_mutex_);
        if (!response_ready_.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                                      [this] { return response_bytes_.has_value(); })) {
            pending_.clear();
            return std::nullopt;
        }
        pending_.clear();
        return std::move(response_bytes_);
    }

    bool rediscover_services() override {
        try {
            const auto services = device_.GetGattServicesAsync(BluetoothCacheMode::Uncached).get();
            return services.Status() == GattCommunicationStatus::Success;
        } catch (const winrt::hresult_error& e) {
            set_error(describe("service discovery failed", e));
            return false;
        }
    }

private:
    static std::string status_text(GattCommunicationStatus status) {
        switch (status) {
            case GattCommunicationStatus::Success: return "success";
            case GattCommunicationStatus::Unreachable: return "unreachable";
            case GattCommunicationStatus::ProtocolError: return "protocol error";
            case GattCommunicationStatus::AccessDenied: return "access denied, another program may hold the controller";
        }
        return "unknown status";
    }

    void set_error(std::string message) {
        std::lock_guard lock(error_mutex_);
        error_ = std::move(message);
    }

    bool enable_notifications(const Characteristic& characteristic, std::string& error) {
        const auto status = characteristic
                                .WriteClientCharacteristicConfigurationDescriptorAsync(
                                    GattClientCharacteristicConfigurationDescriptorValue::Notify)
                                .get();
        if (status != GattCommunicationStatus::Success) {
            error = "cannot enable notifications (" + status_text(status) + ")";
            return false;
        }
        return true;
    }

    // The console writes 85 00 to the "report rate" descriptor of the report 0x09 characteristic
    // (handle 0x0010) before enabling its notifications.
    void enable_pro_report_rate(const Characteristic& input) {
        const auto descriptors =
            input.GetDescriptorsForUuidAsync(parse_uuid(proto::gatt::kReportRateDescriptor), BluetoothCacheMode::Uncached)
                .get();
        if (descriptors.Status() == GattCommunicationStatus::Success && descriptors.Descriptors().Size() > 0) {
            const std::array<std::uint8_t, 2> rate = {0x85, 0x00};
            descriptors.Descriptors().GetAt(0).WriteValueWithResultAsync(to_buffer(rate.data(), rate.size())).get();
        }
    }

    bool write(const Characteristic& characteristic, const std::uint8_t* data, std::size_t size, const char* what) {
        if (abandoned_) {
            set_error(std::string(what) + ": controller gone");
            return false;
        }
        try {
            std::lock_guard lock(write_mutex_);
            const auto result = characteristic
                                    .WriteValueWithResultAsync(to_buffer(data, size), GattWriteOption::WriteWithoutResponse)
                                    .get();
            if (result.Status() != GattCommunicationStatus::Success) {
                set_error(std::string(what) + " failed (" + status_text(result.Status()) + ")");
                return false;
            }
            return true;
        } catch (const winrt::hresult_error& e) {
            set_error(describe(what, e));
            return false;
        }
    }

    void on_response(const GattValueChangedEventArgs& args, std::size_t prefix) {
        const auto bytes = to_bytes(args.CharacteristicValue());
        std::lock_guard lock(response_mutex_);
        if (pending_.empty() || response_bytes_) {
            return;
        }
        // Extended responses carry a zero prefix whose length varies between descriptions
        // (0x0E or 0x0F bytes): accept the header at either offset.
        for (const std::size_t offset : {prefix, prefix + 1}) {
            if (offset > bytes.size()) {
                break;
            }
            const proto::ByteSpan candidate(bytes.data() + offset, bytes.size() - offset);
            if (transport::is_response_to(candidate, pending_)) {
                response_bytes_.emplace(candidate.begin(), candidate.end());
                response_ready_.notify_one();
                return;
            }
            if (prefix == 0) {
                break;
            }
        }
    }

    // Sets the subscriptions for host_channel_, the microphone and the IMU. Caller holds
    // input_mutex_.
    bool apply_input_locked() {
        bool microphone = false;
        bool imu = false;
        {
            std::lock_guard mic(microphone_mutex_);
            microphone = microphone_on_;
        }
        {
            std::lock_guard lock(imu_mutex_);
            imu = imu_on_;
        }
        const InputChannel wanted =
            host_channel_ == InputChannel::Pro09 && microphone ? InputChannel::ProHeadset09 : host_channel_;
        const bool microphone_listener = microphone && host_channel_ == InputChannel::Unified05;
        const bool imu_listener = imu && host_channel_ != InputChannel::Unified05;
        // Listeners stop before the input moves: one may sit on the characteristic the input moves
        // to (the headset report, report 0x05), and switching it off afterwards would silence the
        // input as well.
        if (!microphone_listener && microphone_listener_) {
            std::lock_guard listening(listen_mutex_);
            stop_listener_locked(parse_uuid(proto::gatt::kInputProHeadset));
            microphone_listener_ = false;
        }
        if (!imu_listener && imu_listener_) {
            std::lock_guard listening(listen_mutex_);
            stop_listener_locked(parse_uuid(proto::gatt::kInputUnified));
            imu_listener_ = false;
        }
        bool ok = true;
        if (wanted != input_channel_) {
            const bool was_started = static_cast<bool>(input_);
            stop_input();
            input_channel_ = wanted;
            {
                std::lock_guard mic(microphone_mutex_);
                split_headset_ = wanted == InputChannel::ProHeadset09 && host_channel_ == InputChannel::Pro09;
            }
            ok = !was_started || start_input();
        }
        if (microphone_listener && !microphone_listener_) {
            ok = listen(proto::gatt::kInputProHeadset, std::array<std::uint8_t, 2>{0x85, 0x00},
                        [this](proto::ByteSpan bytes, transport::Clock::time_point) { deliver_microphone(bytes); }) &&
                 ok;
            microphone_listener_ = true;
        }
        if (imu_listener && !imu_listener_) {
            ok = listen(proto::gatt::kInputUnified, std::nullopt,
                        [this](proto::ByteSpan bytes, transport::Clock::time_point at) { deliver_imu(bytes, at); }) &&
                 ok;
            imu_listener_ = true;
        }
        return ok;
    }

    // A report 0x05 notification to the IMU handler, with its report ID.
    void deliver_imu(proto::ByteSpan bytes, transport::Clock::time_point received_at) {
        transport::ReportHandler handler;
        {
            std::lock_guard lock(imu_mutex_);
            handler = imu_handler_;
        }
        if (!handler) {
            return;
        }
        std::vector<std::uint8_t> report(bytes.size() + 1);
        report[0] = proto::report_id::kUnified;
        std::copy(bytes.begin(), bytes.end(), report.begin() + 1);
        handler(transport::InputReport{proto::ByteSpan(report.data(), report.size()), received_at, false});
    }

    // A headset report's audio chunk to the microphone handler.
    void deliver_microphone(proto::ByteSpan headset_report) {
        const auto parsed = proto::parse_pro_headset_report(headset_report);
        if (!parsed) {
            return;
        }
        transport::MicrophoneHandler handler;
        {
            std::lock_guard mic(microphone_mutex_);
            handler = microphone_handler_;
        }
        if (handler) {
            handler(*parsed);
        }
    }

    // Subscribes to the characteristic of input_channel_. Caller holds input_mutex_.
    bool start_input() {
        auto& input = input_channel_ == InputChannel::Unified05 ? input_unified_
                      : input_channel_ == InputChannel::Pro09   ? input_pro_
                                                                : input_pro_headset_;
        if (!input) {
            set_error(input_channel_ == InputChannel::ProHeadset09
                          ? "headset report characteristic missing (firmware < 2.0.0?)"
                          : "input report characteristic missing");
            return false;
        }
        // 0 = headset report, delivered as is.
        const std::uint8_t report_id = input_channel_ == InputChannel::Unified05 ? proto::report_id::kUnified
                                       : input_channel_ == InputChannel::Pro09   ? proto::report_id::kPro
                                                                                 : 0;
        try {
            if (input_channel_ != InputChannel::Unified05) {
                enable_pro_report_rate(input);
            }
            // Each subscription carries its own report ID: a notification still in flight from
            // the previous channel during a switch keeps its correct ID.
            input_token_ = input.ValueChanged([this, report_id](const Characteristic&, const GattValueChangedEventArgs& args) {
                on_input(args, report_id);
            });
            std::string error;
            if (!enable_notifications(input, error)) {
                input.ValueChanged(input_token_);
                set_error(error);
                return false;
            }
            input_ = input;
            return true;
        } catch (const winrt::hresult_error& e) {
            set_error(describe("cannot start input reports", e));
            return false;
        }
    }

    // Caller holds listen_mutex_.
    void stop_listener_locked(const winrt::guid& uuid) {
        const auto it = std::find_if(listeners_.begin(), listeners_.end(),
                                     [&uuid](const Listener& l) { return l.characteristic.Uuid() == uuid; });
        if (it == listeners_.end()) {
            return;
        }
        try {
            it->characteristic.ValueChanged(it->token);
            if (!abandoned_) {
                it->characteristic
                    .WriteClientCharacteristicConfigurationDescriptorAsync(GattClientCharacteristicConfigurationDescriptorValue::None)
                    .get();
            }
        } catch (const winrt::hresult_error&) {
            // Disconnected: nothing to switch off.
        }
        listeners_.erase(it);
    }

    // Caller holds input_mutex_.
    void stop_input() {
        if (!input_) {
            return;
        }
        try {
            input_.ValueChanged(input_token_);
            if (!abandoned_) {  // a dead link would hold this call for seconds
                input_.WriteClientCharacteristicConfigurationDescriptorAsync(
                          GattClientCharacteristicConfigurationDescriptorValue::None)
                    .get();
            }
        } catch (const winrt::hresult_error&) {
            // Disconnected: nothing to switch off.
        }
        input_ = nullptr;
    }

    // report_id 0: headset report, passed on without a report ID.
    void on_input(const GattValueChangedEventArgs& args, std::uint8_t report_id) {
        const auto received_at = transport::Clock::now();
        const auto value = args.CharacteristicValue();
        bool split = false;
        if (report_id == 0) {
            std::lock_guard mic(microphone_mutex_);
            split = split_headset_;
        }
        if (split) {
            // Headset report for the microphone: the audio goes to the microphone handler, the
            // rest is report 0x09 again (length and audio removed after the headset state, the
            // first-chunk mark cleared, ID added).
            const auto bytes = to_bytes(value);
            deliver_microphone(proto::ByteSpan(bytes.data(), bytes.size()));
            constexpr std::size_t kInserted = proto::kHeadsetAudioInsertOffset, kInsertedSize = proto::kHeadsetAudioInsertSize;
            if (bytes.size() < kInserted + kInsertedSize) {
                return;
            }
            std::vector<std::uint8_t> report;
            report.reserve(bytes.size() + 1 - kInsertedSize);
            report.push_back(proto::report_id::kPro);
            report.insert(report.end(), bytes.begin(), bytes.begin() + kInserted);
            report.insert(report.end(), bytes.begin() + kInserted + kInsertedSize, bytes.end());
            report[kInserted] = static_cast<std::uint8_t>(report[kInserted] & ~proto::kHeadsetFirstChunk);  // state, at 0x0D + ID
            if (handler_) {
                handler_(transport::InputReport{proto::ByteSpan(report.data(), report.size()), received_at, false});
            }
            return;
        }
        const std::size_t prefix = report_id != 0 ? 1 : 0;
        std::vector<std::uint8_t> report(value.Length() + prefix);
        if (prefix != 0) {
            report[0] = report_id;  // USB framing for every consumer
        }
        if (value.Length() != 0) {
            winrt::Windows::Storage::Streams::DataReader::FromBuffer(value).ReadBytes(
                winrt::array_view<std::uint8_t>(report.data() + prefix, report.data() + report.size()));
        }
        if (handler_) {
            handler_(transport::InputReport{proto::ByteSpan(report.data(), report.size()), received_at, report_id == 0});
        }
    }

    BluetoothLEDevice device_;
    GattSession session_;
    InputChannel input_channel_;  // the subscribed one
    InputChannel host_channel_;   // the report the host selected (0x05 or 0x09)
    bool microphone_listener_ = false;  // headset report listened to besides report 0x05
    bool imu_listener_ = false;         // report 0x05 listened to besides report 0x09
    BluetoothLEPreferredConnectionParametersRequest low_latency_request_{nullptr};

    Characteristic command_{nullptr};
    Characteristic response_{nullptr};
    Characteristic extended_response_{nullptr};
    Characteristic rumble_{nullptr};
    Characteristic input_unified_{nullptr};
    Characteristic input_pro_{nullptr};
    Characteristic input_pro_headset_{nullptr};
    std::vector<Characteristic> all_characteristics_;

    struct Listener {
        Characteristic characteristic{nullptr};
        winrt::event_token token{};
    };
    std::mutex listen_mutex_;
    std::vector<Listener> listeners_;
    Characteristic input_{nullptr};  // the started one

    winrt::event_token status_token_{};
    winrt::event_token response_token_{};
    winrt::event_token extended_token_{};
    winrt::event_token input_token_{};

    std::mutex command_mutex_;  // one command at a time
    std::mutex response_mutex_;
    std::condition_variable response_ready_;
    std::vector<std::uint8_t> pending_;
    std::optional<std::vector<std::uint8_t>> response_bytes_;

    std::mutex write_mutex_;
    std::mutex rumble_mutex_;
    std::uint8_t rumble_sequence_ = 0;

    std::mutex input_mutex_;  // start/stop/switch of the input subscription
    transport::ReportHandler handler_;
    std::mutex microphone_mutex_;  // the fields below, read on WinRT threads
    transport::MicrophoneHandler microphone_handler_;
    bool microphone_on_ = false;
    bool split_headset_ = false;  // the headset report stands in for report 0x09
    std::mutex imu_mutex_;        // the fields below, read on WinRT threads
    transport::ReportHandler imu_handler_;
    bool imu_on_ = false;
    std::atomic<bool> connected_{false};
    std::atomic<bool> abandoned_{false};

    mutable std::mutex error_mutex_;
    std::string error_;
};

}  // namespace

std::unique_ptr<BleTransport> connect_ble_transport(std::uint64_t address, InputChannel input, std::string& error) {
    ensure_apartment();
    try {
        auto device = BluetoothLEDevice::FromBluetoothAddressAsync(address).get();
        if (!device) {
            error = "controller not reachable (turned off, or out of range)";
            return nullptr;
        }
        auto session = GattSession::FromDeviceIdAsync(device.BluetoothDeviceId()).get();
        session.MaintainConnection(true);
        auto transport = std::make_unique<WinRtBleTransport>(std::move(device), std::move(session), input);
        if (!transport->setup(error)) {
            return nullptr;
        }
        return transport;
    } catch (const winrt::hresult_error& e) {
        error = describe("Bluetooth connection failed", e);
        return nullptr;
    }
}

}  // namespace pad2link::ble_win
