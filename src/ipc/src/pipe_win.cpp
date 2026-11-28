#include "pad2link/ipc/pipe_win.hpp"

// clang-format off
#include <windows.h>
#include <sddl.h>
// clang-format on

#include <array>
#include <atomic>
#include <mutex>
#include <string_view>
#include <thread>
#include <vector>

namespace pad2link::ipc {

namespace {

constexpr DWORD kInstances = 4;      // clients at the same time (the UI, a CLI...)
constexpr DWORD kBufferSize = 4096;  // per direction, in the pipe
constexpr std::size_t kMaxMessage = 64 * 1024;
constexpr DWORD kWriteTimeoutMs = 1000;
constexpr DWORD kPublishTimeoutMs = 50;  // a watcher slower than this is dropped

std::string system_error(const char* what, DWORD code) {
    return std::string(what) + " (error " + std::to_string(code) + ")";
}

// Only the user's own account (and so no other user, no anonymous or network logon).
struct UserOnlySecurity {
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    SECURITY_ATTRIBUTES attributes{};

    bool build(std::string& error) {
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
            error = system_error("cannot open the process token", GetLastError());
            return false;
        }
        DWORD size = 0;
        GetTokenInformation(token, TokenUser, nullptr, 0, &size);
        std::vector<BYTE> buffer(size);
        const bool ok = size != 0 && GetTokenInformation(token, TokenUser, buffer.data(), size, &size);
        CloseHandle(token);
        LPWSTR sid = nullptr;
        if (!ok || !ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &sid)) {
            error = system_error("cannot read the user's SID", GetLastError());
            return false;
        }
        const std::wstring sddl = L"D:P(A;;GA;;;" + std::wstring(sid) + L")";  // protected DACL: the user, full access
        LocalFree(sid);
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr)) {
            error = system_error("cannot build the pipe's security descriptor", GetLastError());
            return false;
        }
        attributes.nLength = sizeof(attributes);
        attributes.lpSecurityDescriptor = descriptor;
        attributes.bInheritHandle = FALSE;
        return true;
    }

    ~UserOnlySecurity() {
        if (descriptor != nullptr) {
            LocalFree(descriptor);
        }
    }
};

// Waits for an overlapped operation; cancels it after `timeout_ms`.
bool finish(HANDLE handle, OVERLAPPED& overlapped, DWORD& bytes, DWORD timeout_ms) {
    if (WaitForSingleObject(overlapped.hEvent, timeout_ms) != WAIT_OBJECT_0) {
        CancelIoEx(handle, &overlapped);
        GetOverlappedResult(handle, &overlapped, &bytes, TRUE);
        return false;
    }
    return GetOverlappedResult(handle, &overlapped, &bytes, FALSE) != 0;
}

bool write_all(HANDLE handle, HANDLE event, std::string_view text, DWORD timeout_ms) {
    OVERLAPPED overlapped{};
    overlapped.hEvent = event;
    ResetEvent(event);
    DWORD written = 0;
    if (!WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), nullptr, &overlapped) &&
        GetLastError() != ERROR_IO_PENDING) {
        return false;
    }
    return finish(handle, overlapped, written, timeout_ms) && written == text.size();
}

}  // namespace

std::wstring current_pipe_name() {
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    const auto name = pipe_name(session);
    return std::wstring(name.begin(), name.end());  // ASCII
}

struct PipeServer::Impl {
    struct Instance {
        HANDLE pipe = INVALID_HANDLE_VALUE;
        OVERLAPPED overlapped{};
        bool connecting = true;
        bool pending = false;  // an operation on `overlapped` is under way (or completed, not read)
        std::array<char, 1024> buffer{};
        Decoder decoder;
        bool watching = false;  // subscribed with command=watch: gets what publish() sends
    };

    Handler handler;
    HANDLE stop_event = nullptr;
    HANDLE write_event = nullptr;
    std::array<Instance, kInstances> instances;
    std::thread thread;

    std::mutex publish_mutex;  // published, publish_event's lifetime
    HANDLE publish_event = nullptr;
    std::optional<std::string> published;  // the latest message, not sent yet
    std::atomic<int> watchers{0};

    void connect(Instance& i) {
        i.connecting = true;
        i.decoder = Decoder{};
        if (i.watching) {
            i.watching = false;
            --watchers;
        }
        ResetEvent(i.overlapped.hEvent);
        if (ConnectNamedPipe(i.pipe, &i.overlapped)) {
            i.pending = true;  // completed at once: the event is set
            return;
        }
        switch (GetLastError()) {
            case ERROR_IO_PENDING:
                i.pending = true;
                return;
            case ERROR_PIPE_CONNECTED:  // the client came between two connections
                i.pending = false;
                SetEvent(i.overlapped.hEvent);
                return;
            default:  // e.g. the client left already: free the instance and wait for the next one
                i.pending = false;
                DisconnectNamedPipe(i.pipe);
                if (!ConnectNamedPipe(i.pipe, &i.overlapped) && GetLastError() == ERROR_IO_PENDING) {
                    i.pending = true;
                }
                return;
        }
    }

    void reconnect(Instance& i) {
        DisconnectNamedPipe(i.pipe);
        connect(i);
    }

    // Drops a client whose read is pending (a watcher too slow, or gone).
    void drop(Instance& i) {
        if (i.pending) {
            DWORD bytes = 0;
            CancelIoEx(i.pipe, &i.overlapped);
            GetOverlappedResult(i.pipe, &i.overlapped, &bytes, TRUE);
            i.pending = false;
        }
        reconnect(i);
    }

    // The latest published message to every watcher (reads stay pending meanwhile: a duplex
    // overlapped pipe takes a write alongside).
    void send_published() {
        std::optional<std::string> text;
        {
            std::lock_guard lock(publish_mutex);
            text.swap(published);
            ResetEvent(publish_event);
        }
        if (!text) {
            return;
        }
        for (auto& i : instances) {
            if (i.watching && !i.connecting && !write_all(i.pipe, write_event, *text, kPublishTimeoutMs)) {
                drop(i);
            }
        }
    }

    void read(Instance& i) {
        ResetEvent(i.overlapped.hEvent);
        if (!ReadFile(i.pipe, i.buffer.data(), static_cast<DWORD>(i.buffer.size()), nullptr, &i.overlapped) &&
            GetLastError() != ERROR_IO_PENDING) {
            reconnect(i);  // the client left
            return;
        }
        i.pending = true;
    }

    void on_event(Instance& i) {
        DWORD bytes = 0;
        const bool ok = !i.pending || GetOverlappedResult(i.pipe, &i.overlapped, &bytes, FALSE) != 0;
        i.pending = false;
        if (!ok) {
            reconnect(i);
            return;
        }
        if (i.connecting) {
            i.connecting = false;
            read(i);
            return;
        }
        i.decoder.feed(std::string_view(i.buffer.data(), bytes));
        while (const auto message = i.decoder.next()) {
            const auto reply = handler(*message);
            if (!write_all(i.pipe, write_event, encode(reply), kWriteTimeoutMs)) {
                reconnect(i);
                return;
            }
            if (!i.watching && get(*message, "command") == "watch" && get(reply, "ok") == "1") {
                i.watching = true;
                ++watchers;
            }
        }
        if (i.decoder.buffered() > kMaxMessage) {
            reconnect(i);
            return;
        }
        read(i);
    }

    void run() {
        std::array<HANDLE, kInstances + 2> events{};
        events[0] = stop_event;
        events[1] = publish_event;
        for (DWORD n = 0; n < kInstances; ++n) {
            events[n + 2] = instances[n].overlapped.hEvent;
        }
        for (;;) {
            const DWORD result = WaitForMultipleObjects(static_cast<DWORD>(events.size()), events.data(), FALSE, INFINITE);
            if (result == WAIT_OBJECT_0 || result >= WAIT_OBJECT_0 + events.size()) {
                return;  // stopping (or the wait failed)
            }
            if (result == WAIT_OBJECT_0 + 1) {
                send_published();
                continue;
            }
            on_event(instances[result - WAIT_OBJECT_0 - 2]);
        }
    }

    void close_all() {
        for (auto& i : instances) {
            if (i.pipe != INVALID_HANDLE_VALUE) {
                if (i.pending) {
                    DWORD bytes = 0;
                    CancelIoEx(i.pipe, &i.overlapped);
                    GetOverlappedResult(i.pipe, &i.overlapped, &bytes, TRUE);  // the buffer stays valid until then
                }
                CloseHandle(i.pipe);
                i.pipe = INVALID_HANDLE_VALUE;
            }
            if (i.overlapped.hEvent != nullptr) {
                CloseHandle(i.overlapped.hEvent);
                i.overlapped.hEvent = nullptr;
            }
            i.pending = false;
            i.watching = false;
        }
        watchers = 0;
        {
            std::lock_guard lock(publish_mutex);
            if (publish_event != nullptr) {
                CloseHandle(publish_event);
                publish_event = nullptr;
            }
            published.reset();
        }
        for (HANDLE* event : {&stop_event, &write_event}) {
            if (*event != nullptr) {
                CloseHandle(*event);
                *event = nullptr;
            }
        }
    }
};

PipeServer::PipeServer() : impl_(std::make_unique<Impl>()) {}

PipeServer::~PipeServer() { stop(); }

bool PipeServer::start(Handler handler, std::string& error) {
    auto& d = *impl_;
    if (d.thread.joinable()) {
        error = "already started";
        return false;
    }
    UserOnlySecurity security;
    if (!security.build(error)) {
        return false;
    }
    d.handler = std::move(handler);
    d.stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    d.write_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    {
        std::lock_guard lock(d.publish_mutex);
        d.publish_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    }
    const auto name = current_pipe_name();
    for (DWORD n = 0; n < kInstances; ++n) {
        auto& i = d.instances[n];
        i.overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        i.pipe = CreateNamedPipeW(name.c_str(),
                                  PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (n == 0 ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                                  PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, kInstances,
                                  kBufferSize, kBufferSize, 0, &security.attributes);
        if (i.pipe == INVALID_HANDLE_VALUE || d.stop_event == nullptr || d.write_event == nullptr ||
            d.publish_event == nullptr || i.overlapped.hEvent == nullptr) {
            const DWORD code = GetLastError();
            error = code == ERROR_ACCESS_DENIED ? "the pipe exists already (another daemon?)"
                                                : system_error("cannot create the pipe", code);
            d.close_all();
            return false;
        }
        d.connect(i);
    }
    d.thread = std::thread([&d] { d.run(); });
    return true;
}

void PipeServer::stop() {
    auto& d = *impl_;
    if (!d.thread.joinable()) {
        return;
    }
    SetEvent(d.stop_event);
    d.thread.join();
    d.close_all();
}

void PipeServer::publish(const Message& message) {
    auto& d = *impl_;
    if (d.watchers.load() == 0) {
        return;
    }
    auto text = encode(message);
    std::lock_guard lock(d.publish_mutex);
    if (d.publish_event != nullptr) {
        d.published = std::move(text);
        SetEvent(d.publish_event);
    }
}

bool PipeServer::has_watchers() const { return impl_->watchers.load() > 0; }

namespace {

// Opens the daemon's pipe, waiting for a free instance until `deadline` (GetTickCount64).
HANDLE open_pipe(ULONGLONG deadline, std::string& error) {
    const auto name = current_pipe_name();
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (;;) {
        // Identification only: the daemon may check who asks, not act as the caller.
        pipe = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) {
            break;
        }
        const DWORD code = GetLastError();
        const auto now = GetTickCount64();
        if (code == ERROR_FILE_NOT_FOUND) {
            error = "the daemon is not running";
            return INVALID_HANDLE_VALUE;
        }
        if (code != ERROR_PIPE_BUSY || now >= deadline) {
            error = code == ERROR_PIPE_BUSY ? "the daemon is busy" : system_error("cannot open the daemon's pipe", code);
            return INVALID_HANDLE_VALUE;
        }
        WaitNamedPipeW(name.c_str(), static_cast<DWORD>(deadline - now));
    }
    return pipe;
}

}  // namespace

std::optional<Message> request(const Message& message, std::string& error, unsigned timeout_ms) {
    const auto deadline = GetTickCount64() + timeout_ms;
    HANDLE pipe = open_pipe(deadline, error);
    if (pipe == INVALID_HANDLE_VALUE) {
        return std::nullopt;
    }
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const auto remaining = [&] {
        const auto now = GetTickCount64();
        return static_cast<DWORD>(now < deadline ? deadline - now : 0);
    };
    std::optional<Message> reply;
    if (event == nullptr || !write_all(pipe, event, encode(message), remaining())) {
        error = "cannot send the request";
    } else {
        Decoder decoder;
        std::array<char, 1024> buffer{};
        while (!reply) {
            OVERLAPPED overlapped{};
            overlapped.hEvent = event;
            ResetEvent(event);
            DWORD bytes = 0;
            if ((!ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr, &overlapped) &&
                 GetLastError() != ERROR_IO_PENDING) ||
                !finish(pipe, overlapped, bytes, remaining())) {
                error = "no reply from the daemon";
                break;
            }
            decoder.feed(std::string_view(buffer.data(), bytes));
            reply = decoder.next();
            if (!reply && decoder.buffered() > kMaxMessage) {
                error = "reply too long";
                break;
            }
        }
    }
    if (event != nullptr) {
        CloseHandle(event);
    }
    CloseHandle(pipe);
    return reply;
}

struct Watcher::Impl {
    Handler handler;
    HANDLE stop_event = nullptr;
    std::atomic<bool> connected{false};
    std::thread thread;

    // One subscription, until the daemon goes or stop(). False when stopping.
    bool watch_once() {
        std::string error;
        HANDLE pipe = open_pipe(GetTickCount64() + 2000, error);
        if (pipe == INVALID_HANDLE_VALUE) {
            return WaitForSingleObject(stop_event, 1000) != WAIT_OBJECT_0;  // the daemon may start later
        }
        HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        bool keep_going = true;
        if (event != nullptr && write_all(pipe, event, encode({{"command", "watch"}}), 2000)) {
            Decoder decoder;
            std::array<char, 4096> buffer{};
            for (;;) {
                OVERLAPPED overlapped{};
                overlapped.hEvent = event;
                ResetEvent(event);
                if (!ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr, &overlapped) &&
                    GetLastError() != ERROR_IO_PENDING) {
                    break;  // the daemon went away
                }
                const HANDLE waits[] = {stop_event, event};
                const DWORD result = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
                DWORD bytes = 0;
                if (result != WAIT_OBJECT_0 + 1) {
                    CancelIoEx(pipe, &overlapped);
                    GetOverlappedResult(pipe, &overlapped, &bytes, TRUE);
                    keep_going = false;
                    break;
                }
                if (!GetOverlappedResult(pipe, &overlapped, &bytes, FALSE)) {
                    break;
                }
                decoder.feed(std::string_view(buffer.data(), bytes));
                while (const auto message = decoder.next()) {
                    if (get(*message, "event")) {
                        handler(*message);
                    } else {
                        connected = get(*message, "ok") == "1";  // the reply to command=watch
                    }
                }
                if (decoder.buffered() > kMaxMessage) {
                    break;
                }
            }
        }
        connected = false;
        if (event != nullptr) {
            CloseHandle(event);
        }
        CloseHandle(pipe);
        return keep_going && WaitForSingleObject(stop_event, 500) != WAIT_OBJECT_0;
    }
};

Watcher::Watcher() : impl_(std::make_unique<Impl>()) {}

Watcher::~Watcher() { stop(); }

void Watcher::start(Handler handler) {
    auto& d = *impl_;
    if (d.thread.joinable()) {
        return;
    }
    d.handler = std::move(handler);
    d.stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    d.thread = std::thread([&d] {
        while (d.watch_once()) {
        }
    });
}

void Watcher::stop() {
    auto& d = *impl_;
    if (!d.thread.joinable()) {
        return;
    }
    SetEvent(d.stop_event);
    d.thread.join();
    CloseHandle(d.stop_event);
    d.stop_event = nullptr;
}

bool Watcher::connected() const { return impl_->connected.load(); }

}  // namespace pad2link::ipc
