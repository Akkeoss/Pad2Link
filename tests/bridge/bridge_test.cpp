// The bridge between a (fake) Bluetooth controller and the virtual USB device.
#include <gtest/gtest.h>

#include <atomic>

#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "pad2link/bridge/bridge.hpp"
#include "pad2link/usb_emu/switch2_device.hpp"

namespace proto = pad2link::protocol;
using pad2link::bridge::Bridge;
using pad2link::usb_emu::Switch2Device;
using Bytes = std::vector<std::uint8_t>;

namespace {

class FakeController final : public pad2link::transport::Transport {
public:
    std::mutex mutex;
    std::vector<Bytes> commands;
    std::vector<Bytes> rumble_reports;
    std::vector<std::uint8_t> switched;
    bool answer = true;
    pad2link::transport::ReportHandler handler;

    proto::Transport kind() const noexcept override { return proto::Transport::Bluetooth; }
    bool acquire_commands() override { return true; }
    void release_commands() override {}
    bool has_commands() const noexcept override { return true; }

    std::optional<Bytes> command(proto::ByteSpan request, unsigned) override {
        std::lock_guard lock(mutex);
        commands.emplace_back(request.begin(), request.end());
        if (!answer) {
            return std::nullopt;
        }
        // Echo-style answer: same command and subcommand, Bluetooth transport, payload 0xAB.
        return Bytes{request[0], 0x01, request[2], request[3], 0x00, 0xF8, 0x00, 0x00, 0xAB};
    }
    bool rumble(const proto::HdRumble&, const proto::HdRumble&) override { return true; }
    bool rumble_report(proto::ByteSpan report) override {
        std::lock_guard lock(mutex);
        rumble_reports.emplace_back(report.begin(), report.end());
        return true;
    }
    bool switch_input_report(std::uint8_t id) override {
        std::lock_guard lock(mutex);
        switched.push_back(id);
        return true;
    }
    bool start(pad2link::transport::ReportHandler h) override {
        handler = std::move(h);
        return true;
    }
    pad2link::transport::MicrophoneHandler microphone;
    bool set_microphone(pad2link::transport::MicrophoneHandler h) override {
        std::lock_guard lock(mutex);
        microphone = std::move(h);
        return true;
    }
    void stop() override {}
    bool connected() const noexcept override { return true; }
    std::string last_error() const override { return "timeout"; }
};

std::size_t count_sent(FakeController& c, std::uint8_t id, std::uint8_t sub) {
    std::lock_guard lock(c.mutex);
    std::size_t n = 0;
    for (const auto& command : c.commands) {
        n += (command[0] == id && command[3] == sub) ? 1u : 0u;
    }
    return n;
}

// Waits for the bridge's command thread to answer on the virtual bulk IN endpoint.
std::optional<Bytes> wait_response(Switch2Device& device) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline) {
        if (auto data = device.take_in(2, 512)) {
            return data;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return std::nullopt;
}

struct Fixture {
    FakeController controller;
    Switch2Device device;
    Bridge bridge{controller, device};
    Fixture() {
        std::string error;
        EXPECT_TRUE(bridge.start(error)) << error;
    }
};

}  // namespace

TEST(Bridge, InputReportsArePaddedToTheUsbSize) {
    Fixture f;
    Bytes report(60, 0x11);
    report[0] = 0x05;
    f.controller.handler(pad2link::transport::InputReport{report, pad2link::transport::Clock::now()});
    const auto usb = f.device.take_in(1, 64);
    ASSERT_TRUE(usb.has_value());
    ASSERT_EQ(usb->size(), 64u);
    EXPECT_EQ((*usb)[0], 0x05);
    EXPECT_EQ((*usb)[59], 0x11);
    EXPECT_EQ((*usb)[60], 0x00);  // padding
    EXPECT_EQ(f.bridge.stats().reports, 1u);
}

TEST(Bridge, CommandsAreForwardedWithTheTransportByteRewritten) {
    Fixture f;
    const Bytes leds = {0x09, 0x91, 0x00, 0x07, 0x00, 0x08, 0x00, 0x00, 0x03, 0, 0, 0, 0, 0, 0, 0};  // USB
    f.device.out_transfer(2, leds);
    const auto response = wait_response(f.device);
    ASSERT_TRUE(response.has_value());
    {
        std::lock_guard lock(f.controller.mutex);
        ASSERT_FALSE(f.controller.commands.empty());
        EXPECT_EQ(f.controller.commands.back()[0], 0x09);
        EXPECT_EQ(f.controller.commands.back()[2], 0x01);  // sent over Bluetooth
    }
    EXPECT_EQ((*response)[0], 0x09);
    EXPECT_EQ((*response)[2], 0x00);  // back to USB framing for the host
    EXPECT_EQ((*response)[8], 0xAB);  // the controller's own answer
    EXPECT_EQ(f.bridge.stats().commands_forwarded, 1u);
}

TEST(Bridge, StartUpReadsAreServedFromTheCache) {
    Fixture f;
    // Filled before the virtual device is exposed: 8 flash blocks and the firmware info.
    EXPECT_EQ(count_sent(f.controller, 0x02, 0x01), 8u);
    EXPECT_EQ(count_sent(f.controller, 0x10, 0x01), 1u);
    const Bytes read_left_stick = {0x02, 0x91, 0x00, 0x01, 0x00, 0x08, 0x00, 0x00, 0, 0, 0, 0, 0x80, 0x30, 0x01, 0x00};
    f.device.out_transfer(2, read_left_stick);
    const auto response = wait_response(f.device);
    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)[0], 0x02);
    EXPECT_EQ((*response)[2], 0x00);  // host framing
    EXPECT_EQ(count_sent(f.controller, 0x02, 0x01), 8u);  // not asked again: instant answer
    const Bytes firmware = {0x10, 0x91, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00};
    f.device.out_transfer(2, firmware);
    ASSERT_TRUE(wait_response(f.device).has_value());
    EXPECT_EQ(count_sent(f.controller, 0x10, 0x01), 1u);
    EXPECT_EQ(f.bridge.stats().commands_cached, 2u);
}

TEST(Bridge, SelectReportIsAnsweredLocallyAndSwitchesTheChannel) {
    Fixture f;
    const Bytes select05 = {0x03, 0x91, 0x00, 0x0A, 0x00, 0x04, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00};
    f.device.out_transfer(2, select05);
    const auto response = wait_response(f.device);
    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)[0], 0x03);
    EXPECT_EQ((*response)[3], 0x0A);
    EXPECT_EQ(count_sent(f.controller, 0x03, 0x0A), 0u);  // not sent over Bluetooth
    std::lock_guard lock(f.controller.mutex);
    ASSERT_EQ(f.controller.switched.size(), 1u);
    EXPECT_EQ(f.controller.switched[0], 0x05);
    EXPECT_EQ(f.bridge.stats().report_id, 0x05);
    EXPECT_EQ(f.bridge.stats().commands_local, 1u);
}

TEST(Bridge, DangerousCommandsNeverReachTheController) {
    Fixture f;
    const Bytes firmware_update = {0x0D, 0x91, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00};
    f.device.out_transfer(2, firmware_update);
    ASSERT_TRUE(wait_response(f.device).has_value());  // the host still gets an answer
    EXPECT_EQ(count_sent(f.controller, 0x0D, 0x01), 0u);
    EXPECT_EQ(f.bridge.stats().commands_blocked, 1u);
}

TEST(Bridge, UnansweredCommandsFallBackOnTheCapturedAnswer) {
    Fixture f;
    f.controller.answer = false;
    const Bytes command = {0x07, 0x91, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00};  // first init command
    f.device.out_transfer(2, command);
    const auto response = wait_response(f.device);
    ASSERT_TRUE(response.has_value());
    EXPECT_EQ((*response)[0], 0x07);
    EXPECT_EQ((*response)[2], 0x00);
    EXPECT_EQ(response->size(), 9u);  // the real controller's 07/01 answer
    EXPECT_EQ(f.bridge.stats().commands_unanswered, 1u);
}

TEST(Bridge, RumbleReportsReachTheController) {
    Fixture f;
    Bytes report(64, 0x00);
    report[0] = 0x02;
    report[1] = 0x51;
    f.device.out_transfer(1, report);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (f.bridge.stats().rumble == 0 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    std::lock_guard lock(f.controller.mutex);
    ASSERT_FALSE(f.controller.rumble_reports.empty());
    EXPECT_EQ(f.controller.rumble_reports.back()[0], 0x02);
    EXPECT_EQ(f.controller.rumble_reports.back()[1], 0x51);
}

namespace {

Bytes pro_report(int left_y, int right_y) {
    Bytes r(64, 0);
    r[0] = 0x09;
    r[6] = 0x34;  // left X low byte, must survive
    r[7] = static_cast<std::uint8_t>(0x02 | ((left_y & 0x0F) << 4));
    r[8] = static_cast<std::uint8_t>(left_y >> 4);
    r[9] = 0x56;
    r[10] = static_cast<std::uint8_t>(0x07 | ((right_y & 0x0F) << 4));
    r[11] = static_cast<std::uint8_t>(right_y >> 4);
    return r;
}

int left_y(const Bytes& r) { return (r[7] >> 4) | (r[8] << 4); }
int right_y(const Bytes& r) { return (r[10] >> 4) | (r[11] << 4); }

}  // namespace

TEST(Bridge, VerticalAxesAreCorrectedForDirectInput) {
    Fixture f;
    f.controller.handler(pad2link::transport::InputReport{pro_report(1000, 3500), pad2link::transport::Clock::now()});
    const auto usb = f.device.take_in(1, 64);
    ASSERT_TRUE(usb.has_value());
    EXPECT_EQ(left_y(*usb), 4095 - 1000);
    EXPECT_EQ(right_y(*usb), 4095 - 3500);
    EXPECT_EQ((*usb)[6], 0x34);         // X untouched
    EXPECT_EQ((*usb)[7] & 0x0F, 0x02);
    EXPECT_EQ((*usb)[10] & 0x0F, 0x07);
    EXPECT_TRUE(f.bridge.stats().vertical_axes_corrected);
}

TEST(Bridge, SdlClientsSelectingReport09GetRawValues) {
    Fixture f;
    const Bytes select09 = {0x03, 0x91, 0x00, 0x0A, 0x00, 0x04, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00};
    f.device.out_transfer(2, select09);
    ASSERT_TRUE(wait_response(f.device).has_value());
    f.controller.handler(pad2link::transport::InputReport{pro_report(1000, 3500), pad2link::transport::Clock::now()});
    const auto usb = f.device.take_in(1, 64);
    ASSERT_TRUE(usb.has_value());
    EXPECT_EQ(left_y(*usb), 1000);
    EXPECT_EQ(right_y(*usb), 3500);
    EXPECT_FALSE(f.bridge.stats().vertical_axes_corrected);
}

TEST(Bridge, UnifiedReportsAreNeverModified) {
    Fixture f;
    Bytes report = pro_report(1000, 3500);
    report[0] = 0x05;
    f.controller.handler(pad2link::transport::InputReport{report, pad2link::transport::Clock::now()});
    const auto usb = f.device.take_in(1, 64);
    ASSERT_TRUE(usb.has_value());
    EXPECT_EQ(*usb, report);
}

namespace {

template <typename Predicate>
bool wait_for(Predicate done) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline) {
        if (done()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

}  // namespace

TEST(Bridge, OpeningTheHeadphonesSendsTheConsoleHeadsetSequence) {
    Fixture f;
    std::mutex mutex;
    std::vector<bool> calls;
    f.bridge.on_headset([&](bool stream) {
        std::lock_guard lock(mutex);
        calls.push_back(stream);
    });
    std::size_t before = 0;  // the start-up reads (calibration, firmware) came first
    {
        std::lock_guard lock(f.controller.mutex);
        before = f.controller.commands.size();
    }
    ASSERT_FALSE(f.device.control(pad2link::usb_emu::SetupPacket{0x01, 0x0B, 1, 3, 0}, {}).stall);  // SET_INTERFACE 3 alt 1
    ASSERT_TRUE(wait_for([&] {
        std::lock_guard lock(mutex);
        return !calls.empty();
    }));
    {
        std::lock_guard lock(f.controller.mutex);
        const auto& sent = f.controller.commands;
        ASSERT_EQ(sent.size(), before + 3);
        EXPECT_EQ(sent[before], (Bytes{0x18, 0x91, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x01}));
        EXPECT_EQ(sent[before + 1], (Bytes{0x18, 0x91, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x07}));
        EXPECT_EQ(sent[before + 2][0], 0x17);
        EXPECT_EQ(sent[before + 2][3], 0x02);
    }
    EXPECT_TRUE(f.bridge.stats().headset);
    EXPECT_FALSE(f.device.take_in(2, 512).has_value());  // the host never sees these answers

    ASSERT_FALSE(f.device.control(pad2link::usb_emu::SetupPacket{0x01, 0x0B, 0, 3, 0}, {}).stall);  // closed
    ASSERT_TRUE(wait_for([&] { return count_sent(f.controller, 0x18, 0x04) == 2; }));
    {
        std::lock_guard lock(mutex);
        EXPECT_EQ(calls, (std::vector<bool>{true, false}));
    }
    {
        std::lock_guard lock(f.controller.mutex);
        EXPECT_EQ(f.controller.commands.back()[8], 0x00);  // 18/04 00: output off
    }
    EXPECT_FALSE(f.bridge.stats().headset);
}

TEST(Bridge, NoHeadsetStreamWhenTheControllerDoesNotAnswer) {
    Fixture f;
    f.controller.answer = false;
    bool called = false;
    f.bridge.on_headset([&](bool) { called = true; });
    ASSERT_FALSE(f.device.control(pad2link::usb_emu::SetupPacket{0x01, 0x0B, 1, 3, 0}, {}).stall);
    ASSERT_TRUE(wait_for([&] { return count_sent(f.controller, 0x18, 0x04) == 1; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    EXPECT_FALSE(called);
    EXPECT_EQ(count_sent(f.controller, 0x17, 0x02), 0u);  // stopped at the first refusal
    EXPECT_FALSE(f.bridge.stats().headset);
}

TEST(Bridge, OpeningTheMicrophoneStreamsItsOpusPackets) {
    Fixture f;
    std::atomic<int> packets{0};
    f.bridge.on_microphone([&](const proto::MicPacket& packet) {
        if (packet.front() == 0xF8 && packet.back() == 0x11) {
            ++packets;
        }
    });
    ASSERT_FALSE(f.device.control(pad2link::usb_emu::SetupPacket{0x01, 0x0B, 1, 4, 0}, {}).stall);  // microphone alt 1
    pad2link::transport::MicrophoneHandler microphone;
    ASSERT_TRUE(wait_for([&] {
        std::lock_guard lock(f.controller.mutex);
        microphone = f.controller.microphone;
        return static_cast<bool>(microphone);
    }));
    proto::HeadsetReport first;
    first.state.headset_state = 0x0F;  // headset with microphone, first chunk
    first.audio_length = proto::kHeadsetAudioChunkSize;
    first.audio.fill(0xF8);
    proto::HeadsetReport second = first;
    second.state.headset_state = 0x07;
    second.audio.fill(0x11);
    microphone(first);
    microphone(second);
    EXPECT_EQ(packets.load(), 1);
    // The bridge records the state just after the controller took the handler, on its command thread.
    EXPECT_TRUE(wait_for([&] { return f.bridge.stats().microphone; }));
    EXPECT_EQ(f.bridge.stats().microphone_packets, 1u);

    ASSERT_FALSE(f.device.control(pad2link::usb_emu::SetupPacket{0x01, 0x0B, 0, 4, 0}, {}).stall);  // closed
    ASSERT_TRUE(wait_for([&] {
        std::lock_guard lock(f.controller.mutex);
        return !f.controller.microphone;
    }));
    EXPECT_TRUE(wait_for([&] { return !f.bridge.stats().microphone; }));
}

TEST(Bridge, TheAudioStaysOnWhileTheMicrophoneIsOpen) {
    // 18/04 00 silences the microphone too: never while it records, and undone when it opens.
    Fixture f;
    const auto open = [&](std::uint16_t interface, std::uint16_t alt) {
        ASSERT_FALSE(f.device.control(pad2link::usb_emu::SetupPacket{0x01, 0x0B, alt, interface, 0}, {}).stall);
    };
    open(3, 1);  // headphones: 18/04 01 ...
    ASSERT_TRUE(wait_for([&] { return f.bridge.stats().headset; }));
    open(4, 1);  // microphone
    ASSERT_TRUE(wait_for([&] { return f.bridge.stats().microphone; }));
    open(3, 0);  // headphones closed while recording: no 18/04 00
    ASSERT_TRUE(wait_for([&] { return !f.bridge.stats().headset; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    EXPECT_EQ(count_sent(f.controller, 0x18, 0x04), 1u);
    open(4, 0);  // both closed: 18/04 00
    ASSERT_TRUE(wait_for([&] { return count_sent(f.controller, 0x18, 0x04) == 2; }));
    open(4, 1);  // the microphone alone after that: 18/04 01 again
    ASSERT_TRUE(wait_for([&] { return count_sent(f.controller, 0x18, 0x04) == 3; }));
    std::lock_guard lock(f.controller.mutex);
    EXPECT_EQ(f.controller.commands.back()[8], 0x01);
}

TEST(Bridge, ReadsTheBatteryAndJackFromTheReports) {
    Fixture f;
    const auto now = pad2link::transport::Clock::now();
    Bytes pro(64, 0);
    pro[0] = 0x09;
    pro[2] = (6 << 2) | 0x02;  // level 6, charging
    pro[1 + 0x0D] = 0x0F;      // headset with microphone
    f.controller.handler(pad2link::transport::InputReport{pro, now});
    auto s = f.bridge.stats();
    ASSERT_TRUE(s.power.has_value());
    EXPECT_EQ(s.power->battery_level, 6);
    EXPECT_TRUE(s.power->charging);
    EXPECT_EQ(s.headset_state, 0x0F);

    pro[2] = 2 << 2;  // within kPowerReadMs: not read again
    f.controller.handler(pad2link::transport::InputReport{pro, now + std::chrono::milliseconds(10)});
    EXPECT_EQ(f.bridge.stats().power->battery_level, 6);

    Bytes unified(64, 0);
    unified[0] = 0x05;
    unified[1 + 0x1F] = 0xD8;  // 3800 mV
    unified[1 + 0x20] = 0x0E;
    f.controller.handler(pad2link::transport::InputReport{unified, now + std::chrono::milliseconds(300)});
    s = f.bridge.stats();
    ASSERT_TRUE(s.battery_mv.has_value());
    EXPECT_EQ(*s.battery_mv, 3800);
}

TEST(Bridge, TheHeadsetOutputCanStayReadyWithoutTheHost) {
    Fixture f;
    std::mutex mutex;
    std::vector<bool> calls;
    f.bridge.on_headset([&](bool stream) {
        std::lock_guard lock(mutex);
        calls.push_back(stream);
    });
    const auto calls_now = [&] {
        std::lock_guard lock(mutex);
        return calls;
    };
    f.bridge.set_headset_ready(true);  // a headset is plugged: the output on before any sound
    ASSERT_TRUE(wait_for([&] { return f.bridge.stats().headset; }));
    EXPECT_EQ(count_sent(f.controller, 0x17, 0x02), 1u);
    ASSERT_FALSE(f.device.control(pad2link::usb_emu::SetupPacket{0x01, 0x0B, 1, 3, 0}, {}).stall);  // host plays
    ASSERT_FALSE(f.device.control(pad2link::usb_emu::SetupPacket{0x01, 0x0B, 0, 3, 0}, {}).stall);  // and stops
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    EXPECT_EQ(count_sent(f.controller, 0x17, 0x02), 1u);  // no new sequence
    EXPECT_EQ(count_sent(f.controller, 0x18, 0x04), 1u);  // and no 18/04 00
    EXPECT_EQ(calls_now(), (std::vector<bool>{true}));
    f.bridge.set_headset_ready(false);  // unplugged
    ASSERT_TRUE(wait_for([&] { return !f.bridge.stats().headset; }));
    EXPECT_EQ(calls_now(), (std::vector<bool>{true, false}));
    ASSERT_TRUE(wait_for([&] { return count_sent(f.controller, 0x18, 0x04) == 2; }));  // 18/04 00
}

TEST(Bridge, NoAudioOffWhileTheControllerPlaysOverUsb) {
    // 18/04 00 over Bluetooth would silence the audio the controller plays over USB.
    Fixture f;
    ASSERT_FALSE(f.device.control(pad2link::usb_emu::SetupPacket{0x01, 0x0B, 1, 3, 0}, {}).stall);  // headphones
    ASSERT_TRUE(wait_for([&] { return f.bridge.stats().headset; }));
    f.bridge.set_usb_audio(true);  // cable plugged in
    ASSERT_FALSE(f.device.control(pad2link::usb_emu::SetupPacket{0x01, 0x0B, 0, 3, 0}, {}).stall);  // virtual withdrawn
    ASSERT_TRUE(wait_for([&] { return !f.bridge.stats().headset; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    EXPECT_EQ(count_sent(f.controller, 0x18, 0x04), 1u);  // only the 18/04 01 of the start
    f.bridge.set_usb_audio(false);  // cable unplugged, nothing open: now 18/04 00
    ASSERT_TRUE(wait_for([&] { return count_sent(f.controller, 0x18, 0x04) == 2; }));
}
