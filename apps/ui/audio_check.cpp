#include "audio_check.hpp"

// clang-format off
#include <windows.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <wrl/client.h>
// clang-format on

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>

#include "pad2link/audio_win/default_devices.hpp"

namespace pad2link::ui {

namespace {

using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr REFERENCE_TIME kBufferDuration = 1'000'000;  // 100 ms, in 100 ns units
constexpr double kPi = 3.14159265358979323846;

// The tone, in seconds: a lead-in (over Bluetooth the bridge starts the controller's headset
// first), the left side, a gap, the right side, a tail.
constexpr double kLead = 0.35, kSide = 0.7, kGap = 0.3, kTail = 0.15;
constexpr double kToneSeconds = kLead + 2 * kSide + kGap + kTail;
constexpr double kAmplitude = 0.25;  // -12 dBFS

enum class Sample { Float32, Int16, Int32, Unsupported };

Sample sample_type(const WAVEFORMATEX& format) {
    WORD tag = format.wFormatTag;
    if (tag == WAVE_FORMAT_EXTENSIBLE && format.cbSize >= 22) {
        tag = static_cast<WORD>(reinterpret_cast<const WAVEFORMATEXTENSIBLE&>(format).SubFormat.Data1);
    }
    if (tag == WAVE_FORMAT_IEEE_FLOAT && format.wBitsPerSample == 32) {
        return Sample::Float32;
    }
    if (tag == WAVE_FORMAT_PCM && format.wBitsPerSample == 16) {
        return Sample::Int16;
    }
    if (tag == WAVE_FORMAT_PCM && format.wBitsPerSample == 32) {
        return Sample::Int32;
    }
    return Sample::Unsupported;
}

std::string failure(const char* what, HRESULT hr) {
    char text[128];
    std::snprintf(text, sizeof(text), "%s (0x%08lX)", what, static_cast<unsigned long>(hr));
    return text;
}

ComPtr<IMMDevice> find_device(const std::wstring& id) {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator)))) {
        (void)enumerator->GetDevice(id.c_str(), &device);
    }
    return device;
}

// A shared-mode stream on an endpoint, in its mix format.
class Stream {
public:
    Stream() = default;
    Stream(const Stream&) = delete;
    Stream& operator=(const Stream&) = delete;
    ~Stream() {
        if (client_) {
            client_->Stop();
        }
        if (format_ != nullptr) {
            CoTaskMemFree(format_);
        }
    }

    HRESULT open(const std::wstring& id) {
        const auto device = find_device(id);
        if (!device) {
            return E_NOTFOUND;
        }
        HRESULT hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                      reinterpret_cast<void**>(client_.GetAddressOf()));
        if (SUCCEEDED(hr)) {
            hr = client_->GetMixFormat(&format_);
        }
        if (SUCCEEDED(hr)) {
            type_ = sample_type(*format_);
            hr = type_ == Sample::Unsupported ? AUDCLNT_E_UNSUPPORTED_FORMAT : S_OK;
        }
        if (SUCCEEDED(hr)) {
            hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, kBufferDuration, 0, format_, nullptr);
        }
        if (SUCCEEDED(hr)) {
            hr = client_->GetBufferSize(&frames_);
        }
        return hr;
    }

    IAudioClient& client() { return *client_.Get(); }
    [[nodiscard]] Sample type() const { return type_; }
    [[nodiscard]] unsigned channels() const { return format_->nChannels; }
    [[nodiscard]] double rate() const { return format_->nSamplesPerSec; }
    [[nodiscard]] UINT32 frames() const { return frames_; }

private:
    ComPtr<IAudioClient> client_;
    WAVEFORMATEX* format_ = nullptr;
    Sample type_ = Sample::Unsupported;
    UINT32 frames_ = 0;
};

// The test tone: 440 Hz on the left, then 660 Hz on the right (both on a mono device).
class Tone {
public:
    HRESULT start(const std::wstring& id) {
        HRESULT hr = stream_.open(id);
        if (SUCCEEDED(hr)) {
            hr = stream_.client().GetService(IID_PPV_ARGS(&render_));
        }
        if (SUCCEEDED(hr)) {
            total_ = static_cast<std::size_t>(kToneSeconds * stream_.rate());
            hr = fill();
        }
        if (SUCCEEDED(hr)) {
            hr = stream_.client().Start();
        }
        return hr;
    }

    // Keeps the buffer full; false once the tone has been played, or on failure (`hr`).
    bool tick(HRESULT& hr) {
        hr = fill();
        UINT32 padding = 0;
        if (SUCCEEDED(hr)) {
            hr = stream_.client().GetCurrentPadding(&padding);
        }
        played_ = position_ - std::min<std::size_t>(position_, padding);
        return SUCCEEDED(hr) && !(position_ >= total_ && padding == 0);
    }

    // 0 starting, 1 left, 2 right (then 0 again for the tail).
    [[nodiscard]] int side() const {
        const double t = static_cast<double>(played_) / stream_.rate();
        return t >= kLead && t < kLead + kSide ? 1 : t >= kLead + kSide + kGap && t < kLead + 2 * kSide + kGap ? 2 : 0;
    }

private:
    HRESULT fill() {
        UINT32 padding = 0;
        HRESULT hr = stream_.client().GetCurrentPadding(&padding);
        if (FAILED(hr)) {
            return hr;
        }
        const auto count = static_cast<UINT32>(std::min<std::size_t>(stream_.frames() - padding, total_ - position_));
        if (count == 0) {
            return S_OK;
        }
        BYTE* data = nullptr;
        hr = render_->GetBuffer(count, &data);
        if (FAILED(hr)) {
            return hr;
        }
        const unsigned channels = stream_.channels();
        for (UINT32 frame = 0; frame < count; ++frame) {
            for (unsigned channel = 0; channel < channels; ++channel) {
                const double v = value(position_ + frame, channel, channels);
                const std::size_t index = static_cast<std::size_t>(frame) * channels + channel;
                switch (stream_.type()) {
                case Sample::Float32: {
                    const auto f = static_cast<float>(v);
                    std::memcpy(data + index * 4, &f, 4);
                    break;
                }
                case Sample::Int16: {
                    const auto s = static_cast<std::int16_t>(std::lround(v * 32767.0));
                    std::memcpy(data + index * 2, &s, 2);
                    break;
                }
                case Sample::Int32: {
                    const auto s = static_cast<std::int32_t>(std::llround(v * 2147483647.0));
                    std::memcpy(data + index * 4, &s, 4);
                    break;
                }
                case Sample::Unsupported:
                    break;
                }
            }
        }
        position_ += count;
        return render_->ReleaseBuffer(count, 0);
    }

    [[nodiscard]] double value(std::size_t frame, unsigned channel, unsigned channels) const {
        const double t = static_cast<double>(frame) / stream_.rate();
        const double right_start = kLead + kSide + kGap;
        const bool left = t >= kLead && t < kLead + kSide;
        const bool right = t >= right_start && t < right_start + kSide;
        if (!left && !right) {
            return 0;
        }
        if (channel != (channels >= 2 && right ? 1u : 0u)) {
            return 0;
        }
        const double local = t - (left ? kLead : right_start);
        const double fade = std::min({1.0, local / 0.02, (kSide - local) / 0.02});  // no clicks
        return kAmplitude * fade * std::sin(2 * kPi * (left ? 440.0 : 660.0) * local);
    }

    Stream stream_;
    ComPtr<IAudioRenderClient> render_;
    std::size_t total_ = 0, position_ = 0, played_ = 0;
};

// The microphone, read for its peak.
class Microphone {
public:
    HRESULT open(const std::wstring& id) {
        HRESULT hr = stream_.open(id);
        if (SUCCEEDED(hr)) {
            hr = stream_.client().GetService(IID_PPV_ARGS(&capture_));
        }
        if (SUCCEEDED(hr)) {
            hr = stream_.client().Start();
        }
        return hr;
    }

    // The highest sample since the last call, 0..1.
    HRESULT read(float& peak) {
        peak = 0;
        UINT32 packet = 0;
        HRESULT hr = capture_->GetNextPacketSize(&packet);
        while (SUCCEEDED(hr) && packet != 0) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            hr = capture_->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (FAILED(hr)) {
                break;
            }
            if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) == 0) {
                const std::size_t samples = static_cast<std::size_t>(frames) * stream_.channels();
                for (std::size_t i = 0; i < samples; ++i) {
                    peak = std::max(peak, sample(data, i));
                }
            }
            hr = capture_->ReleaseBuffer(frames);
            if (SUCCEEDED(hr)) {
                hr = capture_->GetNextPacketSize(&packet);
            }
        }
        return hr;
    }

private:
    [[nodiscard]] float sample(const BYTE* data, std::size_t index) const {
        switch (stream_.type()) {
        case Sample::Float32: {
            float v = 0;
            std::memcpy(&v, data + index * 4, 4);
            return std::min(1.0f, std::fabs(v));
        }
        case Sample::Int16: {
            std::int16_t v = 0;
            std::memcpy(&v, data + index * 2, 2);
            return static_cast<float>(std::abs(static_cast<int>(v))) / 32768.0f;
        }
        case Sample::Int32: {
            std::int32_t v = 0;
            std::memcpy(&v, data + index * 4, 4);
            return static_cast<float>(std::fabs(static_cast<double>(v)) / 2147483648.0);
        }
        case Sample::Unsupported:
            break;
        }
        return 0;
    }

    Stream stream_;
    ComPtr<IAudioCaptureClient> capture_;
};

}  // namespace

AudioCheck::AudioCheck() : thread_([this] { run(); }) {}

AudioCheck::~AudioCheck() {
    stopping_ = true;
    if (thread_.joinable()) {
        thread_.join();
    }
}

void AudioCheck::keep_alive() {
    std::lock_guard lock(mutex_);
    alive_ = Clock::now();
}

void AudioCheck::play_tone() {
    std::lock_guard lock(mutex_);
    tone_request_ = true;
}

void AudioCheck::set_microphone(bool on) {
    std::lock_guard lock(mutex_);
    microphone_wanted_ = on;
}

void AudioCheck::set_volume(float volume) {
    std::lock_guard lock(mutex_);
    volume_request_ = std::clamp(volume, 0.0f, 1.0f);
    state_.volume = volume_request_;  // shown at once
}

AudioCheck::State AudioCheck::state() const {
    std::lock_guard lock(mutex_);
    return state_;
}

void AudioCheck::run() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    {
        audio_win::ControllerEndpoints endpoints;
        ComPtr<IAudioEndpointVolume> volume;
        std::unique_ptr<Tone> tone;
        std::unique_ptr<Microphone> microphone;
        float level = 0;
        auto next_refresh = Clock::now();
        auto last = Clock::now();
        while (!stopping_) {
            std::this_thread::sleep_for(10ms);
            const auto now = Clock::now();
            const float dt = std::chrono::duration<float>(now - last).count();
            last = now;
            bool alive = false, tone_request = false, microphone_wanted = false;
            std::optional<float> volume_request;
            {
                std::lock_guard lock(mutex_);
                alive = now - alive_ < 500ms;
                tone_request = std::exchange(tone_request_, false);
                microphone_wanted = microphone_wanted_ && alive;
                if (!alive) {
                    microphone_wanted_ = false;  // closed with the page
                }
                volume_request = std::exchange(volume_request_, std::nullopt);
            }
            std::string error;
            bool started = false;  // a check began: the previous failure no longer applies

            // The controller's endpoints and the headphones' volume, once a second.
            if (alive && now >= next_refresh) {
                next_refresh = now + 1s;
                const auto found = audio_win::find_controller_endpoints();
                if (found.headphones != endpoints.headphones) {
                    volume.Reset();
                    if (!found.headphones.empty()) {
                        if (const auto device = find_device(found.headphones)) {
                            (void)device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                                   reinterpret_cast<void**>(volume.GetAddressOf()));
                        }
                    }
                }
                if (found.microphone != endpoints.microphone) {
                    microphone.reset();
                }
                endpoints = found;
            }
            if (volume_request && volume) {
                (void)volume->SetMasterVolumeLevelScalar(*volume_request, nullptr);
            }

            if (tone_request && !tone && !endpoints.headphones.empty()) {
                tone = std::make_unique<Tone>();
                if (const HRESULT hr = tone->start(endpoints.headphones); FAILED(hr)) {
                    error = failure("Windows did not open the controller's headphones", hr);
                    tone.reset();
                } else {
                    started = true;
                }
            }
            if (tone) {
                HRESULT hr = S_OK;
                if (!tone->tick(hr)) {
                    if (FAILED(hr)) {
                        error = failure("the tone stopped", hr);
                    }
                    tone.reset();
                }
            }

            if (microphone_wanted && !microphone && !endpoints.microphone.empty()) {
                microphone = std::make_unique<Microphone>();
                if (const HRESULT hr = microphone->open(endpoints.microphone); FAILED(hr)) {
                    error = failure("Windows did not open the controller's microphone", hr);
                    microphone.reset();
                    std::lock_guard lock(mutex_);
                    microphone_wanted_ = false;
                } else {
                    started = true;
                }
            } else if (!microphone_wanted && microphone) {
                microphone.reset();
            }
            if (microphone) {
                float peak = 0;
                if (const HRESULT hr = microphone->read(peak); FAILED(hr)) {
                    error = failure("the microphone stopped", hr);
                    microphone.reset();
                }
                level = std::max(peak, level - dt * 0.6f);  // a falling meter
            } else {
                level = 0;
            }

            float current_volume = 0;
            const bool has_volume = alive && volume && SUCCEEDED(volume->GetMasterVolumeLevelScalar(&current_volume));
            std::lock_guard lock(mutex_);
            state_.headphones = !endpoints.headphones.empty();
            state_.microphone_device = !endpoints.microphone.empty();
            state_.playing = tone ? tone->side() : -1;
            state_.microphone_open = microphone != nullptr;
            state_.level = level;
            if (!volume_request_) {  // a newer request stays shown
                state_.volume = has_volume ? std::optional(current_volume) : std::nullopt;
            }
            if (!error.empty()) {
                state_.error = error;
            } else if (started) {
                state_.error.clear();
            }
        }
    }
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
}

}  // namespace pad2link::ui
