// Data cloned from the real controller (see switch2_data.cpp, generated).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "pad2link/protocol/bytes.hpp"

namespace pad2link::usb_emu::data {

struct CannedResponse {
    std::uint8_t command;
    std::uint8_t subcommand;
    std::uint32_t flash_address;  // for 02/01 flash reads, 0 otherwise
    protocol::ByteSpan response;
};

// USB audio class 1 feature unit (master channel): volume in 1/256 dB, mute 0/1.
struct AudioFeatureUnit {
    std::uint8_t unit;
    std::int16_t volume_cur;
    std::int16_t volume_min;
    std::int16_t volume_max;
    std::int16_t volume_res;
    std::uint8_t mute;
};

extern const std::array<std::uint8_t, 18> kDeviceDescriptor;
extern const std::array<std::uint8_t, 268> kConfigDescriptor;
extern const std::array<std::uint8_t, 97> kHidReportDescriptor;
extern const std::array<std::uint8_t, 64> kMsOsCompatId;
extern const std::array<std::uint8_t, 64> kTemplateReport09;
extern const std::array<std::uint8_t, 64> kTemplateReport05;
extern const CannedResponse kCannedResponses[];
extern const std::size_t kCannedResponseCount;
extern const AudioFeatureUnit kAudioFeatureUnits[];
extern const std::size_t kAudioFeatureUnitCount;

}  // namespace pad2link::usb_emu::data
