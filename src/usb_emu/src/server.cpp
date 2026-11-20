#include "pad2link/usb_emu/server.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "pad2link/usb_emu/usbip.hpp"

namespace pad2link::usb_emu {

namespace {

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket kNoSocket = INVALID_SOCKET;
void close_socket(Socket s) { closesocket(s); }
int last_socket_error() { return WSAGetLastError(); }
bool init_sockets() {
    static const bool ok = [] {
        WSADATA data{};
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    return ok;
}
#else
using Socket = int;
constexpr Socket kNoSocket = -1;
void close_socket(Socket s) { ::close(s); }
int last_socket_error() { return errno; }
bool init_sockets() { return true; }
#endif

// recv/send with the platform's length type; MSG_NOSIGNAL: a closed peer must not kill us.
long long receive_some(Socket s, std::uint8_t* data, std::size_t size) {
    const std::size_t chunk = std::min<std::size_t>(size, 1 << 20);
#ifdef _WIN32
    return ::recv(s, reinterpret_cast<char*>(data), static_cast<int>(chunk), 0);
#else
    return ::recv(s, data, chunk, 0);
#endif
}

long long send_some(Socket s, const std::uint8_t* data, std::size_t size) {
#ifdef _WIN32
    return ::send(s, reinterpret_cast<const char*>(data), static_cast<int>(size), 0);
#else
    return ::send(s, data, size, MSG_NOSIGNAL);
#endif
}

bool read_exact(Socket s, std::uint8_t* data, std::size_t size) {
    while (size > 0) {
        const long long n = receive_some(s, data, size);
        if (n <= 0) {
            return false;
        }
        data += n;
        size -= static_cast<std::size_t>(n);
    }
    return true;
}

bool write_all(Socket s, const std::vector<std::uint8_t>& bytes) {
    const std::uint8_t* data = bytes.data();
    std::size_t size = bytes.size();
    while (size > 0) {
        const long long n = send_some(s, data, size);
        if (n <= 0) {
            return false;
        }
        data += n;
        size -= static_cast<std::size_t>(n);
    }
    return true;
}

struct PendingIn {
    std::uint32_t seqnum;
    std::uint32_t endpoint;
    std::size_t length;
};

}  // namespace

struct UsbipServer::Impl {
    Impl(Switch2Device& d, std::uint16_t p) : device(d), port(p) {}

    Switch2Device& device;
    std::uint16_t port;
    Socket listener = kNoSocket;
    std::thread thread;
    std::atomic<bool> running{false};

    mutable std::mutex mutex;  // client socket writes, pending URBs, stats
    Socket client = kNoSocket;
    std::deque<PendingIn> pending;
    Stats counters;
    LogHandler log_handler;

    void log(const std::string& message) {
        LogHandler handler;
        {
            std::lock_guard lock(mutex);
            handler = log_handler;
        }
        if (handler) {
            handler(message);
        }
    }

    // Completes pending IN URBs of `endpoint` while the device has data. Caller holds mutex.
    void complete_pending(std::uint32_t endpoint) {
        for (auto it = pending.begin(); it != pending.end();) {
            if (it->endpoint != endpoint) {
                ++it;
                continue;
            }
            auto data = device.take_in(endpoint, it->length);
            if (!data) {
                return;
            }
            write_all(client, encode_ret_submit(it->seqnum, kStatusOk, static_cast<std::int32_t>(data->size()), *data));
            ++counters.in_completed;
            it = pending.erase(it);
        }
    }

    void accept_loop() {
        while (running) {
            sockaddr_in address{};
#ifdef _WIN32
            int address_size = sizeof(address);
#else
            socklen_t address_size = sizeof(address);
#endif
            const Socket s = ::accept(listener, reinterpret_cast<sockaddr*>(&address), &address_size);
            if (s == kNoSocket) {
                continue;  // stop() closes the listener to end this loop
            }
            int one = 1;
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof(one));
            serve(s);
            close_socket(s);
        }
    }

    void serve(Socket s) {
        std::uint8_t header[kOpHeaderSize];
        if (!read_exact(s, header, sizeof(header))) {
            return;
        }
        const auto op = parse_op_header(header);
        if (!op) {
            return;
        }
        if (op->code == kOpReqDevlist) {
            write_all(s, encode_devlist_reply({device.exported()}));
            log("device list sent");
            return;
        }
        if (op->code != kOpReqImport) {
            log("unknown operation, connection closed");
            return;
        }
        std::uint8_t body[kBusIdSize];
        if (!read_exact(s, body, sizeof(body))) {
            return;
        }
        const auto bus_id = parse_import_request_bus_id(body);
        if (!bus_id || *bus_id != device.exported().bus_id) {
            write_all(s, encode_import_reply(nullptr));
            log("import refused: unknown bus id " + bus_id.value_or("?"));
            return;
        }
        {
            std::lock_guard lock(mutex);
            client = s;
            write_all(s, encode_import_reply(&device.exported()));
        }
        log("device attached");
        urb_loop(s);
        {
            std::lock_guard lock(mutex);
            client = kNoSocket;
            pending.clear();
        }
        log("device detached");
    }

    void urb_loop(Socket s) {
        std::vector<std::uint8_t> payload;
        for (;;) {
            std::uint8_t raw[kUrbHeaderSize];
            if (!read_exact(s, raw, sizeof(raw))) {
                return;
            }
            const auto cmd = parse_urb_header(raw);
            if (!cmd) {
                log("malformed URB header, connection closed");
                return;
            }
            if (cmd->command == kCmdUnlink) {
                std::lock_guard lock(mutex);
                const auto it = std::find_if(pending.begin(), pending.end(), [&](const PendingIn& p) {
                    return p.seqnum == cmd->unlink.unlink_seqnum;
                });
                const bool found = it != pending.end();
                if (found) {
                    pending.erase(it);
                    ++counters.unlinked;
                }
                write_all(s, encode_ret_unlink(cmd->unlink.seqnum, found ? kStatusUnlinked : kStatusOk));
                continue;
            }
            const auto& submit = cmd->submit;
            const auto length = static_cast<std::size_t>(std::max(submit.transfer_buffer_length, 0));
            payload.assign(submit.direction == kDirOut ? length : 0, 0);
            if (!payload.empty() && !read_exact(s, payload.data(), payload.size())) {
                return;
            }
            if (submit.number_of_packets > 0) {
                // Isochronous descriptors follow: not used by this device.
                std::vector<std::uint8_t> iso(static_cast<std::size_t>(submit.number_of_packets) * 16);
                if (!read_exact(s, iso.data(), iso.size())) {
                    return;
                }
                std::lock_guard lock(mutex);
                write_all(s, encode_ret_submit(submit.seqnum, kStatusStall, 0, {}));
                continue;
            }
            if (submit.endpoint == 0) {
                const auto result = device.control(parse_setup(submit.setup), payload);
                std::lock_guard lock(mutex);
                ++counters.control;
                if (result.stall) {
                    write_all(s, encode_ret_submit(submit.seqnum, kStatusStall, 0, {}));
                } else if (submit.direction == kDirIn) {
                    write_all(s, encode_ret_submit(submit.seqnum, kStatusOk,
                                                   static_cast<std::int32_t>(result.data.size()), result.data));
                } else {
                    write_all(s, encode_ret_submit(submit.seqnum, kStatusOk, static_cast<std::int32_t>(length), {}));
                }
                continue;
            }
            if (submit.direction == kDirOut) {
                device.out_transfer(submit.endpoint, payload);
                std::lock_guard lock(mutex);
                ++counters.out;
                write_all(s, encode_ret_submit(submit.seqnum, kStatusOk, static_cast<std::int32_t>(length), {}));
                continue;
            }
            std::lock_guard lock(mutex);
            pending.push_back({submit.seqnum, submit.endpoint, length});
            complete_pending(submit.endpoint);
        }
    }
};

UsbipServer::UsbipServer(Switch2Device& device, std::uint16_t port) : impl_(std::make_unique<Impl>(device, port)) {
    device.on_data_ready([impl = impl_.get()](std::uint32_t endpoint) {
        std::lock_guard lock(impl->mutex);
        if (impl->client != kNoSocket) {
            impl->complete_pending(endpoint);
        }
    });
}

UsbipServer::~UsbipServer() {
    stop();
    impl_->device.on_data_ready(nullptr);
}

bool UsbipServer::start(std::string& error) {
    if (!init_sockets()) {
        error = "cannot initialise sockets";
        return false;
    }
    const Socket s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == kNoSocket) {
        error = "cannot create the server socket (error " + std::to_string(last_socket_error()) + ")";
        return false;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(impl_->port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // 127.0.0.1 only
    if (::bind(s, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 || ::listen(s, 1) != 0) {
        error = "cannot listen on 127.0.0.1:" + std::to_string(impl_->port) + " (error " +
                std::to_string(last_socket_error()) + "), is the port already used?";
        close_socket(s);
        return false;
    }
    impl_->listener = s;
    impl_->running = true;
    impl_->thread = std::thread([impl = impl_.get()] { impl->accept_loop(); });
    return true;
}

void UsbipServer::stop() {
    if (!impl_->running.exchange(false)) {
        return;
    }
    {
        std::lock_guard lock(impl_->mutex);
        if (impl_->client != kNoSocket) {
#ifdef _WIN32
            shutdown(impl_->client, SD_BOTH);
#else
            shutdown(impl_->client, SHUT_RDWR);
#endif
        }
    }
#ifdef _WIN32
    shutdown(impl_->listener, SD_BOTH);
#else
    shutdown(impl_->listener, SHUT_RDWR);
#endif
    close_socket(impl_->listener);
    if (impl_->thread.joinable()) {
        impl_->thread.join();
    }
}

void UsbipServer::on_log(LogHandler handler) {
    std::lock_guard lock(impl_->mutex);
    impl_->log_handler = std::move(handler);
}

UsbipServer::Stats UsbipServer::stats() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->counters;
}

bool UsbipServer::client_attached() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->client != kNoSocket;
}

}  // namespace pad2link::usb_emu
