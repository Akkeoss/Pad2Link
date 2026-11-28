// pad2link-cli: developer tool. Portable subcommands (decode, rumble, check-command) work
// on any OS; transport subcommands (dump --usb, later --ble) exist on Windows only.
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "pad2link/protocol/calibration.hpp"
#include "pad2link/protocol/ids.hpp"
#include "pad2link/protocol/report.hpp"
#include "pad2link/protocol/rumble.hpp"
#include "pad2link/protocol/safety.hpp"
#include "pad2link/version.hpp"
#include "virtual.hpp"

#include "cli_util.hpp"

#ifdef _WIN32
#include <windows.h>

#include "bridge.hpp"
#include "daemon_client.hpp"
#include "dump.hpp"
#include "hci.hpp"
#include "headset.hpp"
#include "record.hpp"
#include "send.hpp"
#include "session.hpp"
#endif

namespace proto = pad2link::protocol;

namespace {

int usage() {
    std::printf(
        "Usage:\n"
        "  pad2link-cli version\n"
        "  pad2link-cli decode <usb|ble09|ble05|ble-headset> <hex bytes...>\n"
        "  pad2link-cli rumble <high_freq> <high_amp> <low_freq> <low_amp>\n"
        "  pad2link-cli check-command <hex bytes...>\n"
        "  pad2link-cli virtual --fake [--port N] [--seconds N]\n"
#ifdef _WIN32
        "  pad2link-cli dump --usb [--seconds N] [--player 1-8] [--imu] [--rumble] [--no-init] [--hold]\n"
        "                          [--show-serial]\n"
        "  pad2link-cli dump --ble [--scan N] [--seconds N] [--report 05|09] [--player 1-8] [--rumble]\n"
        "  pad2link-cli pair --ble [--scan N] [--dry-run]\n"
        "  pad2link-cli links --ble\n"
        "  pad2link-cli hci --probe|--sizes   (read-only, elevated prompt)\n"
        "  pad2link-cli scan --ble [--seconds N]\n"
        "  pad2link-cli gatt --ble [--scan N]\n"
        "  pad2link-cli mic --ble [--seconds N] [--out FILE] [--rate 85|none|XXXX] [--align-others] [--no-low-latency]\n"
        "                          [--init full|leds|none] [--with-05] [--rediscover MS] [--scan N]\n"
        "  pad2link-cli report-scan --ble [--char b379|b380] [--max OFFSET] [--scan N]\n"
        "  pad2link-cli flash-read --usb|--ble --start ADDR --length N --out FILE   (read-only, private ranges refused)\n"
        "  pad2link-cli headset --ble [--seconds N] [--low-latency] [--feedback] [--scan N]   (Windows audio -> controller headset)\n"
        "  pad2link-cli record [--device NAME] [--seconds N] [--out FILE.wav]   (microphone diagnostics)\n"
        "  pad2link-cli send --usb CMD SUB [PAYLOAD]   (audio commands 17/18 over USB, diagnostics)\n"
        "  pad2link-cli session --ble [--dir DIR] [--scan N]   (runs probe plans dropped into DIR/inbox)\n"
        "  pad2link-cli headset-probe --ble --plan FILE [--out FILE] [--audio-setup] [--watch 7fde|d3bd] [--from N] [--scan N]\n"
        "  pad2link-cli notify --ble <characteristic uuid> [--seconds N] [--rate 85|none|XXXX] [--scan N]\n"
        "  pad2link-cli info --usb|--ble [--show-serial] [--raw-pairing] [--scan N] [--any-host]\n"
        "  pad2link-cli bridge --ble [--scan N] [--seconds N] [--report 05|09] [--align-others] [--raw-y] [--trace] [--no-attach]\n"
        "  pad2link-cli watch --usb [--seconds N]\n"
        "  pad2link-cli daemon status|settings|set NAME 0|1|watch   (the running daemon, over its pipe)\n"
#endif
        "\n"
        "Hex bytes may be separated by spaces, ':' or nothing (\"0c 91 01\" or \"0c9101\").\n");
    return 2;
}

std::optional<std::vector<std::uint8_t>> parse_hex(int argc, char** argv, int first) {
    std::string digits;
    for (int i = first; i < argc; ++i) {
        for (const char* p = argv[i]; *p != '\0'; ++p) {
            if (std::isspace(static_cast<unsigned char>(*p)) != 0 || *p == ':' || *p == ',') {
                continue;
            }
            if (pad2link::cli::hex_value(*p) < 0) {
                return std::nullopt;
            }
            digits.push_back(*p);
        }
    }
    if (digits.empty() || digits.size() % 2 != 0) {
        return std::nullopt;
    }
    std::vector<std::uint8_t> out;
    out.reserve(digits.size() / 2);
    for (std::size_t i = 0; i < digits.size(); i += 2) {
        out.push_back(static_cast<std::uint8_t>(pad2link::cli::hex_value(digits[i]) * 16 + pad2link::cli::hex_value(digits[i + 1])));
    }
    return out;
}

void print_state(const proto::InputState& s) {
    std::printf("report      0x%02X\n", s.report_id);
    std::printf("counter     %u\n", s.counter);
    std::printf("buttons     0x%06X :", s.buttons);
    for (std::uint32_t bit = 1; bit <= proto::button::kC; bit <<= 1) {
        if (s.pressed(bit)) {
            std::printf(" %s", proto::button_name(bit));
        }
    }
    std::printf("\n");
    const proto::AxisCalibration none{};
    std::printf("left stick  raw (%4u, %4u)  ~ (%+.2f, %+.2f)\n", s.left.x, s.left.y,
                static_cast<double>(proto::apply_axis_calibration(none, s.left.x)),
                static_cast<double>(proto::apply_axis_calibration(none, s.left.y)));
    std::printf("right stick raw (%4u, %4u)  ~ (%+.2f, %+.2f)\n", s.right.x, s.right.y,
                static_cast<double>(proto::apply_axis_calibration(none, s.right.x)),
                static_cast<double>(proto::apply_axis_calibration(none, s.right.y)));
    if (s.power) {
        std::printf("battery     %u/9%s%s\n", s.power->battery_level, s.power->charging ? " charging" : "",
                    s.power->external_power ? " external-power" : "");
    }
    if (s.battery_mv) {
        std::printf("battery     %u mV\n", *s.battery_mv);
    }
    std::printf("headset     0x%02X%s\n", s.headset_state,
                proto::headset_has_microphone(s.headset_state) ? " (with microphone)"
                : proto::headset_connected(s.headset_state)    ? " (headphones)"
                                                               : " (none)");
    if (s.report_id == proto::report_id::kPro) {
        std::printf("motion fmt  %u\n", s.motion_format);
    }
    if (s.imu) {
        std::printf("imu         t=%u us accel=(%d, %d, %d) gyro=(%d, %d, %d)\n", s.imu->timestamp_us, s.imu->accel[0],
                    s.imu->accel[1], s.imu->accel[2], s.imu->gyro[0], s.imu->gyro[1], s.imu->gyro[2]);
    }
}

int cmd_decode(int argc, char** argv) {
    if (argc < 4) {
        return usage();
    }
    const std::string_view kind = argv[2];
    const auto data = parse_hex(argc, argv, 3);
    if (!data) {
        std::fprintf(stderr, "error: invalid hex input\n");
        return 1;
    }
    std::optional<proto::InputState> state;
    if (kind == "usb") {
        state = proto::parse_usb_report(*data);
    } else if (kind == "ble09") {
        state = proto::parse_pro_report(*data, proto::Framing::WithoutReportId);
    } else if (kind == "ble05") {
        state = proto::parse_unified_report(*data, proto::Framing::WithoutReportId);
    } else if (kind == "ble-headset") {
        const auto headset = proto::parse_pro_headset_report(*data);
        if (headset) {
            state = headset->state;
            std::printf("audio chunk %u bytes\n", headset->audio_length);
        }
    } else {
        return usage();
    }
    if (!state) {
        std::fprintf(stderr, "error: could not parse a %s report from %zu bytes\n", argv[2], data->size());
        return 1;
    }
    print_state(*state);
    return 0;
}

int cmd_rumble(int argc, char** argv) {
    if (argc != 6) {
        return usage();
    }
    proto::HdRumble r;
    r.high_freq = static_cast<std::uint16_t>(std::strtoul(argv[2], nullptr, 0));
    r.high_amp = static_cast<std::uint16_t>(std::strtoul(argv[3], nullptr, 0));
    r.low_freq = static_cast<std::uint16_t>(std::strtoul(argv[4], nullptr, 0));
    r.low_amp = static_cast<std::uint16_t>(std::strtoul(argv[5], nullptr, 0));
    for (const auto b : proto::encode_hd_rumble(r)) {
        std::printf("%02x ", b);
    }
    std::printf("\n");
    return 0;
}

int cmd_check_command(int argc, char** argv) {
    const auto data = parse_hex(argc, argv, 2);
    if (!data) {
        std::fprintf(stderr, "error: invalid hex input\n");
        return 1;
    }
    const auto decision = proto::check_host_command(*data);
    std::printf("%s: %s\n", decision.allowed() ? "ALLOW" : "BLOCK", decision.reason);
    return decision.allowed() ? 0 : 3;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);  // messages are UTF-8 (system error texts are localised)
#endif
    if (argc < 2) {
        return usage();
    }
    const std::string_view command = argv[1];
    if (command == "version" || command == "--version") {
        std::printf("%s %s (%s)\n", pad2link::kProductName, pad2link::kVersion, proto::kControllerDisplayName);
        return 0;
    }
    if (command == "decode") {
        return cmd_decode(argc, argv);
    }
    if (command == "rumble") {
        return cmd_rumble(argc, argv);
    }
    if (command == "check-command") {
        return cmd_check_command(argc, argv);
    }
    if (command == "virtual") {
        return pad2link::cli::cmd_virtual(argc, argv);
    }
#ifdef _WIN32
    if (command == "dump" && argc >= 3 && std::string_view(argv[2]) == "--usb") {
        return pad2link::cli::cmd_dump_usb(argc, argv);
    }
    if (command == "dump" && argc >= 3 && std::string_view(argv[2]) == "--ble") {
        return pad2link::cli::cmd_dump_ble(argc, argv);
    }
    if (command == "bridge" && argc >= 3 && std::string_view(argv[2]) == "--ble") {
        return pad2link::cli::cmd_bridge_ble(argc, argv);
    }
    if (command == "info") {
        return pad2link::cli::cmd_info(argc, argv);
    }
    if (command == "scan" && argc >= 3 && std::string_view(argv[2]) == "--ble") {
        return pad2link::cli::cmd_scan_ble(argc, argv);
    }
    if (command == "report-scan" && argc >= 3 && std::string_view(argv[2]) == "--ble") {
        return pad2link::cli::cmd_report_scan(argc, argv);
    }
    if (command == "flash-read") {
        return pad2link::cli::cmd_flash_read(argc, argv);
    }
    if (command == "headset" && argc >= 3 && std::string_view(argv[2]) == "--ble") {
        return pad2link::cli::cmd_headset_ble(argc, argv);
    }
    if (command == "daemon") {
        return pad2link::cli::cmd_daemon(argc, argv);
    }
    if (command == "send") {
        return pad2link::cli::cmd_send_usb(argc, argv);
    }
    if (command == "record") {
        return pad2link::cli::cmd_record(argc, argv);
    }
    if (command == "session" && argc >= 3 && std::string_view(argv[2]) == "--ble") {
        return pad2link::cli::cmd_session(argc, argv);
    }
    if (command == "headset-probe" && argc >= 3 && std::string_view(argv[2]) == "--ble") {
        return pad2link::cli::cmd_headset_probe(argc, argv);
    }
    if (command == "notify" && argc >= 3 && std::string_view(argv[2]) == "--ble") {
        return pad2link::cli::cmd_notify_ble(argc, argv);
    }
    if (command == "mic" && argc >= 3 && std::string_view(argv[2]) == "--ble") {
        return pad2link::cli::cmd_mic_ble(argc, argv);
    }
    if (command == "gatt" && argc >= 3 && std::string_view(argv[2]) == "--ble") {
        return pad2link::cli::cmd_gatt_ble(argc, argv);
    }
    if (command == "hci") {
        return pad2link::cli::cmd_hci(argc, argv);
    }
    if (command == "links" && argc >= 3 && std::string_view(argv[2]) == "--ble") {
        return pad2link::cli::cmd_links_ble(argc, argv);
    }
    if (command == "pair" && argc >= 3 && std::string_view(argv[2]) == "--ble") {
        return pad2link::cli::cmd_pair_ble(argc, argv);
    }
    if (command == "watch" && argc >= 3 && std::string_view(argv[2]) == "--usb") {
        return pad2link::cli::cmd_watch_usb(argc, argv);
    }
#endif
    return usage();
}
