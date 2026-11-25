// Read-only listing of the connected Bluetooth LE links and their parameters, to understand how
// the controller shares the adapter's radio time with keyboards, mice and headsets.
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "pad2link/ble_win/ble_transport.hpp"
#include "winrt_util.hpp"

namespace pad2link::ble_win {

using namespace winrt::Windows::Devices::Bluetooth;
using namespace winrt::Windows::Devices::Enumeration;

namespace {

std::string phy_name(const BluetoothLEConnectionPhyInfo& info) {
    if (info.IsUncoded2MPhy()) {
        return "2M";
    }
    if (info.IsCodedPhy()) {
        return "Coded";
    }
    if (info.IsUncoded1MPhy()) {
        return "1M";
    }
    return "";
}

}  // namespace

std::vector<ConnectionPreset> connection_presets(std::string& error) {
    ensure_apartment();
    std::vector<ConnectionPreset> presets;
    try {
        const auto add = [&presets](const char* name, const BluetoothLEPreferredConnectionParameters& p) {
            presets.push_back(ConnectionPreset{name, p.MinConnectionInterval() * 1.25, p.MaxConnectionInterval() * 1.25,
                                               p.ConnectionLatency(), p.LinkTimeout() * 10.0});
        };
        add("Balanced", BluetoothLEPreferredConnectionParameters::Balanced());
        add("ThroughputOptimized", BluetoothLEPreferredConnectionParameters::ThroughputOptimized());
        add("PowerOptimized", BluetoothLEPreferredConnectionParameters::PowerOptimized());
    } catch (const winrt::hresult_error& e) {
        error = describe("cannot read the connection presets", e);
    }
    return presets;
}

std::vector<LinkInfo> connected_le_links(std::string& error) {
    ensure_apartment();
    std::vector<LinkInfo> links;
    try {
        const auto selector = BluetoothLEDevice::GetDeviceSelectorFromConnectionStatus(BluetoothConnectionStatus::Connected);
        for (const auto& information : DeviceInformation::FindAllAsync(selector).get()) {
            const auto device = BluetoothLEDevice::FromIdAsync(information.Id()).get();
            if (!device) {
                continue;
            }
            LinkInfo link;
            link.name = winrt::to_string(device.Name());
            link.address = device.BluetoothAddress();
            try {
                const auto parameters = device.GetConnectionParameters();
                link.interval_ms = parameters.ConnectionInterval() * 1.25;
                link.latency = parameters.ConnectionLatency();
                link.supervision_timeout_ms = parameters.LinkTimeout() * 10.0;
                const auto phy = device.GetConnectionPhy();
                const auto tx = phy_name(phy.TransmitInfo());
                const auto rx = phy_name(phy.ReceiveInfo());
                link.phy = tx == rx ? tx : tx + "/" + rx;
            } catch (const winrt::hresult_error&) {
                // Parameters unavailable for this device (older Windows or driver).
            }
            links.push_back(link);
            device.Close();
        }
    } catch (const winrt::hresult_error& e) {
        error = describe("cannot list the Bluetooth LE devices", e);
    }
    return links;
}

namespace {

class WinRtLinkAlignment final : public LinkAlignment {
public:
    ~WinRtLinkAlignment() override {
        for (auto& request : requests_) {
            try {
                request.Close();  // cancels the preferred parameters
            } catch (const winrt::hresult_error&) {
            }
        }
        for (auto& device : devices_) {
            try {
                device.Close();
            } catch (const winrt::hresult_error&) {
            }
        }
    }

    WinRtLinkAlignment() = default;
    WinRtLinkAlignment(const WinRtLinkAlignment&) = delete;
    WinRtLinkAlignment& operator=(const WinRtLinkAlignment&) = delete;

    std::size_t aligned_count() const noexcept override { return requests_.size(); }

    void add(BluetoothLEDevice device, BluetoothLEPreferredConnectionParametersRequest request) {
        devices_.push_back(std::move(device));
        requests_.push_back(std::move(request));
    }

private:
    std::vector<BluetoothLEDevice> devices_;
    std::vector<BluetoothLEPreferredConnectionParametersRequest> requests_;
};

}  // namespace

std::unique_ptr<LinkAlignment> align_other_links(std::uint64_t controller_address, std::string& error) {
    ensure_apartment();
    auto alignment = std::make_unique<WinRtLinkAlignment>();
    try {
        const auto selector = BluetoothLEDevice::GetDeviceSelectorFromConnectionStatus(BluetoothConnectionStatus::Connected);
        for (const auto& information : DeviceInformation::FindAllAsync(selector).get()) {
            auto device = BluetoothLEDevice::FromIdAsync(information.Id()).get();
            if (!device || device.BluetoothAddress() == controller_address) {
                continue;
            }
            auto request =
                device.RequestPreferredConnectionParameters(BluetoothLEPreferredConnectionParameters::ThroughputOptimized());
            if (request) {
                alignment->add(std::move(device), std::move(request));
            }
        }
    } catch (const winrt::hresult_error& e) {
        error = describe("cannot align the other Bluetooth LE links", e);
    }
    return alignment;
}

}  // namespace pad2link::ble_win
