#include "pad2link/usb_emu/switch2_device.hpp"

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>

#include "switch2_data.hpp"

namespace pad2link::usb_emu {

namespace {

namespace request {
constexpr std::uint8_t kGetStatus = 0x00;
constexpr std::uint8_t kClearFeature = 0x01;
constexpr std::uint8_t kSetFeature = 0x03;
constexpr std::uint8_t kSetAddress = 0x05;
constexpr std::uint8_t kGetDescriptor = 0x06;
constexpr std::uint8_t kGetConfiguration = 0x08;
constexpr std::uint8_t kSetConfiguration = 0x09;
constexpr std::uint8_t kGetInterface = 0x0A;
constexpr std::uint8_t kSetInterface = 0x0B;
// HID class
constexpr std::uint8_t kHidGetReport = 0x01;
constexpr std::uint8_t kHidSetReport = 0x09;
constexpr std::uint8_t kHidSetIdle = 0x0A;
constexpr std::uint8_t kHidSetProtocol = 0x0B;
}  // namespace request

namespace descriptor {
constexpr std::uint8_t kDevice = 0x01;
constexpr std::uint8_t kConfiguration = 0x02;
constexpr std::uint8_t kString = 0x03;
constexpr std::uint8_t kQualifier = 0x06;
constexpr std::uint8_t kHid = 0x21;
constexpr std::uint8_t kHidReport = 0x22;
}  // namespace descriptor

constexpr std::uint8_t kMsOsStringIndex = 0xEE;
constexpr std::uint8_t kMsOsVendorCode = 0x01;  // as announced by the real controller
constexpr std::uint16_t kMsOsCompatIdIndex = 0x0004;
constexpr std::uint16_t kMsOsExtendedPropertiesIndex = 0x0005;

// iManufacturer 1, iProduct 2, iSerialNumber 3, iConfiguration 4, interface strings 5 and 6.
const char* const kStrings[] = {nullptr, "Nintendo", "Pro Controller", "00", "Config_0", "If_Hid", "Pro Controller"};

ControlResult truncated(std::vector<std::uint8_t> data, std::uint16_t length) {
    if (data.size() > length) {
        data.resize(length);
    }
    return {false, std::move(data)};
}

template <typename Array>
std::vector<std::uint8_t> to_vector(const Array& array) {
    return {array.begin(), array.end()};
}

ControlResult stall() { return {true, {}}; }
ControlResult ack() { return {false, {}}; }

}  // namespace

std::vector<std::uint8_t> make_string_descriptor(const char* text) {
    const std::size_t length = std::strlen(text);
    std::vector<std::uint8_t> out = {static_cast<std::uint8_t>(2 + 2 * length), descriptor::kString};
    for (std::size_t i = 0; i < length; ++i) {
        out.push_back(static_cast<std::uint8_t>(text[i]));
        out.push_back(0);
    }
    return out;
}

std::vector<std::uint8_t> make_extended_properties(const char* name, const char* value) {
    const auto utf16 = [](const char* text) {
        std::vector<std::uint8_t> out;
        for (const char* p = text; *p != '\0'; ++p) {
            out.push_back(static_cast<std::uint8_t>(*p));
            out.push_back(0);
        }
        out.push_back(0);  // terminating NUL
        out.push_back(0);
        return out;
    };
    const auto put32 = [](std::vector<std::uint8_t>& v, std::uint32_t x) {
        for (int i = 0; i < 4; ++i) {
            v.push_back(static_cast<std::uint8_t>(x >> (8 * i)));
        }
    };
    const auto put16 = [](std::vector<std::uint8_t>& v, std::uint16_t x) {
        v.push_back(static_cast<std::uint8_t>(x));
        v.push_back(static_cast<std::uint8_t>(x >> 8));
    };
    const auto name_bytes = utf16(name);
    const auto value_bytes = utf16(value);
    std::vector<std::uint8_t> section;
    put32(section, static_cast<std::uint32_t>(14 + name_bytes.size() + value_bytes.size()));  // dwSize
    put32(section, 1);                                                                         // REG_SZ
    put16(section, static_cast<std::uint16_t>(name_bytes.size()));
    section.insert(section.end(), name_bytes.begin(), name_bytes.end());
    put32(section, static_cast<std::uint32_t>(value_bytes.size()));
    section.insert(section.end(), value_bytes.begin(), value_bytes.end());

    std::vector<std::uint8_t> out;
    put32(out, static_cast<std::uint32_t>(10 + section.size()));  // dwLength
    put16(out, 0x0100);                                             // bcdVersion
    put16(out, kMsOsExtendedPropertiesIndex);
    put16(out, 1);  // wCount
    out.insert(out.end(), section.begin(), section.end());
    return out;
}

Switch2Device::Switch2Device()
    : extended_properties_(make_extended_properties("DeviceInterfaceGUID", kDeviceInterfaceGuid)) {
    const auto& d = data::kDeviceDescriptor;
    exported_.path = "/sys/devices/pad2link/usb1/1-1";
    exported_.bus_id = "1-1";
    // Full speed, like the real controller: its 64-byte bulk endpoints are only valid at full
    // speed, and bInterval 4 then means 4 ms (the 250 Hz measured on Windows).
    exported_.speed = UsbSpeed::Full;
    exported_.vendor_id = static_cast<std::uint16_t>(d[8] | (d[9] << 8));
    exported_.product_id = static_cast<std::uint16_t>(d[10] | (d[11] << 8));
    exported_.bcd_device = static_cast<std::uint16_t>(d[12] | (d[13] << 8));
    exported_.device_class = d[4];
    exported_.device_subclass = d[5];
    exported_.device_protocol = d[6];
    exported_.configuration_value = data::kConfigDescriptor[5];
    exported_.configuration_count = d[17];
    // Interface descriptors inside the configuration descriptor.
    const auto& c = data::kConfigDescriptor;
    for (std::size_t i = 0; i + 1 < c.size() && c[i] != 0; i += c[i]) {
        if (c[i + 1] == 0x04 && i + 8 < c.size()) {
            exported_.interfaces.push_back({c[i + 5], c[i + 6], c[i + 7]});
        }
    }
}

ControlResult Switch2Device::control(const SetupPacket& setup, protocol::ByteSpan out_data) {
    const std::uint8_t type = static_cast<std::uint8_t>(setup.request_type & 0x60);  // standard/class/vendor
    if (type == 0x40) {
        return vendor_request(setup);
    }
    if (type == 0x20) {  // HID class requests on interface 0
        switch (setup.request) {
            case request::kHidSetIdle:
            case request::kHidSetProtocol:
                return ack();
            case request::kHidSetReport:
                out_transfer(1, out_data);  // output report through EP0
                return ack();
            case request::kHidGetReport: {
                std::lock_guard lock(mutex_);
                if (!reports_.empty()) {
                    return truncated(reports_.back(), setup.length);
                }
                return truncated(to_vector(data::kTemplateReport09), setup.length);
            }
            default:
                return stall();
        }
    }
    switch (setup.request) {
        case request::kGetDescriptor:
            return get_descriptor(setup);
        case request::kGetStatus:
            // Device: self powered (as the real controller reports); interface/endpoint: 0.
            return truncated({static_cast<std::uint8_t>((setup.request_type & 0x1F) == 0 ? 0x01 : 0x00), 0x00},
                             setup.length);
        case request::kGetConfiguration:
            return truncated({exported_.configuration_value}, setup.length);
        case request::kGetInterface:
            return truncated({0x00}, setup.length);
        case request::kSetAddress:
        case request::kSetConfiguration:
        case request::kSetInterface:
        case request::kClearFeature:
        case request::kSetFeature:
            return ack();
        default:
            return stall();
    }
}

ControlResult Switch2Device::get_descriptor(const SetupPacket& setup) const {
    const auto type = static_cast<std::uint8_t>(setup.value >> 8);
    const auto index = static_cast<std::uint8_t>(setup.value & 0xFF);
    switch (type) {
        case descriptor::kDevice:
            return truncated(to_vector(data::kDeviceDescriptor), setup.length);
        case descriptor::kConfiguration:
            return truncated(to_vector(data::kConfigDescriptor), setup.length);
        case descriptor::kQualifier:
            // High-speed capable, like the real controller.
            return truncated({0x0A, descriptor::kQualifier, 0x00, 0x02, 0x00, 0x00, 0x00, 0x40, 0x01, 0x00},
                             setup.length);
        case descriptor::kString:
            if (index == 0) {
                return truncated({0x04, descriptor::kString, 0x09, 0x04}, setup.length);  // en-US
            }
            if (index == kMsOsStringIndex) {
                auto ms = make_string_descriptor("MSFT100");
                ms[0] = 0x12;
                ms.push_back(kMsOsVendorCode);
                ms.push_back(0x00);
                return truncated(ms, setup.length);
            }
            if (index < std::size(kStrings)) {
                return truncated(make_string_descriptor(kStrings[index]), setup.length);
            }
            return stall();
        case descriptor::kHid: {
            // Inside the configuration descriptor, after the interface association descriptor.
            const auto& c = data::kConfigDescriptor;
            for (std::size_t i = 0; i + 1 < c.size() && c[i] != 0; i += c[i]) {
                if (c[i + 1] == descriptor::kHid && i + c[i] <= c.size()) {
                    return truncated({c.begin() + static_cast<std::ptrdiff_t>(i),
                                      c.begin() + static_cast<std::ptrdiff_t>(i + c[i])},
                                     setup.length);
                }
            }
            return stall();
        }
        case descriptor::kHidReport:
            return truncated(to_vector(data::kHidReportDescriptor), setup.length);
        default:
            return stall();  // BOS, other speed configuration...: not supported (USB 2.0 device)
    }
}

ControlResult Switch2Device::vendor_request(const SetupPacket& setup) const {
    if (setup.request != kMsOsVendorCode) {
        return stall();
    }
    if (setup.index == kMsOsCompatIdIndex) {
        return truncated(to_vector(data::kMsOsCompatId), setup.length);
    }
    if (setup.index == kMsOsExtendedPropertiesIndex) {
        return truncated(extended_properties_, setup.length);
    }
    return stall();
}

void Switch2Device::out_transfer(std::uint32_t endpoint, protocol::ByteSpan data) {
    HostDataHandler handler;
    {
        std::lock_guard lock(mutex_);
        handler = endpoint == 2 ? command_handler_ : output_report_handler_;
    }
    if (handler) {
        handler(data);
    }
}

std::optional<Switch2Device::Bytes> Switch2Device::take_in(std::uint32_t endpoint, std::size_t max_length) {
    std::lock_guard lock(mutex_);
    if (endpoint == 1) {
        if (reports_.empty()) {
            return std::nullopt;
        }
        Bytes report = std::move(reports_.front());
        reports_.pop_front();
        if (report.size() > max_length) {
            report.resize(max_length);
        }
        return report;
    }
    if (endpoint == 2 && !responses_.empty()) {
        const std::size_t count = std::min(max_length, responses_.size());
        Bytes chunk(responses_.begin(), responses_.begin() + static_cast<std::ptrdiff_t>(count));
        responses_.erase(responses_.begin(), responses_.begin() + static_cast<std::ptrdiff_t>(count));
        return chunk;
    }
    return std::nullopt;
}

void Switch2Device::on_command(HostDataHandler handler) {
    std::lock_guard lock(mutex_);
    command_handler_ = std::move(handler);
}

void Switch2Device::on_output_report(HostDataHandler handler) {
    std::lock_guard lock(mutex_);
    output_report_handler_ = std::move(handler);
}

void Switch2Device::on_data_ready(DataReadyHandler handler) {
    std::lock_guard lock(mutex_);
    data_ready_handler_ = std::move(handler);
}

void Switch2Device::push_input_report(protocol::ByteSpan report) {
    {
        std::lock_guard lock(mutex_);
        reports_.emplace_back(report.begin(), report.end());
        while (reports_.size() > kMaxQueuedReports) {
            reports_.pop_front();
        }
    }
    notify(1);
}

void Switch2Device::push_command_response(protocol::ByteSpan response) {
    {
        std::lock_guard lock(mutex_);
        responses_.insert(responses_.end(), response.begin(), response.end());
    }
    notify(2);
}

void Switch2Device::notify(std::uint32_t endpoint) {
    DataReadyHandler handler;
    {
        std::lock_guard lock(mutex_);
        handler = data_ready_handler_;
    }
    if (handler) {
        handler(endpoint);
    }
}

}  // namespace pad2link::usb_emu
