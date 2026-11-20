// Stop requests for interactive CLI commands: Ctrl+C and Enter.
#pragma once

namespace pad2link::cli {

// Ctrl+C (handled in a Windows console or a Linux terminal) and Enter (or 'q' + Enter)
// everywhere. Launched from WSL, Ctrl+C terminates a Windows program without running its
// handler, hence Enter. EOF on stdin is ignored, so a redirected stdin stops nothing.
void install_stop_requests();
[[nodiscard]] bool stop_requested();

}  // namespace pad2link::cli
