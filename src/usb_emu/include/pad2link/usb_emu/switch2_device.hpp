// Model of the Switch 2 Pro Controller as a USB device, cloned from the real one (firmware
// 2.1.11): descriptors, standard/HID/MS OS/audio class control requests, and the endpoints.
//   0x81 interrupt IN   input reports (0x05 / 0x09, report ID first)
//   0x01 interrupt OUT  output report 0x02 (rumble)
//   0x02 bulk OUT       commands (Steam/SDL initialisation, LEDs, ...)
//   0x82 bulk IN        command responses
//   0x03 isochronous OUT  headphones: 48 kHz 16-bit stereo PCM, 192 bytes per ms (interface 3 alt 1)
//   0x83 isochronous IN   microphone: same format (interface 4 alt 1)
// A source (the Bluetooth bridge, or a fake one for tests) feeds input reports, responses and
// microphone audio, and receives commands, rumble and headphone audio. Thread-safe. Portable:
// no OS headers.
#pragma once

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <vector>

#include "pad2link/protocol/bytes.hpp"
#include "pad2link/usb_emu/latency.hpp"
#include "pad2link/usb_emu/usbip.hpp"

namespace pad2link::usb_emu {

struct ControlResult {
    bool stall = false;
    std::vector<std::uint8_t> data;  // IN data (already truncated to wLength)
};

enum class AudioStream { Headphones, Microphone };

// Mute and volume set by the host on a feature unit (USB audio class 1), with the unit's range.
struct AudioLevel {
    bool mute = false;
    std::int16_t volume = 0;  // 1/256 dB
    std::int16_t volume_min = 0;
    std::int16_t volume_max = 0;

    [[nodiscard]] double volume_db() const noexcept { return volume / 256.0; }

    // Linear gain for software volume. The top of the range is full level: Windows asks for the
    // maximum (+39 dB on this controller) at 100 %, which cannot be a real +39 dB gain.
    [[nodiscard]] double gain() const noexcept {
        return mute ? 0.0 : std::pow(10.0, (volume - volume_max) / 256.0 / 20.0);
    }
};

class Switch2Device {
public:
    using Bytes = std::vector<std::uint8_t>;
    using HostDataHandler = std::function<void(protocol::ByteSpan)>;
    using DataReadyHandler = std::function<void(std::uint32_t endpoint)>;

    // MS OS 1.0 extended property advertised for interface 1: the device interface GUID that
    // WinUSB registers and libusb (SDL) looks up. Same value as the real controller's.
    static constexpr const char* kDeviceInterfaceGuid = "{6F13725E-EF0E-4FD3-AE5F-B2DE989EC825}";
    static constexpr std::size_t kMaxQueuedReports = 2;  // newest wins: no latency build-up
    static constexpr std::uint32_t kAudioEndpoint = 3;    // 0x03 OUT headphones, 0x83 IN microphone
    static constexpr std::size_t kAudioBytesPerMs = 192;  // 48 samples x 2 channels x 16 bits
    static constexpr std::size_t kMaxQueuedMicrophone = 100 * kAudioBytesPerMs;  // 100 ms
    // The microphone arrives in 20 ms blocks: playback starts with 40 ms queued (jitter).
    static constexpr std::size_t kMicrophoneStartBytes = 40 * kAudioBytesPerMs;

    using AudioStreamHandler = std::function<void(AudioStream, bool active)>;

    Switch2Device();

    [[nodiscard]] const ExportedDevice& exported() const noexcept { return exported_; }

    // EP0. `out_data` is the data stage of a host-to-device request.
    [[nodiscard]] ControlResult control(const SetupPacket& setup, protocol::ByteSpan out_data);

    // Host to device data on endpoint 1 (output report), 2 (command) or 3 (headphone PCM of one
    // isochronous packet).
    void out_transfer(std::uint32_t endpoint, protocol::ByteSpan data);

    // Device to host data for endpoint 1 (one report) or 2 (up to max_length response bytes),
    // or nullopt when nothing is queued.
    [[nodiscard]] std::optional<Bytes> take_in(std::uint32_t endpoint, std::size_t max_length);

    // One isochronous IN packet of the microphone: `length` bytes of queued PCM, or silence (an
    // isochronous endpoint always answers) until kMicrophoneStartBytes are queued again.
    [[nodiscard]] Bytes take_microphone_packet(std::size_t length);

    [[nodiscard]] bool audio_active(AudioStream stream) const;

    // The host went away (the virtual controller withdrawn): its alternate settings, queued
    // reports, responses and microphone audio are forgotten; open streams are reported closed.
    void reset_host_state();
    [[nodiscard]] AudioLevel audio_level(AudioStream stream) const;

    // --- Source side --------------------------------------------------------------------
    void on_command(HostDataHandler handler);
    void on_output_report(HostDataHandler handler);
    // `received`: when the report arrived (the Bluetooth notification), for input_latency().
    void push_input_report(protocol::ByteSpan report,
                           std::chrono::steady_clock::time_point received = std::chrono::steady_clock::now());
    // From a report's arrival to the moment the server takes it for the host, last two seconds.
    [[nodiscard]] LatencySummary input_latency() const;
    void push_command_response(protocol::ByteSpan response);
    // The host selects (true) or releases (false) a stream's alternate setting 1.
    void on_audio_stream(AudioStreamHandler handler);
    // Headphone PCM as the host sends it, one isochronous packet at a time.
    void on_headphone_audio(HostDataHandler handler);
    // Microphone PCM (48 kHz 16-bit stereo) for the host; the oldest is dropped beyond 100 ms.
    void push_microphone_audio(protocol::ByteSpan pcm);

    // --- Server side: called (outside the device lock) when an IN endpoint has data -------
    void on_data_ready(DataReadyHandler handler);

private:
    struct FeatureUnit {
        std::uint8_t unit;
        std::int16_t min, max, res;
        AudioLevel level;
    };

    [[nodiscard]] ControlResult get_descriptor(const SetupPacket& setup) const;
    [[nodiscard]] ControlResult vendor_request(const SetupPacket& setup) const;
    [[nodiscard]] ControlResult hid_request(const SetupPacket& setup, protocol::ByteSpan out_data);
    [[nodiscard]] ControlResult audio_request(const SetupPacket& setup, protocol::ByteSpan out_data);
    [[nodiscard]] ControlResult set_interface(const SetupPacket& setup);
    void notify(std::uint32_t endpoint);

    ExportedDevice exported_;
    Bytes extended_properties_;

    mutable std::mutex mutex_;
    struct QueuedReport {
        Bytes bytes;
        std::chrono::steady_clock::time_point received;
    };
    std::deque<QueuedReport> reports_;
    LatencyWindow latency_;
    std::deque<std::uint8_t> responses_;
    std::deque<std::uint8_t> microphone_;
    std::vector<FeatureUnit> feature_units_;
    std::uint8_t headphones_alt_ = 0, microphone_alt_ = 0;
    bool microphone_playing_ = false;
    HostDataHandler command_handler_;
    HostDataHandler output_report_handler_;
    HostDataHandler headphone_handler_;
    AudioStreamHandler audio_stream_handler_;
    DataReadyHandler data_ready_handler_;
};

// Builds a string descriptor (UTF-16LE) for ASCII text.
[[nodiscard]] std::vector<std::uint8_t> make_string_descriptor(const char* text);

// MS OS 1.0 extended properties descriptor with one REG_SZ property.
[[nodiscard]] std::vector<std::uint8_t> make_extended_properties(const char* name, const char* value);

}  // namespace pad2link::usb_emu
