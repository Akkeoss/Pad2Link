// Captures what Windows plays on the default playback device (WASAPI loopback, shared mode) as
// 48 kHz stereo 16-bit frames, for the headset stream. Windows delivers nothing while nothing
// plays: the FIFO then empties and the stream sends idle packets.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace pad2link::audio_win {

class LoopbackCapture {
public:
    // Delay bounds of the FIFO, in 20 ms frames: playback starts once kStartFrames are buffered,
    // and the excess beyond kMaxFrames is dropped down to kTargetFrames (clock drift, stalls).
    static constexpr std::size_t kStartFrames = 2;
    static constexpr std::size_t kTargetFrames = 3;
    static constexpr std::size_t kMaxFrames = 6;

    LoopbackCapture();
    ~LoopbackCapture();
    LoopbackCapture(const LoopbackCapture&) = delete;
    LoopbackCapture& operator=(const LoopbackCapture&) = delete;

    // Starts the capture thread. Fails if there is no playback device or if its mix format
    // cannot be delivered at 48 kHz.
    bool start(std::string& error);
    void stop();

    // Device name and the format Windows delivers, for the log.
    [[nodiscard]] std::string description() const;
    // Set when the device went away (unplugged, disabled, exclusive use).
    [[nodiscard]] bool failed() const;

    // One 20 ms frame: 960 interleaved stereo sample pairs (1920 values). False when not
    // enough audio is buffered (the caller then sends an idle packet).
    bool read_frame(std::int16_t* out);

    // Empties the FIFO and resets the counters, when a stream (re)starts: what played while
    // no controller was connected is not delayed audio.
    void clear();

    [[nodiscard]] double buffered_ms() const;
    [[nodiscard]] std::uint64_t underruns() const;   // playback interrupted for lack of audio
    [[nodiscard]] std::uint64_t dropped_ms() const;  // audio dropped to keep the delay bounded

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pad2link::audio_win
