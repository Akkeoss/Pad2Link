// pad2link-fastlink apply|remove REQUEST: the fast link's administrator step. REQUEST is the file
// the daemon leaves in the user's own folder (session_win::encode_fast_link): it is read, then
// deleted at once (it holds the controller's key), and the outcome is written to REQUEST.result
// for the daemon's log. pad2link-fastlink remove-all (the uninstaller): every fast link Pad2Link
// wrote. Exit code 0 when done, 3 when done but Windows keeps a pairing until it restarts, 1 on
// failure, 2 for a wrong request.
#include <windows.h>
#include <shellapi.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "pad2link/session_win/fast_link.hpp"

namespace {

namespace fs = std::filesystem;
namespace sw = pad2link::session_win;

int finish(const fs::path& request, int code, const std::string& text) {
    std::ofstream(fs::path(request).concat(L".result"), std::ios::binary | std::ios::trunc) << text << "\n";
    return code;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv != nullptr && argc == 2 && std::wstring(argv[1]) == L"remove-all") {
        LocalFree(argv);
        std::string error;
        bool restart = false;
        return sw::remove_all_fast_links(error, restart) < 0 ? 1 : restart ? 3 : 0;
    }
    if (argv == nullptr || argc != 3) {
        return 2;
    }
    const std::wstring action = argv[1];
    const fs::path request = argv[2];
    LocalFree(argv);
    std::string text;
    {
        std::ifstream in(request, std::ios::binary);
        std::stringstream content;
        content << in.rdbuf();
        text = content.str();
    }
    std::error_code ignored;
    fs::remove(request, ignored);  // the key does not stay on disk
    const auto link = sw::decode_fast_link(text);
    if (!link || (action != L"apply" && action != L"remove")) {
        return finish(request, 2, "error: wrong request");
    }
    std::string error;
    if (action == L"apply") {
        return sw::write_fast_link(*link, error) ? finish(request, 0, "written") : finish(request, 1, "error: " + error);
    }
    switch (sw::remove_fast_link(link->adapter, link->device, error)) {
        case sw::Removal::Removed:
            return finish(request, 0, "removed");
        case sw::Removal::RestartNeeded:
            return finish(request, 3, "removed, restart");
        case sw::Removal::Failed:
            break;
    }
    return finish(request, 1, "error: " + error);
}
