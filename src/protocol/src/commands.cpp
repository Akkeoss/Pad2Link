#include "pad2link/protocol/commands.hpp"

namespace pad2link::protocol {

namespace {

CommandBuffer make_u8_with_padding(std::uint8_t command, std::uint8_t subcommand, Transport transport,
                                   std::uint8_t value) noexcept {
    const std::array<std::uint8_t, 4> payload = {value, 0x00, 0x00, 0x00};
    return make_command(command, subcommand, transport, payload);
}

}  // namespace

CommandBuffer make_set_feature_mask(Transport transport, std::uint8_t mask) noexcept {
    return make_u8_with_padding(cmd::kFeatureSelect, sub::kFeatureSetMask, transport, mask);
}

CommandBuffer make_enable_features(Transport transport, std::uint8_t mask) noexcept {
    return make_u8_with_padding(cmd::kFeatureSelect, sub::kFeatureEnable, transport, mask);
}

CommandBuffer make_select_input_report(Transport transport, std::uint8_t report) noexcept {
    return make_u8_with_padding(cmd::kInit, sub::kInitSelectReport, transport, report);
}

CommandBuffer make_usb_start_hid_output() noexcept {
    const std::array<std::uint8_t, 8> payload = {0x01, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    return make_command(cmd::kInit, sub::kInitUsb, Transport::Usb, payload);
}

CommandBuffer make_player_leds(Transport transport, std::uint8_t mask) noexcept {
    const std::array<std::uint8_t, 8> payload = {static_cast<std::uint8_t>(mask & 0x0F), 0, 0, 0, 0, 0, 0, 0};
    return make_command(cmd::kPlayerLeds, sub::kLedsSetMask, transport, payload);
}

CommandBuffer make_play_vibration_sample(Transport transport, std::uint8_t sample) noexcept {
    return make_u8_with_padding(cmd::kVibration, sub::kVibrationPlaySample, transport, sample);
}

CommandBuffer make_power_off(Transport transport) noexcept {
    const std::array<std::uint8_t, 12> payload{};
    return make_command(cmd::kPower, sub::kPowerOff, transport, payload);
}

CommandBuffer make_headset_output(Transport transport, bool on) noexcept {
    const std::array<std::uint8_t, 1> payload = {static_cast<std::uint8_t>(on ? 0x01 : 0x00)};
    return make_command(cmd::kAudioOutput, sub::kAudioOutputSwitch, transport, payload);
}

CommandBuffer make_headset_mode(Transport transport, HeadsetMode mode) noexcept {
    const std::array<std::uint8_t, 1> payload = {static_cast<std::uint8_t>(mode)};
    return make_command(cmd::kAudioOutput, sub::kAudioOutputMode, transport, payload);
}

CommandBuffer make_headset_stream_format(Transport transport) noexcept {
    // 48000 Hz (u32 LE), 2 channels, 240 (u16 LE): the packet size in bytes.
    const std::array<std::uint8_t, 7> payload = {0x80, 0xBB, 0x00, 0x00, 0x02, 0xF0, 0x00};
    return make_command(cmd::kAudioStream, sub::kAudioStreamFormat, transport, payload);
}

CommandBuffer make_read_flash_block(Transport transport, std::uint32_t address) noexcept {
    std::array<std::uint8_t, 8> payload{};
    write_u32le(payload, 4, address);
    return make_command(cmd::kFlash, sub::kFlashReadBlock, transport, payload);
}

CommandBuffer make_read_memory(Transport transport, std::uint32_t address, std::uint8_t length) noexcept {
    const std::size_t limit = transport == Transport::Usb ? flash::kMaxReadUsb : flash::kMaxReadBluetooth;
    if (length == 0 || length > limit) {
        return {};
    }
    std::array<std::uint8_t, 8> payload = {length, 0x7E, 0x00, 0x00, 0, 0, 0, 0};
    write_u32le(payload, 4, address);
    return make_command(cmd::kFlash, sub::kFlashReadMemory, transport, payload);
}

CommandBuffer make_firmware_info(Transport transport) noexcept {
    return make_command(cmd::kFirmwareInfo, sub::kFirmwareVersion, transport);
}

std::array<CommandBuffer, kUsbInitCommandCount> make_usb_init_sequence() noexcept {
    constexpr Transport usb = Transport::Usb;
    // Payload of 0A/08 as sent by SDL ("Set rumble data?"), 0x14 bytes.
    constexpr std::array<std::uint8_t, 0x14> rumble_setup = {
        0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x35,
        0x00, 0x46, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };
    const std::array<std::uint8_t, 4> grip_buttons = {0x01, 0x00, 0x00, 0x00};
    return {
        make_command(cmd::kUnknown07, 0x01, usb),
        make_set_feature_mask(usb, feature::kUsbDefault),
        make_command(cmd::kUnknown11, 0x01, usb),
        make_command(cmd::kVibration, sub::kVibrationRaw, usb, rumble_setup),
        make_enable_features(usb, feature::kUsbDefault),
        make_command(cmd::kNfc, 0x0C, usb),
        make_command(cmd::kNfc, 0x01, usb),  // "enable rumble" per SDL
        make_command(cmd::kChargingGrip, 0x02, usb, grip_buttons),
    };
}

std::optional<ByteSpan> parse_flash_block_response(ByteSpan response) noexcept {
    // header (8) + [read length, pad x3, address u32] (8) + data (0x40)
    constexpr std::size_t kDataOffset = kCommandHeaderSize + 8;
    const auto parsed = parse_response(response);
    if (!parsed || parsed->header.command != cmd::kFlash || response.size() < kDataOffset + flash::kBlockSize) {
        return std::nullopt;
    }
    return response.subspan(kDataOffset, flash::kBlockSize);
}

std::optional<FirmwareInfo> parse_firmware_info_response(ByteSpan response) noexcept {
    const auto parsed = parse_response(response);
    if (!parsed || parsed->header.command != cmd::kFirmwareInfo || parsed->payload.size() < 7) {
        return std::nullopt;
    }
    const ByteSpan p = parsed->payload;
    FirmwareInfo info;
    info.firmware = {p[0], p[1], p[2]};
    info.controller_type = p[3];
    info.bluetooth_patch = {p[4], p[5], p[6]};
    if (p.size() >= 11) {
        const Version dsp{p[8], p[9], p[10]};
        if (dsp != Version{0xFF, 0xFF, 0xFF}) {
            info.dsp = dsp;
        }
    }
    return info;
}

}  // namespace pad2link::protocol
