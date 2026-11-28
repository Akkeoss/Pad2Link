#include "pad2link/transport/setup.hpp"

#include <cstdint>
#include <optional>
#include <vector>

#include <algorithm>
#include <functional>
#include <array>

#include "pad2link/protocol/command.hpp"
#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/pairing.hpp"

namespace pad2link::transport {

namespace proto = pad2link::protocol;

namespace {

namespace flash_address {
constexpr std::uint32_t kFactoryInfo = 0x13000;
constexpr std::uint32_t kGyroBias = 0x13040;
constexpr std::uint32_t kFactoryLeftStick = 0x13080;
constexpr std::uint32_t kFactoryRightStick = 0x130C0;
constexpr std::uint32_t kAccelBias = 0x13100;
constexpr std::uint32_t kUserLeftStick = 0x1FC040;
constexpr std::uint32_t kUserRightStick = 0x1FC080;
}  // namespace flash_address

// Sends a command and returns the response only if it answers that command.
std::optional<std::vector<std::uint8_t>> exchange(Transport& transport, const proto::CommandBuffer& command) {
    if (!command.ok()) {
        return std::nullopt;
    }
    auto response = transport.command(command.view(), kDefaultCommandTimeoutMs);
    if (!response || !is_response_to(*response, command.view())) {
        return std::nullopt;
    }
    return response;
}

// Reads one 0x40-byte flash block into `out`. Returns false if the controller did not answer.
bool read_flash_block(Transport& transport, std::uint32_t address, std::vector<std::uint8_t>& out) {
    const auto response = exchange(transport, proto::make_read_flash_block(transport.kind(), address));
    if (!response) {
        return false;
    }
    const auto block = proto::parse_flash_block_response(*response);
    if (!block) {
        return false;
    }
    out.assign(block->begin(), block->end());
    return true;
}

// True if `bytes` contains `key`, in either byte order.
bool contains_key(const std::vector<std::uint8_t>& bytes, const proto::Key128& key) {
    proto::Key128 reversed = key;
    std::reverse(reversed.begin(), reversed.end());
    const std::array<const proto::Key128*, 2> needles = {&key, &reversed};
    for (const auto* needle : needles) {
        if (std::search(bytes.begin(), bytes.end(), needle->begin(), needle->end()) != bytes.end()) {
            return true;
        }
    }
    return false;
}

}  // namespace

bool is_response_to(proto::ByteSpan response, proto::ByteSpan request) noexcept {
    return response.size() >= proto::kCommandHeaderSize && request.size() >= proto::kCommandHeaderSize &&
           response[0] == request[0] && response[3] == request[3];
}

DeviceInfo read_device_info(Transport& transport) {
    DeviceInfo info;
    if (const auto response = exchange(transport, proto::make_firmware_info(transport.kind()))) {
        info.firmware = proto::parse_firmware_info_response(*response);
    }

    std::vector<std::uint8_t> block;
    if (read_flash_block(transport, flash_address::kFactoryInfo, block)) {
        info.serial = proto::parse_serial_number(block);
    }
    if (read_flash_block(transport, flash_address::kGyroBias, block)) {
        info.gyro_bias = proto::parse_gyro_bias_block(block);
    }
    if (read_flash_block(transport, flash_address::kAccelBias, block)) {
        info.accel_bias = proto::parse_accel_bias_block(block);
    }

    if (read_flash_block(transport, flash_address::kUserLeftStick, block)) {
        info.left_stick = proto::parse_user_stick_block(block);
        info.left_stick_user = info.left_stick.has_value();
    }
    if (!info.left_stick && read_flash_block(transport, flash_address::kFactoryLeftStick, block)) {
        info.left_stick = proto::parse_factory_stick_block(block);
    }
    if (read_flash_block(transport, flash_address::kUserRightStick, block)) {
        info.right_stick = proto::parse_user_stick_block(block);
        info.right_stick_user = info.right_stick.has_value();
    }
    if (!info.right_stick && read_flash_block(transport, flash_address::kFactoryRightStick, block)) {
        info.right_stick = proto::parse_factory_stick_block(block);
    }
    return info;
}

InitResult initialize_usb(Transport& transport, std::uint8_t player_leds) {
    InitResult result;
    const auto send = [&](const proto::CommandBuffer& command) {
        ++result.sent;
        if (exchange(transport, command)) {
            ++result.answered;
        }
    };
    for (const auto& command : proto::make_usb_init_sequence()) {
        send(command);
    }
    send(proto::make_select_input_report(proto::Transport::Usb, proto::report_id::kPro));
    send(proto::make_usb_start_hid_output());
    send(proto::make_player_leds(proto::Transport::Usb, player_leds));
    return result;
}

InitResult enable_usb_features(Transport& transport) {
    InitResult result;
    for (const auto& command : proto::make_usb_init_sequence()) {
        const bool features = command.ok() && (command.bytes[0] == proto::cmd::kFeatureSelect ||
                                               (command.bytes[0] == proto::cmd::kVibration && command.bytes[3] == 0x08));
        if (features) {
            ++result.sent;
            if (exchange(transport, command)) {
                ++result.answered;
            }
        }
    }
    return result;
}

InitResult initialize_ble(Transport& transport, std::uint8_t player_leds) {
    constexpr auto bt = proto::Transport::Bluetooth;
    InitResult result;
    const auto send = [&](const proto::CommandBuffer& command) {
        ++result.sent;
        if (exchange(transport, command)) {
            ++result.answered;
        }
    };
    send(proto::make_command(proto::cmd::kUnknown07, 0x01, bt));  // 07/01, first command of the console
    send(proto::make_set_feature_mask(bt, proto::feature::kBluetoothDefault));
    // Same rumble setup payload as over USB, with the Bluetooth transport byte.
    for (auto command : proto::make_usb_init_sequence()) {
        if (command.ok() && command.bytes[0] == proto::cmd::kVibration && command.bytes[3] == 0x08) {
            proto::set_transport(command.bytes, bt);
            send(command);
        }
    }
    send(proto::make_enable_features(bt, proto::feature::kBluetoothDefault));
    send(proto::make_player_leds(bt, player_leds));
    return result;
}

std::optional<std::vector<std::uint8_t>> read_pairing_info(Transport& transport) {
    std::vector<std::uint8_t> zone;
    std::vector<std::uint8_t> block;
    for (const std::uint32_t offset : {0x00u, 0x40u}) {
        if (!read_flash_block(transport, proto::flash::kPairingInfo + offset, block)) {
            return std::nullopt;
        }
        zone.insert(zone.end(), block.begin(), block.end());
    }
    return zone;
}

std::optional<std::vector<std::uint8_t>> read_flash(Transport& transport, std::uint32_t address, std::size_t block_count,
                                                     const std::function<void(std::size_t)>& progress) {
    std::vector<std::uint8_t> data;
    std::vector<std::uint8_t> block;
    for (std::size_t i = 0; i < block_count; ++i) {
        if (!read_flash_block(transport, address + static_cast<std::uint32_t>(i * proto::flash::kBlockSize), block)) {
            break;
        }
        data.insert(data.end(), block.begin(), block.end());
        if (progress) {
            progress(i + 1);
        }
    }
    if (data.empty()) {
        return std::nullopt;
    }
    return data;
}

std::optional<std::vector<std::uint8_t>> read_pairing_zone(Transport& transport, std::size_t block_count) {
    return read_flash(transport, proto::flash::kPairingInfo, block_count);
}

PairingResult pair_with_host(Transport& transport, const proto::BdAddr& host, const proto::Key128& a1,
                             const proto::Key128& a2) {
    PairingResult result;
    result.ltk = proto::derive_ltk(a1);
    if (!exchange(transport, proto::make_pair_exchange_addresses(host, host))) {
        return result;
    }
    result.addresses = true;
    const auto keys = exchange(transport, proto::make_pair_exchange_keys(a1));
    if (!keys) {
        return result;
    }
    result.keys = true;
    result.b1_matches = contains_key(*keys, proto::kControllerKeyB1);
    const auto confirmation = exchange(transport, proto::make_pair_confirm_ltk(a2));
    if (!confirmation) {
        return result;
    }
    result.confirmed = true;
    result.b2_matches = contains_key(*confirmation, proto::compute_confirmation(result.ltk, a2));
    result.finalized = exchange(transport, proto::make_pair_finalize()).has_value();
    return result;
}

bool select_input_report(Transport& transport, std::uint8_t report_id) {
    return exchange(transport, proto::make_select_input_report(transport.kind(), report_id)).has_value();
}

}  // namespace pad2link::transport
