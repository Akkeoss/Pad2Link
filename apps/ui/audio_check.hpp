// The Audio page's checks, on their own thread with COM: a test tone in the controller's
// headphones (left, then right), the microphone's level, the headphones' Windows volume. The
// controller's endpoints are found by name (audio_win::find_controller_endpoints): the real
// controller's over USB, the virtual one's over Bluetooth, where opening them makes the bridge
// stream the headphones or the microphone over the radio.
#pragma once

#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace pad2link::ui {

class AudioCheck {
public:
    struct State {
        bool headphones = false;          // Windows shows the controller's headphones
        bool microphone_device = false;   // and its microphone
        int playing = -1;                 // the tone: -1 none, 0 starting, 1 left, 2 right
        bool microphone_open = false;
        float level = 0;                  // the microphone's peak, 0..1, falling slowly
        std::optional<float> volume;      // the headphones' Windows volume, 0..1
        std::string error;                // the last failure, empty if none
    };

    AudioCheck();
    ~AudioCheck();
    AudioCheck(const AudioCheck&) = delete;
    AudioCheck& operator=(const AudioCheck&) = delete;

    // The page shows: call it every frame. Half a second without it, the microphone closes and
    // nothing is polled any more.
    void keep_alive();
    void play_tone();  // about two seconds
    void set_microphone(bool on);
    void set_volume(float volume);  // 0..1
    [[nodiscard]] State state() const;

private:
    void run();

    using Clock = std::chrono::steady_clock;
    mutable std::mutex mutex_;
    State state_;
    Clock::time_point alive_{};
    bool tone_request_ = false;
    bool microphone_wanted_ = false;
    std::optional<float> volume_request_;
    std::atomic<bool> stopping_{false};
    std::thread thread_;
};

}  // namespace pad2link::ui
