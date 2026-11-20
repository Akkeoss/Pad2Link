#include "pad2link/protocol/safety.hpp"

#include "pad2link/protocol/command.hpp"
#include "pad2link/protocol/ids.hpp"

namespace pad2link::protocol {

SafetyDecision check_host_command(ByteSpan command) noexcept {
    const auto header = parse_header(command);
    if (!header) {
        return {CommandVerdict::Block, "malformed: shorter than a command header"};
    }
    if (header->direction != kDirHostToDevice) {
        return {CommandVerdict::Block, "malformed: not a host-to-device command"};
    }
    if (command.size() < kCommandHeaderSize + header->length_or_ack) {
        return {CommandVerdict::Block, "malformed: payload shorter than declared length"};
    }

    switch (header->command) {
        case cmd::kFirmwareUpdate:
            return {CommandVerdict::Block, "firmware update can brick the controller"};
        case cmd::kPairing:
            return {CommandVerdict::Block, "Bluetooth pairing is managed by Pad2Link only"};
        case cmd::kFlash:
            switch (header->subcommand) {
                case sub::kFlashWriteBlock:
                case sub::kFlashEraseSector:
                case sub::kFlashWriteMemory:
                    return {CommandVerdict::Block, "flash write/erase is not allowed"};
                default:
                    break;
            }
            break;
        case cmd::kInit:
            switch (header->subcommand) {
                case sub::kInitSetPairingInfo:
                case sub::kInitClearPairingInfo:
                case sub::kInitStorePairingInfo:
                    return {CommandVerdict::Block, "pairing data changes are not allowed"};
                default:
                    break;
            }
            break;
        default:
            break;
    }
    return {CommandVerdict::Allow, "ok"};
}

}  // namespace pad2link::protocol
