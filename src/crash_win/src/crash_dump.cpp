#include "pad2link/crash_win/crash_dump.hpp"

// clang-format off
#include <windows.h>
#include <dbghelp.h>
#include <shlobj.h>
// clang-format on

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <exception>
#include <filesystem>
#include <string>
#include <vector>

namespace pad2link::crash_win {

namespace {

namespace fs = std::filesystem;

constexpr std::size_t kKept = 5;  // dumps kept per program

// Ready before any crash: the handler then only formats a name and writes the file.
wchar_t g_folder[MAX_PATH] = {};
wchar_t g_program[64] = {};

void write_dump(EXCEPTION_POINTERS* info) {
    static volatile LONG writing = 0;
    if (InterlockedExchange(&writing, 1) != 0 || g_folder[0] == L'\0') {
        return;  // one dump per crash, even when several threads fail at once
    }
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t path[MAX_PATH + 96] = {};
    std::swprintf(path, sizeof(path) / sizeof(path[0]), L"%ls\\%ls-%04u%02u%02u-%02u%02u%02u.dmp", g_folder,
                  g_program, now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    MINIDUMP_EXCEPTION_INFORMATION exception{};
    exception.ThreadId = GetCurrentThreadId();
    exception.ExceptionPointers = info;
    exception.ClientPointers = FALSE;
    const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithThreadInfo);
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, type, info != nullptr ? &exception : nullptr,
                      nullptr, nullptr);
    CloseHandle(file);
}

LONG WINAPI on_unhandled_exception(EXCEPTION_POINTERS* info) {
    write_dump(info);
    return EXCEPTION_CONTINUE_SEARCH;  // then Windows ends the program as before
}

void on_terminate() {
    write_dump(nullptr);
    std::abort();
}

// The older dumps of this program beyond kKept.
void prune(const fs::path& folder, const std::wstring& program) {
    std::error_code ec;
    std::vector<fs::path> dumps;
    for (const auto& entry : fs::directory_iterator(folder, ec)) {
        const std::wstring name = entry.path().filename().wstring();
        if (entry.path().extension() == L".dmp" && name.rfind(program + L"-", 0) == 0) {
            dumps.push_back(entry.path());
        }
    }
    if (dumps.size() <= kKept) {
        return;
    }
    std::sort(dumps.begin(), dumps.end());  // the names sort by date
    for (std::size_t i = 0; i + kKept < dumps.size(); ++i) {
        fs::remove(dumps[i], ec);
    }
}

}  // namespace

void install_crash_dumps(const wchar_t* program) {
    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
        return;
    }
    const fs::path folder = fs::path(local) / L"Pad2Link" / L"logs";
    CoTaskMemFree(local);
    std::error_code ec;
    fs::create_directories(folder, ec);
    const std::wstring text = folder.wstring();
    if (text.size() >= MAX_PATH || std::wcslen(program) >= 64) {
        return;
    }
    wcscpy_s(g_folder, text.c_str());
    wcscpy_s(g_program, program);
    prune(folder, program);
    SetUnhandledExceptionFilter(on_unhandled_exception);
    std::set_terminate(on_terminate);
}

}  // namespace pad2link::crash_win
