#include "pad2link/usb_emu/latency.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace pad2link::usb_emu {

void LatencyWindow::add(Clock::time_point at, Clock::duration latency) noexcept {
    samples_[next_] = {at, std::chrono::duration<float, std::milli>(latency).count()};
    next_ = (next_ + 1) % kCapacity;
    count_ = std::min(count_ + 1, kCapacity);
}

LatencySummary LatencyWindow::summary(Clock::time_point now) const {
    std::vector<float> recent;
    recent.reserve(count_);
    for (std::size_t i = 0; i < count_; ++i) {
        const auto& [at, ms] = samples_[(next_ + kCapacity - 1 - i) % kCapacity];  // newest first
        if (now - at > kWindow) {
            break;
        }
        recent.push_back(ms);
    }
    LatencySummary s;
    s.samples = recent.size();
    if (recent.empty()) {
        return s;
    }
    std::sort(recent.begin(), recent.end());
    const auto rank = [&](double fraction) {
        const auto index = static_cast<std::size_t>(std::ceil(fraction * static_cast<double>(recent.size()))) - 1;
        return static_cast<double>(recent[std::min(index, recent.size() - 1)]);
    };
    s.median_ms = rank(0.5);
    s.p99_ms = rank(0.99);
    s.max_ms = static_cast<double>(recent.back());
    return s;
}

}  // namespace pad2link::usb_emu
