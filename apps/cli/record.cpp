// pad2link-cli record --device NAME: diagnostics of a Windows microphone (WASAPI shared capture),
// for instance the virtual controller's "Micro (Switch 2 Pro Controller)": prints the level every
// half second and how many samples Windows delivered, and optionally writes a WAV file.
#include "record.hpp"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "stop.hpp"

namespace pad2link::cli {

namespace {

using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

constexpr PROPERTYKEY kFriendlyName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}},
                                       14};

std::wstring widen(std::string_view text) {
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
    return out;
}

std::string narrow(const wchar_t* text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(std::max(size - 1, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
    return out;
}

std::wstring lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return s;
}

// The first active capture endpoint whose name contains `wanted` (case-insensitive).
ComPtr<IMMDevice> find_microphone(IMMDeviceEnumerator& enumerator, const std::wstring& wanted, std::string& name) {
    ComPtr<IMMDeviceCollection> devices;
    if (FAILED(enumerator.EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &devices))) {
        return nullptr;
    }
    UINT count = 0;
    devices->GetCount(&count);
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        ComPtr<IPropertyStore> properties;
        PROPVARIANT value;
        PropVariantInit(&value);
        if (SUCCEEDED(devices->Item(i, &device)) && SUCCEEDED(device->OpenPropertyStore(STGM_READ, &properties)) &&
            SUCCEEDED(properties->GetValue(kFriendlyName, &value)) && value.vt == VT_LPWSTR) {
            const std::wstring text = value.pwszVal;
            std::printf("Microphone   %s\n", narrow(text.c_str()).c_str());
            if (lower(text).find(lower(wanted)) != std::wstring::npos && name.empty()) {
                name = narrow(text.c_str());
                PropVariantClear(&value);
                return device;
            }
        }
        PropVariantClear(&value);
    }
    return nullptr;
}

void write_wav(const std::string& path, const std::vector<std::int16_t>& samples, unsigned channels, unsigned rate) {
    std::ofstream out(path, std::ios::binary);
    const auto u32 = [&out](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    const auto u16 = [&out](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    const auto bytes = static_cast<std::uint32_t>(samples.size() * 2);
    out.write("RIFF", 4);
    u32(36 + bytes);
    out.write("WAVEfmt ", 8);
    u32(16);
    u16(1);
    u16(static_cast<std::uint16_t>(channels));
    u32(rate);
    u32(rate * channels * 2);
    u16(static_cast<std::uint16_t>(channels * 2));
    u16(16);
    out.write("data", 4);
    u32(bytes);
    out.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(bytes));
}

}  // namespace

int cmd_record(int argc, char** argv) {
    std::wstring wanted = L"Switch 2 Pro Controller";
    double seconds = 10;
    std::string out_path;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--device" && i + 1 < argc) {
            wanted = widen(argv[++i]);
        } else if (arg == "--seconds" && i + 1 < argc) {
            seconds = std::atof(argv[++i]);
        } else if (arg == "--out" && i + 1 < argc) {
            out_path = argv[++i];
        } else {
            std::fprintf(stderr, "Usage: pad2link-cli record [--device NAME] [--seconds N] [--out FILE.wav]\n");
            return 2;
        }
    }
    install_stop_requests();
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator)))) {
        std::fprintf(stderr, "error: no audio device enumerator\n");
        return 1;
    }
    std::string name;
    auto device = find_microphone(*enumerator.Get(), wanted, name);
    if (!device) {
        std::fprintf(stderr, "error: no active microphone whose name contains the given text\n");
        return 1;
    }
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    WAVEFORMATEX* format = nullptr;
    HRESULT hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf()));
    if (SUCCEEDED(hr)) {
        hr = client->GetMixFormat(&format);
    }
    if (SUCCEEDED(hr)) {
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1'000'000, 0, format, nullptr);
    }
    if (SUCCEEDED(hr)) {
        hr = client->GetService(IID_PPV_ARGS(&capture));
    }
    if (SUCCEEDED(hr)) {
        hr = client->Start();
    }
    if (FAILED(hr)) {
        std::fprintf(stderr, "error: cannot record from %s (0x%08lX)\n", name.c_str(), static_cast<unsigned long>(hr));
        return 1;
    }
    const unsigned channels = format->nChannels, rate = format->nSamplesPerSec, bits = format->wBitsPerSample;
    const bool is_float = bits == 32 && (format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
                                         (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
                                          reinterpret_cast<WAVEFORMATEXTENSIBLE*>(format)->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT));
    std::printf("Recording    %s: %u Hz, %u channel(s), %u bits%s, %.0f s (Enter stops)\n", name.c_str(), rate, channels, bits,
                is_float ? " float" : "", seconds);
    std::fflush(stdout);

    std::vector<std::int16_t> all;
    std::uint64_t frames = 0, silent_buffers = 0, discontinuities = 0, window_frames = 0;
    // Timestamps that Windows attaches to each buffer (what Media Foundation records with): the
    // device position should follow the delivered frames, and the QPC time should follow both.
    std::uint64_t first_qpc = 0, position_gaps = 0, time_jumps = 0;
    double worst_time_error_ms = 0;
    bool have_first = false;
    double window_sum = 0, window_peak = 0;
    const auto start = Clock::now();
    auto next_line = start + std::chrono::milliseconds(500);
    while (!stop_requested() && Clock::now() - start < std::chrono::duration<double>(seconds)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        UINT32 waiting = 0;
        while (SUCCEEDED(capture->GetNextPacketSize(&waiting)) && waiting > 0) {
            BYTE* data = nullptr;
            UINT32 count = 0;
            DWORD flags = 0;
            UINT64 device_position = 0, qpc_position = 0;  // frames, 100 ns units
            if (FAILED(capture->GetBuffer(&data, &count, &flags, &device_position, &qpc_position))) {
                break;
            }
            if (!have_first) {
                have_first = true;
                first_qpc = qpc_position - frames * 10'000'000ULL / rate;
                std::printf("Timestamps   first buffer: device position %llu, %u frames\n",
                            static_cast<unsigned long long>(device_position), count);
            } else {
                position_gaps += device_position != frames ? 1 : 0;
                const double expected_ms = static_cast<double>(frames) * 1000.0 / rate;
                const double actual_ms = static_cast<double>(qpc_position - first_qpc) / 10'000.0;
                const double error = actual_ms - expected_ms;
                worst_time_error_ms = std::max(worst_time_error_ms, std::abs(error));
                if (std::abs(error) > 5.0 && time_jumps++ < 5) {
                    std::printf("Timestamps   at %.1f ms of audio: QPC says %.1f ms (%+.1f), device position %llu (frames %llu)\n",
                                expected_ms, actual_ms, error, static_cast<unsigned long long>(device_position),
                                static_cast<unsigned long long>(frames));
                }
            }
            silent_buffers += (flags & AUDCLNT_BUFFERFLAGS_SILENT) ? 1 : 0;
            discontinuities += (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) ? 1 : 0;
            for (UINT32 f = 0; f < count; ++f) {
                for (unsigned c = 0; c < channels; ++c) {
                    double v = 0;
                    if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                        if (is_float) {
                            float x = 0;
                            std::memcpy(&x, data + (f * channels + c) * 4, 4);
                            v = x;
                        } else if (bits == 16) {
                            std::int16_t x = 0;
                            std::memcpy(&x, data + (f * channels + c) * 2, 2);
                            v = x / 32768.0;
                        }
                    }
                    if (c == 0) {
                        window_sum += v * v;
                        window_peak = std::max(window_peak, std::abs(v));
                    }
                    all.push_back(static_cast<std::int16_t>(std::lrint(std::clamp(v, -1.0, 1.0) * 32767)));
                }
            }
            frames += count;
            window_frames += count;
            capture->ReleaseBuffer(count);
        }
        if (Clock::now() >= next_line) {
            const double rms = window_frames ? std::sqrt(window_sum / static_cast<double>(window_frames)) : 0;
            std::printf("%6.1f s     %6llu frames in 0.5 s, level %6.1f dB, peak %6.1f dB | total %llu frames (%.2f s), "
                        "silent buffers %llu, discontinuities %llu\n",
                        std::chrono::duration<double>(Clock::now() - start).count(), static_cast<unsigned long long>(window_frames),
                        rms > 0 ? 20 * std::log10(rms) : -120.0, window_peak > 0 ? 20 * std::log10(window_peak) : -120.0,
                        static_cast<unsigned long long>(frames), static_cast<double>(frames) / rate,
                        static_cast<unsigned long long>(silent_buffers), static_cast<unsigned long long>(discontinuities));
            std::fflush(stdout);
            window_frames = 0;
            window_sum = window_peak = 0;
            next_line += std::chrono::milliseconds(500);
        }
    }
    client->Stop();
    std::printf("Timestamps   device position gaps %llu, QPC off by more than 5 ms %llu times, worst %.1f ms\n",
                static_cast<unsigned long long>(position_gaps), static_cast<unsigned long long>(time_jumps),
                worst_time_error_ms);
    if (!out_path.empty()) {
        write_wav(out_path, all, channels, rate);
        std::printf("Saved        %s\n", out_path.c_str());
    }
    CoTaskMemFree(format);
    return 0;
}

}  // namespace pad2link::cli
