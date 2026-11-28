#include <gtest/gtest.h>

#include <chrono>
#include <thread>
#include <vector>

#include "pad2link/usb_emu/latency.hpp"
#include "pad2link/usb_emu/switch2_device.hpp"

using namespace pad2link::usb_emu;
using namespace std::chrono_literals;

TEST(LatencyWindow, MedianPercentileAndMaximum) {
    LatencyWindow window;
    const auto now = LatencyWindow::Clock::now();
    for (int i = 1; i <= 100; ++i) {  // 0.1 ms ... 10 ms
        window.add(now, std::chrono::microseconds(100 * i));
    }
    const auto s = window.summary(now);
    EXPECT_EQ(s.samples, 100u);
    EXPECT_NEAR(s.median_ms, 5.0, 1e-3);
    EXPECT_NEAR(s.p99_ms, 9.9, 1e-3);
    EXPECT_NEAR(s.max_ms, 10.0, 1e-3);
}

TEST(LatencyWindow, ForgetsWhatIsOlderThanTwoSeconds) {
    LatencyWindow window;
    const auto now = LatencyWindow::Clock::now();
    window.add(now - 3s, 50ms);  // old
    window.add(now - 1s, 1ms);
    const auto s = window.summary(now);
    EXPECT_EQ(s.samples, 1u);
    EXPECT_NEAR(s.max_ms, 1.0, 1e-3);
    EXPECT_EQ(LatencyWindow{}.summary(now).samples, 0u);
}

TEST(LatencyWindow, KeepsTheNewestWhenFull) {
    LatencyWindow window;
    const auto now = LatencyWindow::Clock::now();
    for (std::size_t i = 0; i < LatencyWindow::kCapacity + 10; ++i) {
        window.add(now, i < 10 ? 100ms : 1ms);  // the first ten are overwritten
    }
    const auto s = window.summary(now);
    EXPECT_EQ(s.samples, LatencyWindow::kCapacity);
    EXPECT_NEAR(s.max_ms, 1.0, 1e-3);
}

TEST(Switch2Device, MeasuresTheInputLatencyWhenTheHostTakesAReport) {
    Switch2Device device;
    const auto received = std::chrono::steady_clock::now() - 3ms;  // the notification, 3 ms ago
    device.push_input_report(std::vector<std::uint8_t>(64, 1), received);
    EXPECT_EQ(device.input_latency().samples, 0u);  // not taken yet
    ASSERT_TRUE(device.take_in(1, 64).has_value());
    const auto s = device.input_latency();
    EXPECT_EQ(s.samples, 1u);
    EXPECT_GE(s.median_ms, 3.0);
    EXPECT_LT(s.median_ms, 100.0);
}
