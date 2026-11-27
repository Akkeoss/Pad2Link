#pragma once

namespace pad2link::cli {

// Windows only. pad2link-cli daemon status|settings|set NAME 0|1: asks the running daemon over
// its pipe, as the UI will.
int cmd_daemon(int argc, char** argv);

}  // namespace pad2link::cli
