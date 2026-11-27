// Adapter information and advertisement scanning.
#include <winrt/Windows.Devices.Bluetooth.Advertisement.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "pad2link/ble_win/ble_transport.hpp"
#include "pad2link/protocol/advertisement.hpp"
#include "pad2link/protocol/ids.hpp"
#include "winrt_util.hpp"

namespace pad2link::ble_win {

namespace proto = pad2link::protocol;
using namespace winrt::Windows::Devices::Bluetooth;
using namespace winrt::Windows::Devices::Bluetooth::Advertisement;

std::optional<AdapterInfo> default_adapter(std::string& error) {
    ensure_apartment();
    try {
        const auto adapter = BluetoothAdapter::GetDefaultAsync().get();
        if (!adapter) {
            error = "no Bluetooth adapter";
            return std::nullopt;
        }
        return AdapterInfo{adapter.BluetoothAddress(), adapter.IsLowEnergySupported()};
    } catch (const winrt::hresult_error& e) {
        error = describe("cannot query the Bluetooth adapter", e);
        return std::nullopt;
    }
}

std::optional<FoundController> scan_for_controller(std::chrono::milliseconds timeout, std::uint64_t host_address,
                                                   std::string& error, const std::function<bool()>& cancelled,
                                                   bool other_hosts) {
    ensure_apartment();
    std::mutex mutex;
    std::condition_variable found_signal;
    std::optional<FoundController> found;
    try {
        BluetoothLEAdvertisementWatcher watcher;
        watcher.ScanningMode(BluetoothLEScanningMode::Active);
        // Only Nintendo's advertisements reach us: without the filter, every advertisement around
        // (mice, keyboards, phones) woke the process, about 4 % of a core while waiting.
        BluetoothLEManufacturerData nintendo;
        nintendo.CompanyId(proto::kNintendoBleCompanyId);
        watcher.AdvertisementFilter().Advertisement().ManufacturerData().Append(nintendo);
        const auto token = watcher.Received([&](const BluetoothLEAdvertisementWatcher&,
                                                const BluetoothLEAdvertisementReceivedEventArgs& args) {
            for (const auto& data : args.Advertisement().ManufacturerData()) {
                if (data.CompanyId() != proto::kNintendoBleCompanyId) {
                    continue;
                }
                const auto bytes = to_bytes(data.Data());
                const auto ad = proto::parse_advertisement(bytes);
                if (!ad || !ad->is_switch2_pro()) {
                    continue;
                }
                if (ad->host && !other_hosts && (host_address == 0 || proto::to_u64(*ad->host) != host_address)) {
                    continue;  // reconnecting to another host
                }
                std::lock_guard lock(mutex);
                if (!found) {
                    found = FoundController{args.BluetoothAddress(), *ad, args.RawSignalStrengthInDBm(),
                                            args.IsConnectable(), args.IsDirected()};
                    found_signal.notify_one();
                }
            }
        });
        watcher.Start();
        bool aborted = false;
        bool stopped = false;
        {
            std::unique_lock lock(mutex);
            const auto deadline = std::chrono::steady_clock::now() + timeout;
            while (!found && std::chrono::steady_clock::now() < deadline) {
                found_signal.wait_for(lock, std::chrono::milliseconds(200));
                if (watcher.Status() == BluetoothLEAdvertisementWatcherStatus::Aborted) {
                    aborted = true;
                    break;
                }
                if (cancelled && cancelled()) {
                    stopped = true;
                    break;
                }
            }
        }
        watcher.Stop();
        watcher.Received(token);
        if (aborted) {
            error = "Bluetooth scan aborted: is Bluetooth turned on?";
            return std::nullopt;
        }
        if (stopped && !found) {
            error = "scan cancelled";
            return std::nullopt;
        }
    } catch (const winrt::hresult_error& e) {
        error = describe("Bluetooth scan failed", e);
        return std::nullopt;
    }
    std::lock_guard lock(mutex);
    if (!found) {
        error = "no Switch 2 Pro Controller seen: press a button on it after the scan starts (paired with this PC), "
                "or its SYNC button (not paired yet); its LEDs must be blinking";
    }
    return found;
}

bool scan_all_advertisements(std::chrono::milliseconds duration,
                             const std::function<void(const FoundController&)>& on_advertisement, std::string& error,
                             const std::function<bool()>& cancelled) {
    ensure_apartment();
    try {
        BluetoothLEAdvertisementWatcher watcher;
        watcher.ScanningMode(BluetoothLEScanningMode::Active);
        const auto token = watcher.Received([&](const BluetoothLEAdvertisementWatcher&,
                                                const BluetoothLEAdvertisementReceivedEventArgs& args) {
            for (const auto& data : args.Advertisement().ManufacturerData()) {
                if (data.CompanyId() != proto::kNintendoBleCompanyId) {
                    continue;
                }
                if (const auto ad = proto::parse_advertisement(to_bytes(data.Data()))) {
                    on_advertisement(FoundController{args.BluetoothAddress(), *ad, args.RawSignalStrengthInDBm(),
                                                  args.IsConnectable(), args.IsDirected()});
                }
            }
        });
        watcher.Start();
        const auto deadline = std::chrono::steady_clock::now() + duration;
        while (std::chrono::steady_clock::now() < deadline && !(cancelled && cancelled())) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if (watcher.Status() == BluetoothLEAdvertisementWatcherStatus::Aborted) {
                error = "Bluetooth scan aborted: is Bluetooth turned on?";
                break;
            }
        }
        watcher.Stop();
        watcher.Received(token);
    } catch (const winrt::hresult_error& e) {
        error = describe("Bluetooth scan failed", e);
    }
    return error.empty();
}

}  // namespace pad2link::ble_win
