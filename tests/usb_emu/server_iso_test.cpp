// The USB/IP server completes isochronous URBs (the audio streams) in real time, like a USB host
// controller: one packet per 1 ms frame. Linux only (plain sockets); the server is the same code
// on Windows.
#include <gtest/gtest.h>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "pad2link/usb_emu/server.hpp"
#include "pad2link/usb_emu/usbip.hpp"

using namespace pad2link::usb_emu;
using Clock = std::chrono::steady_clock;

namespace {

constexpr std::uint16_t kPort = 47391;

void put32(std::vector<std::uint8_t>& v, std::uint32_t x) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        v.push_back(static_cast<std::uint8_t>(x >> shift));
    }
}

std::uint32_t get32(const std::vector<std::uint8_t>& v, std::size_t at) {
    return (std::uint32_t{v[at]} << 24) | (std::uint32_t{v[at + 1]} << 16) | (std::uint32_t{v[at + 2]} << 8) | v[at + 3];
}

class Client {
public:
    Client() {
        fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(kPort);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        connected_ = ::connect(fd_, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0;
    }
    ~Client() { ::close(fd_); }
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    [[nodiscard]] bool connected() const { return connected_; }

    void send(const std::vector<std::uint8_t>& bytes) const {
        ASSERT_EQ(::send(fd_, bytes.data(), bytes.size(), 0), static_cast<ssize_t>(bytes.size()));
    }
    std::vector<std::uint8_t> receive(std::size_t size) const {
        std::vector<std::uint8_t> out(size);
        std::size_t got = 0;
        while (got < size) {
            const auto n = ::recv(fd_, out.data() + got, size - got, 0);
            if (n <= 0) {
                out.resize(got);
                return out;
            }
            got += static_cast<std::size_t>(n);
        }
        return out;
    }

    void import() const {
        std::vector<std::uint8_t> request = {0x01, 0x11, 0x80, 0x03, 0, 0, 0, 0};
        std::vector<std::uint8_t> bus_id(kBusIdSize, 0);
        std::memcpy(bus_id.data(), "1-1", 3);
        request.insert(request.end(), bus_id.begin(), bus_id.end());
        send(request);
        const auto reply = receive(kOpHeaderSize + 312);
        ASSERT_EQ(reply.size(), kOpHeaderSize + 312);
        ASSERT_EQ(get32(reply, 4), 0u);  // status OK
    }

    // CMD_SUBMIT for an isochronous URB of `packets` packets of `size` bytes.
    void submit_iso(std::uint32_t seqnum, std::uint32_t direction, std::uint32_t packets, std::uint32_t size) const {
        std::vector<std::uint8_t> m;
        put32(m, kCmdSubmit);
        put32(m, seqnum);
        put32(m, 0x00010002);  // devid
        put32(m, direction);
        put32(m, 3);           // endpoint 3
        put32(m, 0x0002);      // URB_ISO_ASAP
        put32(m, packets * size);
        put32(m, 0);           // start frame
        put32(m, packets);
        put32(m, 1);           // interval: every frame
        m.insert(m.end(), 8, 0);
        if (direction == kDirOut) {
            for (std::uint32_t i = 0; i < packets * size; ++i) {
                m.push_back(static_cast<std::uint8_t>(i / size));  // packet index in each byte
            }
        }
        for (std::uint32_t i = 0; i < packets; ++i) {
            put32(m, i * size);
            put32(m, size);
            put32(m, 0);
            put32(m, 0);
        }
        send(m);
    }

    void unlink(std::uint32_t seqnum, std::uint32_t target) const {
        std::vector<std::uint8_t> m;
        put32(m, kCmdUnlink);
        put32(m, seqnum);
        put32(m, 0x00010002);
        put32(m, 0);
        put32(m, 0);
        put32(m, target);
        m.insert(m.end(), 24, 0);
        send(m);
    }

private:
    int fd_ = -1;
    bool connected_ = false;
};

}  // namespace

TEST(UsbipServerIso, CompletesAudioUrbsInRealTime) {
    Switch2Device device;
    std::vector<std::vector<std::uint8_t>> heard;
    device.on_headphone_audio([&](pad2link::protocol::ByteSpan pcm) { heard.emplace_back(pcm.begin(), pcm.end()); });
    UsbipServer server(device, kPort);
    std::string error;
    ASSERT_TRUE(server.start(error)) << error;
    Client client;
    ASSERT_TRUE(client.connected());
    client.import();

    // Headphones: two URBs of 10 packets (10 ms each) in flight, as a host keeps its queue full.
    const auto start = Clock::now();
    client.submit_iso(1, kDirOut, 10, 192);
    client.submit_iso(2, kDirOut, 10, 192);
    const auto first = client.receive(48 + 10 * 16);
    const auto first_at = Clock::now() - start;
    const auto second = client.receive(48 + 10 * 16);
    const auto second_at = Clock::now() - start;
    ASSERT_EQ(first.size(), 48u + 160u);
    ASSERT_EQ(second.size(), 48u + 160u);
    EXPECT_EQ(get32(first, 0), kRetSubmit);
    EXPECT_EQ(get32(first, 4), 1u);
    EXPECT_EQ(get32(first, 24), 1920u);  // actual length
    EXPECT_EQ(get32(first, 32), 10u);    // packets
    EXPECT_EQ(get32(first, 48 + 8), 192u);  // packet 0 actual length
    EXPECT_EQ(get32(second, 4), 2u);
    EXPECT_EQ(get32(second, 28) - get32(first, 28), 10u);  // start frames 10 ms apart
    EXPECT_GE(first_at, std::chrono::milliseconds(9));
    EXPECT_GE(second_at, std::chrono::milliseconds(19));
    EXPECT_LT(second_at, std::chrono::milliseconds(200));
    ASSERT_EQ(heard.size(), 20u);  // one call per packet
    EXPECT_EQ(heard[3].size(), 192u);
    EXPECT_EQ(heard[3][0], 3);

    // Microphone: packed packet data, silence when nothing is queued.
    client.submit_iso(3, kDirIn, 2, 192);
    const auto mic = client.receive(48 + 384 + 32);
    ASSERT_EQ(mic.size(), 48u + 384u + 32u);
    EXPECT_EQ(get32(mic, 24), 384u);
    EXPECT_EQ(mic[48], 0);

    // The start frame follows the host's frame clock when one is given.
    server.set_frame_clock([] { return 5000u; });
    client.submit_iso(6, kDirOut, 10, 192);
    const auto clocked = client.receive(48 + 160);
    ASSERT_EQ(clocked.size(), 48u + 160u);
    EXPECT_NEAR(static_cast<double>(get32(clocked, 28)), 5000.0, 30.0);

    // Unlinked before its frames are over: RET_UNLINK only.
    client.submit_iso(4, kDirOut, 50, 192);
    client.unlink(5, 4);
    const auto unlinked = client.receive(48);
    ASSERT_EQ(unlinked.size(), 48u);
    EXPECT_EQ(get32(unlinked, 0), kRetUnlink);
    EXPECT_EQ(get32(unlinked, 4), 5u);
    EXPECT_EQ(static_cast<std::int32_t>(get32(unlinked, 20)), kStatusUnlinked);
    EXPECT_EQ(server.stats().unlinked, 1u);
    server.stop();
}

#endif  // _WIN32
