#include "pad2link/audio_win/loopback_capture.hpp"

// clang-format off
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <propsys.h>
#include <wrl/client.h>
// clang-format on

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

#include "pad2link/protocol/headset_audio.hpp"

namespace pad2link::audio_win {

namespace proto = pad2link::protocol;
using Microsoft::WRL::ComPtr;

namespace {

constexpr std::size_t kFrame = proto::kHeadsetOutFrameSamples;       // stereo pairs per 20 ms
constexpr std::size_t kCapacity = proto::kHeadsetOutSampleRate;      // pairs: 1 s
constexpr REFERENCE_TIME kBufferDuration = 1'000'000;                // 100 ms, in 100 ns units
constexpr DWORD kPollMs = 5;

// PKEY_Device_FriendlyName (functiondiscoverykeys_devpkey.h), spelled out to avoid INITGUID.
constexpr PROPERTYKEY kFriendlyName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}},
                                       14};
// KSDATAFORMAT_SUBTYPE_IEEE_FLOAT (ksmedia.h).
constexpr GUID kSubtypeFloat = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};

enum class SampleType { Float32, Int16, Int32, Unsupported };

SampleType sample_type(const WAVEFORMATEX& format) {
    WORD tag = format.wFormatTag;
    if (tag == WAVE_FORMAT_EXTENSIBLE && format.cbSize >= 22) {
        tag = static_cast<WORD>(reinterpret_cast<const WAVEFORMATEXTENSIBLE&>(format).SubFormat.Data1);
    }
    if (tag == WAVE_FORMAT_IEEE_FLOAT && format.wBitsPerSample == 32) {
        return SampleType::Float32;
    }
    if (tag == WAVE_FORMAT_PCM && format.wBitsPerSample == 16) {
        return SampleType::Int16;
    }
    if (tag == WAVE_FORMAT_PCM && format.wBitsPerSample == 32) {
        return SampleType::Int32;
    }
    return SampleType::Unsupported;
}

std::int16_t to_int16(const BYTE* data, SampleType type, std::size_t index) {
    switch (type) {
    case SampleType::Float32: {
        float v = 0;
        std::memcpy(&v, data + index * 4, sizeof(v));
        return static_cast<std::int16_t>(std::lrintf(std::clamp(v, -1.0f, 1.0f) * 32767.0f));
    }
    case SampleType::Int16: {
        std::int16_t v = 0;
        std::memcpy(&v, data + index * 2, sizeof(v));
        return v;
    }
    case SampleType::Int32: {
        std::int32_t v = 0;
        std::memcpy(&v, data + index * 4, sizeof(v));
        return static_cast<std::int16_t>(v >> 16);
    }
    case SampleType::Unsupported:
        break;
    }
    return 0;
}

std::string narrow(const wchar_t* text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) {
        return {};
    }
    std::string out(static_cast<std::size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
    return out;
}

std::string failure(const char* what, HRESULT hr) {
    char text[160];
    std::snprintf(text, sizeof(text), "%s failed (0x%08lX)", what, static_cast<unsigned long>(hr));
    return text;
}

}  // namespace

struct LoopbackCapture::Impl {
    std::thread thread;
    HANDLE stop_event = nullptr;
    std::atomic<bool> failed{false};
    std::string description;

    mutable std::mutex mutex;
    std::vector<std::int16_t> ring = std::vector<std::int16_t>(kCapacity * 2);
    std::size_t head = 0;   // first pair
    std::size_t count = 0;  // pairs
    bool playing = false;
    std::uint64_t underruns = 0, dropped = 0;  // dropped in pairs

    // The FIFO, under `mutex`. A full FIFO drops its oldest audio.
    void push(const std::int16_t* pairs, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) {
            if (count == kCapacity) {
                head = (head + 1) % kCapacity;
                --count;
                ++dropped;
            }
            const std::size_t tail = (head + count) % kCapacity;
            ring[tail * 2] = pairs[i * 2];
            ring[tail * 2 + 1] = pairs[i * 2 + 1];
            ++count;
        }
    }
    void pop(std::int16_t* out, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) {
            out[i * 2] = ring[head * 2];
            out[i * 2 + 1] = ring[head * 2 + 1];
            head = (head + 1) % kCapacity;
        }
        count -= n;
    }
    void discard(std::size_t n) {
        head = (head + n) % kCapacity;
        count -= n;
        dropped += n;
    }

    void run(std::promise<std::string> ready);
};

void LoopbackCapture::Impl::run(std::promise<std::string> ready) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::string error;
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    WAVEFORMATEX* mix = nullptr;
    SampleType type = SampleType::Unsupported;
    unsigned channels = 0;

    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
    if (FAILED(hr)) {
        error = failure("MMDeviceEnumerator", hr);
    } else if (FAILED(hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device))) {
        error = failure("no default playback device: GetDefaultAudioEndpoint", hr);
    } else if (FAILED(hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                            reinterpret_cast<void**>(client.GetAddressOf())))) {
        error = failure("IMMDevice::Activate", hr);
    } else if (FAILED(hr = client->GetMixFormat(&mix))) {
        error = failure("IAudioClient::GetMixFormat", hr);
    }
    if (error.empty()) {
        ComPtr<IPropertyStore> properties;
        PROPVARIANT name;
        PropVariantInit(&name);
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &properties)) &&
            SUCCEEDED(properties->GetValue(kFriendlyName, &name)) && name.vt == VT_LPWSTR) {
            description = narrow(name.pwszVal);
        }
        PropVariantClear(&name);

        type = sample_type(*mix);
        channels = mix->nChannels;
        DWORD flags = AUDCLNT_STREAMFLAGS_LOOPBACK;
        WAVEFORMATEXTENSIBLE wanted{};
        const WAVEFORMATEX* format = mix;
        if (mix->nSamplesPerSec != proto::kHeadsetOutSampleRate || type == SampleType::Unsupported) {
            // Let Windows convert to 48 kHz float, same channels.
            wanted.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
            wanted.Format.nChannels = mix->nChannels;
            wanted.Format.nSamplesPerSec = proto::kHeadsetOutSampleRate;
            wanted.Format.wBitsPerSample = 32;
            wanted.Format.nBlockAlign = static_cast<WORD>(mix->nChannels * 4);
            wanted.Format.nAvgBytesPerSec = proto::kHeadsetOutSampleRate * wanted.Format.nBlockAlign;
            wanted.Format.cbSize = 22;
            wanted.Samples.wValidBitsPerSample = 32;
            wanted.dwChannelMask = mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE
                                       ? reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(mix)->dwChannelMask
                                       : (mix->nChannels == 1 ? SPEAKER_FRONT_CENTER : SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
            wanted.SubFormat = kSubtypeFloat;
            format = &wanted.Format;
            type = SampleType::Float32;
            flags |= AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        }
        description += " (" + std::to_string(mix->nSamplesPerSec) + " Hz, " + std::to_string(channels) + " channel(s)" +
                       (format != mix ? ", converted to 48000 Hz by Windows" : "") +
                       (channels > 2 ? ", first 2 channels kept" : "") + ")";
        if (FAILED(hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, kBufferDuration, 0, format, nullptr))) {
            error = failure("IAudioClient::Initialize (loopback)", hr);
        } else if (FAILED(hr = client->GetService(IID_PPV_ARGS(&capture)))) {
            error = failure("IAudioClient::GetService", hr);
        } else if (FAILED(hr = client->Start())) {
            error = failure("IAudioClient::Start", hr);
        }
    }
    if (mix) {
        CoTaskMemFree(mix);
    }
    if (!error.empty() || channels == 0) {
        ready.set_value(error.empty() ? "the playback device has no channel" : error);
        capture.Reset();
        client.Reset();
        device.Reset();
        enumerator.Reset();
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
        return;
    }
    ready.set_value({});

    std::vector<std::int16_t> pairs;
    while (WaitForSingleObject(stop_event, kPollMs) == WAIT_TIMEOUT) {
        UINT32 waiting = 0;
        while (SUCCEEDED(hr = capture->GetNextPacketSize(&waiting)) && waiting > 0) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD buffer_flags = 0;
            if (FAILED(hr = capture->GetBuffer(&data, &frames, &buffer_flags, nullptr, nullptr))) {
                break;
            }
            pairs.resize(static_cast<std::size_t>(frames) * 2);
            const bool silent = (buffer_flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            for (std::size_t f = 0; f < frames; ++f) {
                for (unsigned c = 0; c < 2; ++c) {
                    const unsigned source = std::min(c, channels - 1);  // mono: on both sides
                    pairs[f * 2 + c] = silent ? std::int16_t{0} : to_int16(data, type, f * channels + source);
                }
            }
            capture->ReleaseBuffer(frames);
            std::lock_guard lock(mutex);
            push(pairs.data(), frames);
        }
        if (FAILED(hr)) {
            failed = true;  // e.g. AUDCLNT_E_DEVICE_INVALIDATED
            break;
        }
    }
    client->Stop();
    capture.Reset();
    client.Reset();
    device.Reset();
    enumerator.Reset();
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
}

LoopbackCapture::LoopbackCapture() : impl_(std::make_unique<Impl>()) {}

LoopbackCapture::~LoopbackCapture() { stop(); }

bool LoopbackCapture::start(std::string& error) {
    auto& d = *impl_;
    if (d.thread.joinable()) {
        error = "the capture is already running";
        return false;
    }
    d.failed = false;
    d.stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!d.stop_event) {
        error = "CreateEvent failed";
        return false;
    }
    std::promise<std::string> ready;
    auto result = ready.get_future();
    d.thread = std::thread([&d, p = std::move(ready)]() mutable { d.run(std::move(p)); });
    error = result.get();
    if (!error.empty()) {
        d.thread.join();
        CloseHandle(d.stop_event);
        d.stop_event = nullptr;
        return false;
    }
    return true;
}

void LoopbackCapture::stop() {
    auto& d = *impl_;
    if (d.thread.joinable()) {
        SetEvent(d.stop_event);
        d.thread.join();
    }
    if (d.stop_event) {
        CloseHandle(d.stop_event);
        d.stop_event = nullptr;
    }
}

std::string LoopbackCapture::description() const { return impl_->description; }

bool LoopbackCapture::failed() const { return impl_->failed; }

bool LoopbackCapture::read_frame(std::int16_t* out) {
    auto& d = *impl_;
    std::lock_guard lock(d.mutex);
    if (!d.playing) {
        if (d.count < kStartFrames * kFrame) {
            return false;
        }
        d.playing = true;
    }
    if (d.count < kFrame) {
        d.playing = false;
        ++d.underruns;
        return false;
    }
    if (d.count > kMaxFrames * kFrame) {
        d.discard(d.count - kTargetFrames * kFrame);
    }
    d.pop(out, kFrame);
    return true;
}

void LoopbackCapture::clear() {
    auto& d = *impl_;
    std::lock_guard lock(d.mutex);
    d.head = 0;
    d.count = 0;
    d.playing = false;
    d.underruns = 0;
    d.dropped = 0;
}

double LoopbackCapture::buffered_ms() const {
    std::lock_guard lock(impl_->mutex);
    return static_cast<double>(impl_->count) * 1000.0 / proto::kHeadsetOutSampleRate;
}

std::uint64_t LoopbackCapture::underruns() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->underruns;
}

std::uint64_t LoopbackCapture::dropped_ms() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->dropped * 1000 / proto::kHeadsetOutSampleRate;
}

}  // namespace pad2link::audio_win
