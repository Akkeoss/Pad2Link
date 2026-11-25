// Diagnostics: the controller's whole GATT table (services, characteristics, descriptors), to
// find the audio characteristics of firmware >= 2.0.0. Listing only: nothing is read, written
// or subscribed.
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include "pad2link/ble_win/ble_transport.hpp"
#include "winrt_util.hpp"

namespace pad2link::ble_win {

namespace {

using namespace winrt::Windows::Devices::Bluetooth;
using namespace winrt::Windows::Devices::Bluetooth::GenericAttributeProfile;

std::string uuid_text(const winrt::guid& uuid) {
    std::string text = winrt::to_string(winrt::to_hstring(uuid));  // "{XXXXXXXX-...}"
    text.erase(std::remove_if(text.begin(), text.end(), [](char c) { return c == '{' || c == '}'; }), text.end());
    std::transform(text.begin(), text.end(), text.begin(),
                   [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    return text;
}

std::string properties_text(GattCharacteristicProperties p) {
    struct Flag {
        GattCharacteristicProperties flag;
        const char* name;
    };
    static constexpr Flag kFlags[] = {
        {GattCharacteristicProperties::Broadcast, "broadcast"},
        {GattCharacteristicProperties::Read, "read"},
        {GattCharacteristicProperties::WriteWithoutResponse, "write-no-response"},
        {GattCharacteristicProperties::Write, "write"},
        {GattCharacteristicProperties::Notify, "notify"},
        {GattCharacteristicProperties::Indicate, "indicate"},
        {GattCharacteristicProperties::AuthenticatedSignedWrites, "signed-write"},
        {GattCharacteristicProperties::ExtendedProperties, "extended"},
        {GattCharacteristicProperties::ReliableWrites, "reliable-write"},
        {GattCharacteristicProperties::WritableAuxiliaries, "writable-aux"},
    };
    std::string text;
    for (const auto& f : kFlags) {
        if ((p & f.flag) == f.flag) {
            text += (text.empty() ? "" : " ") + std::string(f.name);
        }
    }
    return text;
}

}  // namespace

std::optional<GattTable> list_gatt_table(std::uint64_t address, std::string& error) {
    ensure_apartment();
    try {
        auto device = BluetoothLEDevice::FromBluetoothAddressAsync(address).get();
        if (!device) {
            error = "controller not reachable (turned off, or out of range)";
            return std::nullopt;
        }
        auto session = GattSession::FromDeviceIdAsync(device.BluetoothDeviceId()).get();
        session.MaintainConnection(true);
        const auto services = device.GetGattServicesAsync(BluetoothCacheMode::Uncached).get();
        if (services.Status() != GattCommunicationStatus::Success) {
            error = "cannot list the GATT services (status " + std::to_string(static_cast<int>(services.Status())) + ")";
            return std::nullopt;
        }
        GattTable table;
        for (const auto& service : services.Services()) {
            GattServiceInfo s{uuid_text(service.Uuid()), service.AttributeHandle(), {}};
            const auto characteristics = service.GetCharacteristicsAsync(BluetoothCacheMode::Uncached).get();
            if (characteristics.Status() == GattCommunicationStatus::Success) {
                for (const auto& c : characteristics.Characteristics()) {
                    GattCharacteristicInfo info{uuid_text(c.Uuid()), c.AttributeHandle(),
                                                properties_text(c.CharacteristicProperties()), {}};
                    const auto descriptors = c.GetDescriptorsAsync(BluetoothCacheMode::Uncached).get();
                    if (descriptors.Status() == GattCommunicationStatus::Success) {
                        for (const auto& d : descriptors.Descriptors()) {
                            info.descriptors.push_back(GattDescriptorInfo{uuid_text(d.Uuid()), d.AttributeHandle()});
                        }
                    }
                    s.characteristics.push_back(std::move(info));
                }
            }
            table.services.push_back(std::move(s));
        }
        table.max_pdu_size = session.MaxPduSize();
        session.MaintainConnection(false);
        session.Close();
        device.Close();
        return table;
    } catch (const winrt::hresult_error& e) {
        error = describe("GATT listing failed", e);
        return std::nullopt;
    }
}

}  // namespace pad2link::ble_win
