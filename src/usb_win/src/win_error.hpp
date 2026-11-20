// Formatting of Win32 error codes for last_error() and CLI messages.
#pragma once

#include <windows.h>

#include <cstdio>
#include <string>

namespace pad2link::usb_win {

// UTF-16 to UTF-8 (all strings handed out by Pad2Link are UTF-8).
inline std::string to_utf8(const wchar_t* text, int length) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(size > 0 ? size : 0), '\0');
    if (size > 0) {
        WideCharToMultiByte(CP_UTF8, 0, text, length, out.data(), size, nullptr, nullptr);
    }
    return out;
}

// "<what>: <system message> (error <code>)". The system message is in the Windows language,
// converted to UTF-8.
inline std::string win_error(const char* what, DWORD code) {
    wchar_t* text = nullptr;
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    DWORD length = FormatMessageW(flags, nullptr, code, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    while (length != 0 && text != nullptr &&
           (text[length - 1] == L'\n' || text[length - 1] == L'\r' || text[length - 1] == L' ')) {
        --length;
    }
    std::string message = what;
    message += ": ";
    if (length != 0 && text != nullptr) {
        message += to_utf8(text, static_cast<int>(length));
    }
    LocalFree(text);
    char suffix[32];
    std::snprintf(suffix, sizeof(suffix), " (error %lu)", static_cast<unsigned long>(code));
    message += suffix;
    return message;
}

}  // namespace pad2link::usb_win
