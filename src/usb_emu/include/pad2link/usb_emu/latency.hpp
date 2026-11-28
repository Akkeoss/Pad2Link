// Software latency of the input path: from a report's arrival (the Bluetooth notification) to the
// moment the USB/IP server hands it to the host, over the last two seconds. The host's polling is
// included: a report waits in the device until the host has an interrupt IN request pending.
#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <utility>

namespace pad2link::usb_emu {

struct LatencySummary {
    std::size_t samples = 0;  // over the window
    double median_ms = 0;
    double p99_ms = 0;
    double max_ms = 0;
};

class LatencyWindow {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::size_t kCapacity = 1024;  // 2 s at 250 reports/s, with room
    static constexpr auto kWindow = std::chrono::seconds(2);

    void add(Clock::time_point at, Clock::duration latency) noexcept;
    [[nodiscard]] LatencySummary summary(Clock::time_point now) const;
    void clear() noexcept { count_ = 0; }

private:
    std::array<std::pair<Clock::time_point, float>, kCapacity> samples_{};  // when, milliseconds
    std::size_t next_ = 0;
    std::size_t count_ = 0;
};

}  // namespace pad2link::usb_emu
