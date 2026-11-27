#include "pad2link/bridge/pcm_fifo.hpp"

#include <algorithm>

namespace pad2link::bridge {

void PcmFifo::push(protocol::ByteSpan pcm) {
    std::lock_guard lock(mutex_);
    for (std::size_t i = 0; i + 1 < pcm.size(); i += 2) {
        samples_.push_back(static_cast<std::int16_t>(pcm[i] | (pcm[i + 1] << 8)));
    }
}

bool PcmFifo::read_frame(std::int16_t* out) {
    std::lock_guard lock(mutex_);
    const std::size_t pairs = samples_.size() / 2;
    if (!playing_) {
        if (pairs < start_) {
            return false;
        }
        playing_ = true;
    }
    if (pairs < kFramePairs) {
        playing_ = false;
        ++underruns_;
        return false;
    }
    if (pairs > max_) {
        const std::size_t drop = pairs - target_;
        samples_.erase(samples_.begin(), samples_.begin() + static_cast<std::ptrdiff_t>(drop * 2));
        dropped_pairs_ += drop;
    }
    std::copy_n(samples_.begin(), kFramePairs * 2, out);
    samples_.erase(samples_.begin(), samples_.begin() + static_cast<std::ptrdiff_t>(kFramePairs * 2));
    return true;
}

void PcmFifo::clear() {
    std::lock_guard lock(mutex_);
    samples_.clear();
    playing_ = false;
    underruns_ = 0;
    dropped_pairs_ = 0;
}

double PcmFifo::buffered_ms() const {
    std::lock_guard lock(mutex_);
    return static_cast<double>(samples_.size() / 2) / static_cast<double>(kPairsPerMs);
}

std::uint64_t PcmFifo::underruns() const {
    std::lock_guard lock(mutex_);
    return underruns_;
}

std::uint64_t PcmFifo::dropped_ms() const {
    std::lock_guard lock(mutex_);
    return dropped_pairs_ / kPairsPerMs;
}

}  // namespace pad2link::bridge
