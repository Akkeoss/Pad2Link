// pad2link-cli send --usb CMD SUB [PAYLOAD]: sends one audio command (families 0x17 and 0x18
// only, after the safety check) to the controller plugged over USB and prints its answer.
// pad2link-cli send --usb --init-step N: sends step N (0-10) of the USB start-up (SDL's
// sequence, transport::initialize_usb) alone. Diagnostics of the controller's audio routing
// between USB and Bluetooth: which start-up step gives the audio back to USB.
#include "send.hpp"

#include <windows.h>
#include <objbase.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "cli_util.hpp"
#include "pad2link/protocol/command.hpp"
#include "pad2link/protocol/commands.hpp"
#include "pad2link/audio_win/default_devices.hpp"
#include "pad2link/protocol/safety.hpp"
#include "pad2link/usb_win/usb_transport.hpp"

namespace pad2link::cli {

namespace proto = pad2link::protocol;

namespace {

// The USB start-up in the order of transport::initialize_usb, player 1's LEDs last.
std::vector<proto::CommandBuffer> start_up_steps() {
    std::vector<proto::CommandBuffer> steps;
    for (const auto& command : proto::make_usb_init_sequence()) {
        steps.push_back(command);
    }
    steps.push_back(proto::make_select_input_report(proto::Transport::Usb, proto::report_id::kPro));
    steps.push_back(proto::make_usb_start_hid_output());
    steps.push_back(proto::make_player_leds(proto::Transport::Usb, proto::kPlayerLedPatterns[0]));
    return steps;
}

}  // namespace

int cmd_send_usb(int argc, char** argv) {
    const auto usage = [] {
        std::fprintf(stderr, "Usage: pad2link-cli send --usb CMD SUB [PAYLOAD hex]   (audio commands 17 and 18 only)\n"
                             "       pad2link-cli send --usb --init-step N          (step N, 0-10, of the USB start-up)\n"
                             "       pad2link-cli send --reopen-output              (Windows reopens its stream to the default output)\n");
        return 2;
    };
    if (argc >= 3 && std::string_view(argv[2]) == "--reopen-output") {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool ok = audio_win::reopen_default_output();
        std::printf("Output       %s\n", ok ? "reopened (another output for 300 ms, then the default again)" : "not reopened");
        return ok ? 0 : 1;
    }
    if (argc >= 5 && std::string_view(argv[2]) == "--usb" && std::string_view(argv[3]) == "--init-step") {
        const auto steps = start_up_steps();
        const auto n = static_cast<std::size_t>(std::strtoul(argv[4], nullptr, 10));
        if (n >= steps.size()) {
            return usage();
        }
        const auto controllers = usb_win::enumerate_controllers();
        std::string error;
        auto usb = controllers.empty() ? nullptr : usb_win::open_usb_transport(controllers.front(), error);
        if (!usb || !usb->acquire_commands()) {
            std::fprintf(stderr, "error: %s\n", usb ? usb->last_error().c_str() : "no controller over USB");
            return 1;
        }
        const auto& step = steps[n];
        std::printf("Step %zu      %02X/%02X", n, step.bytes[0], step.bytes[3]);
        const auto answer = usb->command(step.view(), 1000);
        std::printf(" -> %s\n", answer ? "answered" : "no answer");
        usb->release_commands();
        return 0;
    }
    if (argc < 5 || std::string_view(argv[2]) != "--usb") {
        return usage();
    }
    const auto command = static_cast<unsigned>(std::strtoul(argv[3], nullptr, 16));
    const auto sub = static_cast<unsigned>(std::strtoul(argv[4], nullptr, 16));
    std::vector<std::uint8_t> payload;
    if (argc > 5) {
        const std::string_view hex = argv[5];
        for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
            const int hi = hex_value(hex[i]), lo = hex_value(hex[i + 1]);
            if (hi < 0 || lo < 0) {
                std::fprintf(stderr, "error: bad payload\n");
                return 2;
            }
            payload.push_back(static_cast<std::uint8_t>(hi * 16 + lo));
        }
    }
    if ((command != 0x17 && command != 0x18) || sub > 0xFF) {
        std::fprintf(stderr, "error: only the audio commands 17 and 18 are allowed here\n");
        return 2;
    }
    const auto request = proto::make_command(static_cast<std::uint8_t>(command), static_cast<std::uint8_t>(sub),
                                             proto::Transport::Usb, proto::ByteSpan(payload.data(), payload.size()));
    if (!request.ok() || !proto::check_host_command(request.view()).allowed()) {
        std::fprintf(stderr, "error: command refused by the safety check\n");
        return 2;
    }
    const auto controllers = usb_win::enumerate_controllers();
    if (controllers.empty()) {
        std::fprintf(stderr, "No Switch 2 Pro Controller found over USB (057E:2069).\n");
        return 1;
    }
    std::string error;
    auto usb = usb_win::open_usb_transport(controllers.front(), error);
    if (!usb || !usb->acquire_commands()) {
        std::fprintf(stderr, "error: %s\n", usb ? usb->last_error().c_str() : error.c_str());
        return 1;
    }
    std::printf("Sent         %02X/%02X", command, sub);
    for (const auto b : payload) {
        std::printf(" %02x", b);
    }
    const auto answer = usb->command(request.view(), 1000);
    std::printf("\nAnswer      ");
    if (answer) {
        for (const auto b : *answer) {
            std::printf(" %02x", b);
        }
    } else {
        std::printf(" none (%s)", usb->last_error().c_str());
    }
    std::printf("\n");
    usb->release_commands();
    return 0;
}

}  // namespace pad2link::cli
