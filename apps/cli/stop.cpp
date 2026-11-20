#include "stop.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <atomic>
#include <csignal>
#include <thread>

namespace pad2link::cli {

namespace {

std::atomic<bool> g_stop{false};

extern "C" void on_interrupt(int) { g_stop = true; }

// One byte from stdin without the C runtime: a thread blocked in getchar() holds the stdin
// lock and the runtime's exit would wait for it forever.
bool read_byte(char& c) {
#ifdef _WIN32
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD read = 0;
    return input != nullptr && input != INVALID_HANDLE_VALUE && ReadFile(input, &c, 1, &read, nullptr) && read == 1;
#else
    return ::read(STDIN_FILENO, &c, 1) == 1;
#endif
}

}  // namespace

void install_stop_requests() {
    std::signal(SIGINT, on_interrupt);
    std::thread([] {
        char c = 0;
        while (read_byte(c)) {
            if (c == '\n' || c == '\r' || c == 'q') {
                g_stop = true;
                return;
            }
        }
    }).detach();
}

bool stop_requested() { return g_stop.load(); }

}  // namespace pad2link::cli
