// pad2link-cli virtual --fake: exports the virtual Switch 2 Pro Controller on 127.0.0.1 with a
// fake source behind it (step 5: test the USB side without Bluetooth). Attach it with
// usbip-win2 on Windows, or with the Linux usbip client in WSL.
#include "virtual.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

#include "pad2link/usb_emu/fake_source.hpp"
#include "pad2link/usb_emu/server.hpp"
#include "pad2link/usb_emu/switch2_device.hpp"
#include "stop.hpp"

namespace pad2link::cli {

int cmd_virtual(int argc, char** argv) {
    bool fake = false;
    unsigned long port = usb_emu::UsbipServer::kDefaultPort;
    double seconds = 0;  // 0 = until Enter
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--fake") {
            fake = true;
        } else if (arg == "--port" && i + 1 < argc) {
            port = std::strtoul(argv[++i], nullptr, 10);
        } else if (arg == "--seconds" && i + 1 < argc) {
            seconds = std::atof(argv[++i]);
        } else {
            fake = false;
            break;
        }
    }
    if (!fake || port == 0 || port > 65535) {
        std::fprintf(stderr, "Usage: pad2link-cli virtual --fake [--port N] [--seconds N]\n"
                             "       (the Bluetooth source comes with step 6 of docs/PLAN.md)\n");
        return 2;
    }

    usb_emu::Switch2Device device;
    usb_emu::FakeSource source(device);
    usb_emu::UsbipServer server(device, static_cast<std::uint16_t>(port));
    std::mutex print_mutex;
    const auto started = std::chrono::steady_clock::now();
    const auto elapsed = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count(); };
    server.on_log([&](const std::string& message) {
        std::lock_guard lock(print_mutex);
        std::printf("%8.3f s  %s\n", elapsed(), message.c_str());
        std::fflush(stdout);
    });
    std::string error;
    if (!server.start(error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    source.start();
    const auto& e = device.exported();
    std::printf("Virtual      %04X:%04X exported on 127.0.0.1:%lu, bus id %s (fake source)\n", e.vendor_id,
                e.product_id, port, e.bus_id.c_str());
#ifdef _WIN32
    std::printf("Attach       usbip.exe --tcp-port %lu attach -r 127.0.0.1 -b %s --once --receive-mode low-latency\n",
                port, e.bus_id.c_str());
#else
    std::printf("Attach       sudo usbip --tcp-port %lu attach -r 127.0.0.1 -b %s\n", port, e.bus_id.c_str());
#endif
    std::printf("Stop         Enter%s\n", seconds > 0 ? " (or end of the duration)" : "");
    std::fflush(stdout);

    install_stop_requests();
    auto next_status = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!stop_requested() && (seconds == 0 || elapsed() < seconds)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (std::chrono::steady_clock::now() >= next_status && server.client_attached()) {
            const auto s = server.stats();
            std::lock_guard lock(print_mutex);
            std::printf("%8.3f s  control %zu, IN %zu, OUT %zu, unlinked %zu | commands %zu (unknown %zu), "
                        "report 0x%02X, rumble %zu\n",
                        elapsed(), s.control, s.in_completed, s.out, s.unlinked, source.commands(),
                        source.unknown_commands(), source.report_id(), source.rumble_reports());
            std::fflush(stdout);
            next_status = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        }
    }
    source.stop();
    server.stop();
    return 0;
}

}  // namespace pad2link::cli
