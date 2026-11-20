// pad2link-daemon: background process (tray icon) that owns the controller transports and
// the virtual USB device. Placeholder until step 8 of docs/PLAN.md.
#include <windows.h>

#include "pad2link/version.hpp"

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    // Single instance guard: the daemon must never run twice (it owns the transports).
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\Pad2Link.Daemon");
    if (mutex == nullptr || GetLastError() == ERROR_ALREADY_EXISTS) {
        return 0;
    }
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    return 0;
}
