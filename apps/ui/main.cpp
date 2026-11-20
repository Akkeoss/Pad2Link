// pad2link-ui: configuration and test interface (Dear ImGui). Placeholder until step 9 of
// docs/PLAN.md.
#include <windows.h>

#include "pad2link/protocol/ids.hpp"
#include "pad2link/version.hpp"

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    MessageBoxW(nullptr, L"Pad2Link - Nintendo Switch 2 Pro Controller\n\nInterface en construction.", L"Pad2Link",
                MB_OK | MB_ICONINFORMATION);
    return 0;
}
