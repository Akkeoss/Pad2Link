#include "installer.hpp"

// clang-format off
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <wrl/client.h>
// clang-format on

#include <array>
#include <cstdint>
#include <fstream>
#include <utility>
#include <vector>

#include "pad2link/version.hpp"
#include "payload.hpp"

namespace pad2link::setup {

namespace {

using Microsoft::WRL::ComPtr;

constexpr const wchar_t* kUninstallKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Pad2Link";
constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kBluetoothDevices = L"SYSTEM\\CurrentControlSet\\Services\\BTHPORT\\Parameters\\Devices";
constexpr std::array<const wchar_t*, 2> kProcesses = {L"pad2link-ui.exe", L"pad2link-daemon.exe"};

fs::path known_folder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path))) {
        out = path;
    }
    CoTaskMemFree(path);
    return out;
}

fs::path shortcut_path() { return known_folder(FOLDERID_Programs) / L"Pad2Link.lnk"; }

std::wstring quoted(const fs::path& path) { return L"\"" + path.wstring() + L"\""; }

// An embedded file, nullopt if the setup was built without it.
std::optional<std::pair<const void*, DWORD>> resource(int id) {
    HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));  // RT_RCDATA
    if (found == nullptr) {
        return std::nullopt;
    }
    HGLOBAL loaded = LoadResource(nullptr, found);
    const void* data = loaded != nullptr ? LockResource(loaded) : nullptr;
    if (data == nullptr) {
        return std::nullopt;
    }
    return std::pair{data, SizeofResource(nullptr, found)};
}

// Every language of an embedded file, as (id, language): EnumResourceLanguagesExW's callback.
BOOL CALLBACK collect_languages(HMODULE, LPCWSTR, LPCWSTR name, WORD language, LONG_PTR context) {
    reinterpret_cast<std::vector<std::pair<int, WORD>>*>(context)->emplace_back(
        static_cast<int>(reinterpret_cast<ULONG_PTR>(name)), language);
    return TRUE;
}

// The copy of the setup kept for the uninstallation, without the files it installs (Pad2Link's
// programs, usbip-win2's installer: about 45 MB) but with its icon and licence. Kept whole if
// Windows will not edit it: it then only takes more room.
void strip_payload(const fs::path& exe) {
    std::vector<std::pair<int, WORD>> entries;  // resource id, language
    for (const auto& file : kPayload) {
        if (file.id != kLicence) {
            EnumResourceLanguagesExW(nullptr, MAKEINTRESOURCEW(10), MAKEINTRESOURCEW(file.id), collect_languages,
                                     reinterpret_cast<LONG_PTR>(&entries), 0, 0);
        }
    }
    EnumResourceLanguagesExW(nullptr, MAKEINTRESOURCEW(10), MAKEINTRESOURCEW(kUsbipInstaller), collect_languages,
                             reinterpret_cast<LONG_PTR>(&entries), 0, 0);
    if (entries.empty()) {
        return;
    }
    HANDLE update = BeginUpdateResourceW(exe.c_str(), FALSE);
    if (update == nullptr) {
        return;
    }
    bool ok = true;
    for (const auto& [id, language] : entries) {
        ok = UpdateResourceW(update, MAKEINTRESOURCEW(10), MAKEINTRESOURCEW(id), language, nullptr, 0) && ok;
    }
    EndUpdateResourceW(update, ok ? FALSE : TRUE);  // TRUE: nothing written
}

bool write_file(const fs::path& path, const void* data, std::size_t size) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    return static_cast<bool>(out);
}

bool set_string(HKEY key, const wchar_t* name, const std::wstring& value) {
    return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                          static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

bool set_dword(HKEY key, const wchar_t* name, DWORD value) {
    return RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value)) == ERROR_SUCCESS;
}

std::wstring widen(const char* text) {
    std::wstring out;
    for (const char* p = text; *p != '\0'; ++p) {
        out += static_cast<wchar_t>(*p);  // ASCII
    }
    return out;
}

// Waits for a started process; its exit code, or nullopt if it did not start.
std::optional<DWORD> run_and_wait(const wchar_t* verb, const fs::path& file, const std::wstring& parameters) {
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    info.lpVerb = verb;
    const std::wstring path = file.wstring();
    info.lpFile = path.c_str();
    info.lpParameters = parameters.empty() ? nullptr : parameters.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info) || info.hProcess == nullptr) {
        return std::nullopt;
    }
    WaitForSingleObject(info.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(info.hProcess, &code);
    CloseHandle(info.hProcess);
    return code;
}

}  // namespace

fs::path install_dir() { return known_folder(FOLDERID_LocalAppData) / L"Programs" / L"Pad2Link"; }

std::optional<std::string> installed_version() {
    wchar_t value[64] = {};
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kUninstallKey, L"DisplayVersion", RRF_RT_REG_SZ, nullptr, value, &size) !=
        ERROR_SUCCESS) {
        return std::nullopt;
    }
    std::string out;
    for (const wchar_t* p = value; *p != L'\0'; ++p) {
        out += static_cast<char>(*p);
    }
    return out;
}

bool autostart_enabled(const fs::path& dir) {
    wchar_t value[MAX_PATH + 3] = {};
    DWORD size = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, L"Pad2Link", RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS &&
           _wcsicmp(value, quoted(dir / L"pad2link-daemon.exe").c_str()) == 0;
}

bool window_open() { return FindWindowW(L"Pad2Link.Window", nullptr) != nullptr; }

void stop_pad2link() {
    // The processes, then a close request to their windows (the daemon quits cleanly on it).
    std::vector<DWORD> ids;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
            for (const wchar_t* name : kProcesses) {
                if (_wcsicmp(entry.szExeFile, name) == 0) {
                    ids.push_back(entry.th32ProcessID);
                }
            }
        }
        CloseHandle(snapshot);
    }
    if (ids.empty()) {
        return;
    }
    EnumWindows(
        [](HWND window, LPARAM context) -> BOOL {
            DWORD process = 0;
            GetWindowThreadProcessId(window, &process);
            for (const DWORD id : *reinterpret_cast<std::vector<DWORD>*>(context)) {
                if (id == process) {
                    PostMessageW(window, WM_CLOSE, 0, 0);
                }
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ids));
    for (const DWORD id : ids) {
        if (HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, id)) {
            if (WaitForSingleObject(process, 15000) == WAIT_TIMEOUT) {
                TerminateProcess(process, 1);
                WaitForSingleObject(process, 3000);
            }
            CloseHandle(process);
        }
    }
}

bool extract_payload(const fs::path& dir, std::string& error) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    for (const auto& file : kPayload) {
        const auto data = resource(file.id);
        if (!data) {
            continue;  // built without it
        }
        if (!write_file(dir / file.name, data->first, data->second)) {
            error = "cannot write " + fs::path(file.name).string();
            return false;
        }
    }
    // This setup, for the uninstallation from Windows' installed apps.
    wchar_t self[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const fs::path copy = dir / L"pad2link-setup.exe";
    if (!fs::equivalent(self, copy, ec)) {
        fs::copy_file(self, copy, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            error = "cannot copy the setup: " + ec.message();
            return false;
        }
        strip_payload(copy);
    }
    return true;
}

bool create_shortcut(const fs::path& dir, std::string& error) {
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    const fs::path target = dir / L"pad2link-daemon.exe";
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) ||
        FAILED(link->SetPath(target.c_str())) || FAILED(link->SetWorkingDirectory(dir.c_str())) ||
        FAILED(link->SetDescription(L"Pad2Link")) || FAILED(link.As(&file)) ||
        FAILED(file->Save(shortcut_path().c_str(), TRUE))) {
        error = "cannot create the Start menu shortcut";
        return false;
    }
    return true;
}

bool register_uninstall(const fs::path& dir, std::string& error) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS) {
        error = "cannot register Pad2Link in the installed apps";
        return false;
    }
    std::uintmax_t bytes = 0;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        bytes += entry.is_regular_file(ec) ? entry.file_size(ec) : 0;
    }
    bool ok = set_string(key, L"DisplayName", L"Pad2Link") && set_string(key, L"DisplayVersion", widen(kVersion)) &&
              set_string(key, L"Publisher", L"Akkeoss") &&
              set_string(key, L"DisplayIcon", (dir / L"pad2link-daemon.exe").wstring()) &&
              set_string(key, L"UninstallString", quoted(dir / L"pad2link-setup.exe") + L" --uninstall") &&
              set_string(key, L"InstallLocation", dir.wstring()) && set_dword(key, L"NoModify", 1) &&
              set_dword(key, L"NoRepair", 1) && set_dword(key, L"EstimatedSize", static_cast<DWORD>(bytes / 1024));
    if (kRepositoryUrl[0] != '\0') {
        ok = set_string(key, L"URLInfoAbout", widen(kRepositoryUrl)) && ok;
    }
    RegCloseKey(key);
    if (!ok) {
        error = "cannot register Pad2Link in the installed apps";
    }
    return ok;
}

void set_autostart(const fs::path& dir, bool on) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
        return;
    }
    if (on) {
        set_string(key, L"Pad2Link", quoted(dir / L"pad2link-daemon.exe"));
    } else {
        RegDeleteValueW(key, L"Pad2Link");
    }
    RegCloseKey(key);
}

namespace {

bool start_program(const fs::path& dir, const wchar_t* name) {
    const fs::path program = dir / name;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    std::wstring command = quoted(program);
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &startup,
                        &process)) {
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

}  // namespace

bool launch_pad2link(const fs::path& dir, bool window) {
    if (!start_program(dir, L"pad2link-daemon.exe")) {
        return false;
    }
    if (window) {
        open_window(dir);
    }
    return true;
}

void open_window(const fs::path& dir) {
    // Once the daemon holds its single-instance mutex (it then answers the window soon after).
    for (int i = 0; i < 50; ++i) {
        if (HANDLE running = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\Pad2Link.Daemon")) {
            CloseHandle(running);
            break;
        }
        Sleep(100);
    }
    AllowSetForegroundWindow(ASFW_ANY);
    start_program(dir, L"pad2link-ui.exe");  // a second one only brings the open window to the front
}

fs::path usbip_dir() {
    wchar_t program_files[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"ProgramFiles", program_files, MAX_PATH) == 0) {
        return {};
    }
    return fs::path(program_files) / L"USBip";
}

bool usbip_installed() {
    std::error_code ec;
    return !usbip_dir().empty() && fs::exists(usbip_dir() / L"usbip.exe", ec);
}

bool usbip_installed_by_pad2link() {
    DWORD value = 0, size = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, kUninstallKey, L"Pad2LinkInstalledUsbip", RRF_RT_REG_DWORD, nullptr, &value,
                        &size) == ERROR_SUCCESS &&
           value == 1;
}

bool run_usbip_uninstaller(std::string& error) {
    const fs::path uninstaller = usbip_dir() / L"unins000.exe";  // its installer is Inno Setup's
    std::error_code ec;
    if (!fs::exists(uninstaller, ec)) {
        error = "usbip-win2's uninstaller not found";
        return false;
    }
    const auto code = run_and_wait(L"open", uninstaller, L"/SILENT /SUPPRESSMSGBOXES /NORESTART");
    if (!code) {
        error = GetLastError() == ERROR_CANCELLED ? "cancelled" : "usbip-win2's uninstaller did not start";
        return false;
    }
    // Inno Setup's uninstaller goes on from a copy of itself in %TEMP%: until its files are gone.
    for (int i = 0; i < 600 && usbip_installed(); ++i) {
        Sleep(100);
    }
    return !usbip_installed();
}

bool usbip_embedded() { return resource(kUsbipInstaller).has_value(); }

bool payload_embedded() { return resource(kPayload[0].id).has_value(); }

namespace {

// usbip.exe uses the Visual C++ runtime's DLLs: there, and recent enough for usbip-win2 0.9.8.1
// (built with Visual Studio 2026, runtime 14.50)?
bool vc_runtime_ready() {
    for (const DWORD view : {RRF_SUBKEY_WOW6464KEY, RRF_SUBKEY_WOW6432KEY}) {
        const auto value = [view](const wchar_t* name) {
            DWORD out = 0, size = sizeof(out);
            return RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\x64", name,
                                RRF_RT_REG_DWORD | view, nullptr, &out, &size) == ERROR_SUCCESS
                       ? out
                       : 0;
        };
        if (value(L"Installed") == 1 && (value(L"Major") > 14 || (value(L"Major") == 14 && value(L"Minor") >= 50))) {
            return true;
        }
    }
    return false;
}

}  // namespace

bool run_usbip_installer(std::string& error) {
    const auto data = resource(kUsbipInstaller);
    if (!data) {
        error = "usbip-win2 is not in this setup";
        return false;
    }
    wchar_t temp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, temp);
    const fs::path file = fs::path(temp) / (L"usbip-win2-setup-" + std::to_wstring(GetCurrentProcessId()) + L".exe");
    if (!write_file(file, data->first, data->second)) {
        error = "cannot write usbip-win2's installer";
        return false;
    }
    // Silent, only Windows' elevation prompt and its progress; the least Pad2Link needs: usbip.exe
    // and the drivers (its fixed components, not its window, SDK or debug files), no Start menu
    // folder, the Visual C++ runtime only when missing or too old, no restart (asked at the end).
    std::wstring parameters = L"/SILENT /SUPPRESSMSGBOXES /NORESTART /SP- /NOICONS /COMPONENTS=\"main,client\" ";
    parameters += vc_runtime_ready() ? L"/MERGETASKS=\"!vcredist\"" : L"/MERGETASKS=\"vcredist\"";
    const auto code = run_and_wait(L"open", file, parameters);
    std::error_code ec;
    fs::remove(file, ec);
    if (!code) {
        error = GetLastError() == ERROR_CANCELLED ? "cancelled" : "usbip-win2's installer did not start";
        return false;
    }
    if (*code != 0) {
        error = "usbip-win2's installer ended with code " + std::to_string(*code);
        return false;
    }
    if (!usbip_installed()) {
        return false;
    }
    HKEY key = nullptr;  // for the uninstallation: offered with Pad2Link's
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
        set_dword(key, L"Pad2LinkInstalledUsbip", 1);
        RegCloseKey(key);
    }
    return true;
}

bool fast_links_written() {
    HKEY devices = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kBluetoothDevices, 0, KEY_READ | KEY_WOW64_64KEY, &devices) != ERROR_SUCCESS) {
        return false;
    }
    bool found = false;
    wchar_t name[64];
    for (DWORD i = 0; !found; ++i) {
        DWORD length = 64;
        if (RegEnumKeyExW(devices, i, name, &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
            break;
        }
        DWORD mark = 0, size = sizeof(mark);
        found = RegGetValueW(devices, name, L"Pad2LinkFastLink", RRF_RT_REG_DWORD, nullptr, &mark, &size) == ERROR_SUCCESS;
    }
    RegCloseKey(devices);
    return found;
}

bool remove_fast_links(const fs::path& dir, bool& restart_needed, std::string& error) {
    restart_needed = false;
    const auto code = run_and_wait(L"runas", dir / L"pad2link-fastlink.exe", L"remove-all");
    if (!code) {
        error = GetLastError() == ERROR_CANCELLED ? "cancelled" : "pad2link-fastlink did not start";
        return false;
    }
    if (*code != 0 && *code != 3) {
        error = "pad2link-fastlink ended with code " + std::to_string(*code);
        return false;
    }
    restart_needed = *code == 3;  // Windows keeps a pairing until it restarts
    return true;
}

void remove_shortcut() {
    std::error_code ec;
    fs::remove(shortcut_path(), ec);
}

void unregister_uninstall() { RegDeleteTreeW(HKEY_CURRENT_USER, kUninstallKey); }

void remove_files(const fs::path& dir) {
    std::error_code ec;
    for (const auto& file : kPayload) {
        fs::remove(dir / file.name, ec);
    }
    fs::remove(dir / L"pad2link-setup.exe", ec);
    fs::remove(dir, ec);  // only if empty: nothing of the user's is deleted
}

void remove_user_data() {
    std::error_code ec;
    fs::remove_all(known_folder(FOLDERID_RoamingAppData) / L"Pad2Link", ec);
    fs::remove_all(known_folder(FOLDERID_LocalAppData) / L"Pad2Link", ec);
}

std::string licence_text() {
    const auto data = resource(kLicence);
    return data ? std::string(static_cast<const char*>(data->first), data->second) : std::string();
}

}  // namespace pad2link::setup
