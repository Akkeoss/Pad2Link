#include "pad2link/usb_emu/canned.hpp"

#include "pad2link/protocol/command.hpp"
#include "pad2link/protocol/ids.hpp"
#include "switch2_data.hpp"

namespace pad2link::usb_emu {

namespace proto = pad2link::protocol;

std::optional<std::vector<std::uint8_t>> canned_response(proto::ByteSpan command) {
    if (command.size() < proto::kCommandHeaderSize) {
        return std::nullopt;
    }
    const std::uint8_t id = command[0];
    const std::uint8_t sub = command[3];
    const std::uint32_t address =
        id == proto::cmd::kFlash && sub == proto::sub::kFlashReadBlock && command.size() >= 16
            ? proto::read_u32le(command, 12)
            : 0;
    for (std::size_t i = 0; i < data::kCannedResponseCount; ++i) {
        const auto& canned = data::kCannedResponses[i];
        if (canned.command == id && canned.subcommand == sub && canned.flash_address == address) {
            std::vector<std::uint8_t> response(canned.response.begin(), canned.response.end());
            response[2] = command[2];  // echo the transport byte
            return response;
        }
    }
    return std::nullopt;
}

std::vector<std::uint8_t> generic_ack(proto::ByteSpan command) {
    const std::uint8_t id = command.size() > 0 ? command[0] : 0;
    const std::uint8_t transport = command.size() > 2 ? command[2] : 0;
    const std::uint8_t sub = command.size() > 3 ? command[3] : 0;
    return {id, 0x01, transport, sub, 0x00, 0xF8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
}

}  // namespace pad2link::usb_emu
