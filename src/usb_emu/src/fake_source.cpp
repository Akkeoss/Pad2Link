#include "pad2link/usb_emu/fake_source.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

#include <array>
#include <chrono>
#include <vector>

#include "pad2link/protocol/bytes.hpp"
#include "pad2link/protocol/command.hpp"
#include "pad2link/protocol/ids.hpp"
#include "switch2_data.hpp"

namespace pad2link::usb_emu {

namespace {

namespace proto = pad2link::protocol;

constexpr auto kReportPeriod = std::chrono::milliseconds(4);
constexpr std::uint32_t kPressPeriodMs = 2000;
constexpr std::uint32_t kPressLengthMs = 500;

// Button A in each template (USB framing: report ID at offset 0).
constexpr std::size_t kReport09ButtonByte = 3;
constexpr std::uint8_t kReport09ButtonA = 0x02;
constexpr std::size_t kReport05ButtonByte = 5;
constexpr std::uint8_t kReport05ButtonA = 0x08;

// Sleeps until `deadline` with sub-millisecond precision. On Windows, std::this_thread::sleep_until
// rounds up to the 15.6 ms system tick, which turned a 4 ms period into bursts of 4 reports;
// a high-resolution waitable timer (Windows 10 1803+) does not change the system-wide tick.
class PreciseSleeper {
public:
#ifdef _WIN32
    PreciseSleeper()
        : timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {}
    ~PreciseSleeper() {
        if (timer_ != nullptr) {
            CloseHandle(timer_);
        }
    }
    PreciseSleeper(const PreciseSleeper&) = delete;
    PreciseSleeper& operator=(const PreciseSleeper&) = delete;

    void sleep_until(std::chrono::steady_clock::time_point deadline) {
        const auto remaining = deadline - std::chrono::steady_clock::now();
        if (remaining <= std::chrono::steady_clock::duration::zero()) {
            return;
        }
        if (timer_ == nullptr) {
            std::this_thread::sleep_until(deadline);
            return;
        }
        LARGE_INTEGER due{};
        due.QuadPart = -std::chrono::duration_cast<std::chrono::duration<long long, std::ratio<1, 10000000>>>(remaining).count();
        SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE);
        WaitForSingleObject(timer_, INFINITE);
    }

private:
    HANDLE timer_;
#else
    void sleep_until(std::chrono::steady_clock::time_point deadline) { std::this_thread::sleep_until(deadline); }
#endif
};

}  // namespace

FakeSource::FakeSource(Switch2Device& device) : device_(device) {
    device_.on_command([this](proto::ByteSpan command) { answer(command); });
    device_.on_output_report([this](proto::ByteSpan) { ++rumble_reports_; });
}

FakeSource::~FakeSource() {
    stop();
    device_.on_command(nullptr);
    device_.on_output_report(nullptr);
}

void FakeSource::start() {
    if (running_.exchange(true)) {
        return;
    }
    thread_ = std::thread([this] { run(); });
}

void FakeSource::stop() {
    running_ = false;
    if (thread_.joinable()) {
        thread_.join();
    }
}

void FakeSource::answer(proto::ByteSpan command) {
    if (command.size() < proto::kCommandHeaderSize) {
        return;
    }
    ++commands_;
    const std::uint8_t id = command[0];
    const std::uint8_t sub = command[3];
    if (id == proto::cmd::kInit && sub == proto::sub::kInitSelectReport && command.size() > 8) {
        report_id_ = command[8];
    }
    const std::uint32_t address =
        id == proto::cmd::kFlash && sub == proto::sub::kFlashReadBlock && command.size() >= 16
            ? proto::read_u32le(command, 12)
            : 0;
    for (std::size_t i = 0; i < data::kCannedResponseCount; ++i) {
        const auto& canned = data::kCannedResponses[i];
        if (canned.command == id && canned.subcommand == sub && canned.flash_address == address) {
            std::vector<std::uint8_t> response(canned.response.begin(), canned.response.end());
            response[2] = command[2];  // echo the transport byte
            device_.push_command_response(response);
            return;
        }
    }
    ++unknown_commands_;
    // Generic acknowledgement, the shape of the real short answers.
    const std::array<std::uint8_t, 12> ack = {id, 0x01, command[2], sub, 0x00, 0xF8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    device_.push_command_response(ack);
}

void FakeSource::run() {
    std::array<std::uint8_t, 64> report09 = data::kTemplateReport09;
    std::array<std::uint8_t, 64> report05 = data::kTemplateReport05;
    std::uint8_t counter09 = report09[1];
    std::uint32_t timestamp05 = proto::read_u32le(report05, 1);
    std::uint32_t elapsed_ms = 0;
    PreciseSleeper sleeper;
    auto next = std::chrono::steady_clock::now();
    while (running_) {
        const bool pressed = elapsed_ms % kPressPeriodMs < kPressLengthMs;
        if (report_id_ == proto::report_id::kUnified) {
            timestamp05 += static_cast<std::uint32_t>(kReportPeriod.count());
            proto::write_u32le(report05, 1, timestamp05);
            report05[kReport05ButtonByte] = static_cast<std::uint8_t>(
                pressed ? report05[kReport05ButtonByte] | kReport05ButtonA : report05[kReport05ButtonByte] & ~kReport05ButtonA);
            device_.push_input_report(report05);
        } else {
            report09[1] = ++counter09;
            report09[kReport09ButtonByte] = static_cast<std::uint8_t>(
                pressed ? report09[kReport09ButtonByte] | kReport09ButtonA : report09[kReport09ButtonByte] & ~kReport09ButtonA);
            device_.push_input_report(report09);
        }
        elapsed_ms += static_cast<std::uint32_t>(kReportPeriod.count());
        next += kReportPeriod;
        sleeper.sleep_until(next);
    }
}

}  // namespace pad2link::usb_emu
