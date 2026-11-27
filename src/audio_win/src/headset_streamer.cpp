#include "pad2link/audio_win/headset_streamer.hpp"

// clang-format off
#include <windows.h>
#include <avrt.h>
#include <timeapi.h>
// clang-format on

#include <array>
#include <chrono>

#include "pad2link/audio_win/headset_encoder.hpp"
#include "pad2link/protocol/headset_audio.hpp"

namespace pad2link::audio_win {

namespace proto = pad2link::protocol;
using Clock = std::chrono::steady_clock;

namespace {

// Waits until `deadline` with a high-resolution waitable timer (Windows 10 1803+), or with
// Sleep at 1 ms resolution when the system has none.
class Waiter {
public:
    Waiter() {
        timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!timer_) {
            timeBeginPeriod(1);
        }
    }
    ~Waiter() {
        if (timer_) {
            CloseHandle(timer_);
        } else {
            timeEndPeriod(1);
        }
    }
    Waiter(const Waiter&) = delete;
    Waiter& operator=(const Waiter&) = delete;

    void until(Clock::time_point deadline) const {
        const auto left = deadline - Clock::now();
        if (left <= Clock::duration::zero()) {
            return;
        }
        if (!timer_) {
            Sleep(static_cast<DWORD>(std::chrono::ceil<std::chrono::milliseconds>(left).count()));
            return;
        }
        LARGE_INTEGER due{};
        due.QuadPart = -static_cast<LONGLONG>(std::chrono::duration_cast<std::chrono::nanoseconds>(left).count() / 100);
        if (SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) {
            WaitForSingleObject(timer_, INFINITE);
        }
    }

private:
    HANDLE timer_ = nullptr;
};

}  // namespace

HeadsetStreamer::~HeadsetStreamer() { stop(); }

bool HeadsetStreamer::start(Writer writer, Source source, std::string& error) {
    if (thread_.joinable()) {
        error = "the headset stream is already running";
        return false;
    }
    if (!HeadsetEncoder().ok()) {
        error = "cannot create the Opus encoder";
        return false;
    }
    stopping_ = false;
    thread_ = std::thread([this, w = std::move(writer), s = std::move(source)]() mutable { run(std::move(w), std::move(s)); });
    return true;
}

void HeadsetStreamer::stop() {
    stopping_ = true;
    if (thread_.joinable()) {
        thread_.join();
    }
}

HeadsetStreamStats HeadsetStreamer::stats() const {
    return {audio_.load(), idle_.load(), write_errors_.load(), late_.load(), encode_errors_.load()};
}

void HeadsetStreamer::run(Writer writer, Source source) {
    DWORD task_index = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_index);
    if (!mmcss) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    }
    const Waiter wait;
    HeadsetEncoder encoder;
    std::array<std::int16_t, proto::kHeadsetOutFrameSamples * proto::kHeadsetOutChannels> pcm{};
    const auto idle = proto::headset_idle_packet();
    constexpr auto period = std::chrono::milliseconds(proto::kHeadsetOutPeriodMs);
    constexpr auto second_half = std::chrono::milliseconds(proto::kHeadsetOutSecondHalfDelayMs);

    const auto write = [&](const proto::HeadsetOutWrite& half) {
        if (!writer(proto::ByteSpan(half.data(), half.size()))) {
            ++write_errors_;
        }
    };

    auto packet = idle;
    ++idle_;
    unsigned primed = 1;
    auto next = Clock::now();
    while (!stopping_) {
        wait.until(next);
        const auto halves = proto::split_headset_packet(packet);
        write(halves.first);
        wait.until(next + second_half);
        write(halves.second);

        // The next packet, prepared during the 15 ms left.
        if (primed < kPrimingPackets) {
            packet = idle;
            ++primed;
            ++idle_;
        } else if (source(pcm.data())) {
            if (auto encoded = encoder.encode(pcm.data())) {
                packet = *encoded;
                ++audio_;
            } else {
                packet = idle;
                ++encode_errors_;
                ++idle_;
            }
        } else {
            packet = idle;
            ++idle_;
        }

        next += period;
        if (Clock::now() > next + period) {  // stalled for more than a period: restart from now
            ++late_;
            next = Clock::now();
        }
    }
    if (mmcss) {
        AvRevertMmThreadCharacteristics(mmcss);
    }
}

}  // namespace pad2link::audio_win
