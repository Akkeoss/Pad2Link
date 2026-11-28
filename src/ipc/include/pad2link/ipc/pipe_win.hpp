// The daemon's named pipe: the server (the daemon) and the client side (the UI, the CLI).
// Private to the user: one pipe per Windows session, created first by the daemon
// (FILE_FLAG_FIRST_PIPE_INSTANCE, so no other program can take the name before it), a DACL that
// only lets the user's own account in, remote clients refused. Windows only.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "pad2link/ipc/message.hpp"

namespace pad2link::ipc {

// The pipe of this process's Windows session.
[[nodiscard]] std::wstring current_pipe_name();

class PipeServer {
public:
    // Called on the server's thread, one request at a time.
    using Handler = std::function<Message(const Message& request)>;

    PipeServer();
    ~PipeServer();  // stops
    PipeServer(const PipeServer&) = delete;
    PipeServer& operator=(const PipeServer&) = delete;

    // Fails when the pipe exists already: another daemon, or another program holding the name.
    bool start(Handler handler, std::string& error);
    void stop();

    // A client that sent command=watch (and got ok=1 from the handler) receives what publish()
    // sends until it disconnects. Only the latest message is kept: a slow watcher skips states,
    // one that does not read for 50 ms is dropped. Any thread.
    void publish(const Message& message);
    [[nodiscard]] bool has_watchers() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Subscribes to the daemon (command=watch) and calls the handler with each message it pushes
// (those with an "event" key), on its own thread. Reconnects when the daemon restarts.
class Watcher {
public:
    using Handler = std::function<void(const Message& event)>;

    Watcher();
    ~Watcher();  // stops
    Watcher(const Watcher&) = delete;
    Watcher& operator=(const Watcher&) = delete;

    void start(Handler handler);
    void stop();
    [[nodiscard]] bool connected() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Sends one request and waits for its reply. Nothing when the daemon is not running or does not
// answer within `timeout_ms` (`error` says which).
[[nodiscard]] std::optional<Message> request(const Message& message, std::string& error, unsigned timeout_ms = 2000);

}  // namespace pad2link::ipc
