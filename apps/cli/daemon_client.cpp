// pad2link-cli daemon status|settings|set NAME 0|1: the running daemon's status and settings,
// over its pipe (src/ipc), the way the UI reads and changes them.
#include "daemon_client.hpp"

#include <cstdio>
#include <string>
#include <string_view>

#include "pad2link/ipc/pipe_win.hpp"

namespace pad2link::cli {

int cmd_daemon(int argc, char** argv) {
    const auto usage = [] {
        std::fprintf(stderr, "Usage: pad2link-cli daemon status\n"
                             "       pad2link-cli daemon settings\n"
                             "       pad2link-cli daemon set auto_audio_switch|keep_headset_ready|start_with_windows 0|1\n");
        return 2;
    };
    if (argc < 3) {
        return usage();
    }
    const std::string_view what = argv[2];
    ipc::Message request;
    if ((what == "status" || what == "settings") && argc == 3) {
        request = {{"command", std::string(what)}};
    } else if (what == "set" && argc == 5) {
        request = {{"command", "set"}, {"name", argv[3]}, {"value", argv[4]}};
    } else {
        return usage();
    }
    std::string error;
    const auto reply = ipc::request(request, error);
    if (!reply) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    if (ipc::get(*reply, "ok") != "1") {
        std::fprintf(stderr, "error: %s\n", ipc::get(*reply, "error").value_or("refused").c_str());
        return 1;
    }
    for (const auto& [key, value] : *reply) {
        if (key != "ok") {
            std::printf("%-24s %s\n", key.c_str(), value.c_str());
        }
    }
    return 0;
}

}  // namespace pad2link::cli
