// The headset stream to the controller, paced like the console's: one 240-byte packet every
// 20 ms, written as two halves 5 ms apart, 8 idle packets first and an idle packet whenever no
// audio is ready. Runs on its own thread (MMCSS "Pro Audio", high-resolution timer).
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

#include "pad2link/protocol/bytes.hpp"

namespace pad2link::audio_win {

struct HeadsetStreamStats {
    std::uint64_t audio = 0;          // packets with audio
    std::uint64_t idle = 0;           // idle packets (priming, silence, underruns)
    std::uint64_t write_errors = 0;   // halves the transport refused
    std::uint64_t late = 0;           // schedule reset after a stall of more than one period
    std::uint64_t encode_errors = 0;  // libopus gave something else than a 240-byte packet
};

class HeadsetStreamer {
public:
    // Writes one 123-byte half to characteristic ...2b06 (without response).
    using Writer = std::function<bool(protocol::ByteSpan)>;
    // Fills 960 interleaved stereo sample pairs; false when no audio is ready.
    using Source = std::function<bool(std::int16_t*)>;

    static constexpr unsigned kPrimingPackets = 8;

    HeadsetStreamer() = default;
    ~HeadsetStreamer();
    HeadsetStreamer(const HeadsetStreamer&) = delete;
    HeadsetStreamer& operator=(const HeadsetStreamer&) = delete;

    bool start(Writer writer, Source source, std::string& error);
    void stop();

    [[nodiscard]] HeadsetStreamStats stats() const;

private:
    void run(Writer writer, Source source);

    std::thread thread_;
    std::atomic<bool> stopping_{false};
    std::atomic<std::uint64_t> audio_{0}, idle_{0}, write_errors_{0}, late_{0}, encode_errors_{0};
};

}  // namespace pad2link::audio_win
