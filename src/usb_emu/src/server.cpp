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
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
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

using Clock = std::chrono::steady_clock;

// An isochronous URB, completed when its last packet's frame is over (real time: one packet per
// 1 ms frame at full speed). That pace is what keeps the host's audio stream in step.
struct PendingIso {
    std::uint32_t seqnum;
    std::uint32_t endpoint;
    bool in;
    Clock::time_point due;
    std::int32_t start_frame;
    std::vector<IsoPacket> packets;
};

// A stream whose timeline fell this far behind (the host stopped and restarted it) starts again
// from now.
constexpr auto kIsoRestart = std::chrono::milliseconds(20);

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

    // Isochronous URBs (under `mutex`), completed by `iso_thread`.
    std::vector<PendingIso> iso;
    std::map<std::uint32_t, Clock::time_point> iso_next;  // per endpoint and direction
    std::map<std::uint32_t, int> iso_traced;              // URBs left to log after a (re)start
    FrameClock frame_clock;
    Clock::time_point attached_at{};
    std::condition_variable iso_wake;
    std::thread iso_thread;

    void schedule_iso(const CmdSubmit& submit, std::vector<IsoPacket> packets) {
        const auto now = Clock::now();
        // Full speed: one packet per 1 ms frame, the device's isochronous endpoints having
        // bInterval 1. The URB's interval field is not used: with usbip-win2 the audio then
        // played at a quarter of its pace (27/11/2026).
        constexpr auto frame = std::chrono::milliseconds(1);
        std::string started;
        {
            std::lock_guard lock(mutex);
            const std::uint32_t key = submit.endpoint | (submit.direction == kDirIn ? 0x80u : 0u);
            auto& next = iso_next[key];
            if (next < now - kIsoRestart) {
                next = now;
                started = "isochronous " + std::string(submit.direction == kDirIn ? "IN" : "OUT") + " endpoint " +
                          std::to_string(submit.endpoint) + " (re)started: " + std::to_string(packets.size()) +
                          " packets of " + std::to_string(packets.empty() ? 0 : packets.front().length) +
                          " bytes per URB, URB interval " + std::to_string(submit.interval) + ", flags " +
                          std::to_string(submit.transfer_flags);
                iso_traced[key] = 4;
            }
            const auto start = next;
            next += frame * static_cast<long long>(packets.size());
            const auto start_ms = frame_clock
                                      ? static_cast<long long>(frame_clock()) +
                                            std::chrono::duration_cast<std::chrono::milliseconds>(start - now).count()
                                      : std::chrono::duration_cast<std::chrono::milliseconds>(start - attached_at).count();
            const auto start_frame = static_cast<std::int32_t>(static_cast<std::uint32_t>(start_ms));
            if (iso_traced[key] > 0) {
                --iso_traced[key];
                started += (started.empty() ? "" : "\n") + std::string("  URB ") + std::to_string(submit.seqnum) +
                           ": host start frame " + std::to_string(submit.start_frame) + ", ours " +
                           std::to_string(start_frame);
            }
            iso.push_back({submit.seqnum, submit.endpoint, submit.direction == kDirIn, next, start_frame, std::move(packets)});
            iso_wake.notify_one();
        }
        if (!started.empty()) {
            log(started);  // outside the lock: log() takes it
        }
    }

    void iso_loop() {
        std::unique_lock lock(mutex);
        while (running) {
            if (iso.empty()) {
                iso_wake.wait(lock);
                continue;
            }
            const auto first = std::min_element(iso.begin(), iso.end(),
                                                [](const PendingIso& a, const PendingIso& b) { return a.due < b.due; });
            if (first->due > Clock::now()) {
                iso_wake.wait_until(lock, first->due);
                continue;
            }
            PendingIso done = std::move(*first);
            iso.erase(first);
            std::vector<std::uint8_t> data;
            if (done.in) {
                for (auto& packet : done.packets) {
                    const auto bytes = device.take_microphone_packet(packet.length);
                    data.insert(data.end(), bytes.begin(), bytes.end());
                    packet.actual_length = packet.length;
                    packet.status = kStatusOk;
                }
            }
            if (client != kNoSocket) {
                write_all(client, encode_ret_submit_iso(done.seqnum, kStatusOk, done.start_frame, done.packets, data));
                ++counters.iso;
            }
        }
    }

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
            attached_at = Clock::now();
            write_all(s, encode_import_reply(&device.exported()));
        }
        log("device attached");
        urb_loop(s);
        {
            std::lock_guard lock(mutex);
            client = kNoSocket;
            pending.clear();
            iso.clear();
            iso_next.clear();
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
                const auto iso_it = std::find_if(iso.begin(), iso.end(), [&](const PendingIso& p) {
                    return p.seqnum == cmd->unlink.unlink_seqnum;
                });
                const bool found = it != pending.end() || iso_it != iso.end();
                if (it != pending.end()) {
                    pending.erase(it);
                } else if (iso_it != iso.end()) {
                    iso.erase(iso_it);
                }
                if (found) {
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
                // Isochronous (the audio streams): the descriptors follow the OUT payload.
                std::vector<std::uint8_t> descriptors(static_cast<std::size_t>(submit.number_of_packets) * kIsoPacketDescriptorSize);
                if (!read_exact(s, descriptors.data(), descriptors.size())) {
                    return;
                }
                auto packets = parse_iso_packets(descriptors);
                if (submit.direction == kDirOut) {
                    for (auto& packet : packets) {
                        if (static_cast<std::size_t>(packet.offset) + packet.length <= payload.size()) {
                            device.out_transfer(submit.endpoint, ByteSpan(payload.data() + packet.offset, packet.length));
                            packet.actual_length = packet.length;
                        }
                    }
                }
                schedule_iso(submit, std::move(packets));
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
#ifndef _WIN32
    // Restarting right after a stop: the last connection may still be in TIME_WAIT. (On Windows
    // SO_REUSEADDR would let another program take the port: not used.)
    int reuse = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif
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
    impl_->iso_thread = std::thread([impl = impl_.get()] { impl->iso_loop(); });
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
    {
        std::lock_guard lock(impl_->mutex);
        impl_->iso_wake.notify_all();
    }
    if (impl_->iso_thread.joinable()) {
        impl_->iso_thread.join();
    }
}

void UsbipServer::set_frame_clock(FrameClock clock) {
    std::lock_guard lock(impl_->mutex);
    impl_->frame_clock = std::move(clock);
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
