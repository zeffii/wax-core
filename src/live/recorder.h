// Recording what you hear: the audio thread copies the output it has just made into a ring, the window empties the ring into its own
// buffers. One writer (the audio thread) and one reader (the window); neither ever waits. If the window falls behind by more than the
// ring holds, the audio thread drops what does not fit and counts it.
#pragma once

#include <atomic>
#include <cstddef>
#include <vector>

namespace wax {

class Recorder {
public:
  static constexpr std::size_t kFrames = 1u << 18;   // about 6 seconds at 44.1 kHz of slack between two window frames

  Recorder() : ring_(kFrames * 2) {}

  // Window thread.
  void start() {
    read_.store(write_.load(std::memory_order_acquire), std::memory_order_release);   // (anything left from before is skipped)
    dropped_.store(0, std::memory_order_relaxed);
    on_.store(true, std::memory_order_release);
  }
  void stop() { on_.store(false, std::memory_order_release); }
  bool recording() const { return on_.load(std::memory_order_acquire); }
  std::size_t dropped() const { return dropped_.load(std::memory_order_relaxed); }

  // Moves what the audio thread has written since the last call to the end of `left` and `right`.
  void drain(std::vector<float>& left, std::vector<float>& right) {
    std::size_t r = read_.load(std::memory_order_relaxed);
    const std::size_t w = write_.load(std::memory_order_acquire);
    for (; r != w; r++) {
      const std::size_t at = (r % kFrames) * 2;
      left.push_back(ring_[at]);
      right.push_back(ring_[at + 1]);
    }
    read_.store(r, std::memory_order_release);
  }

  // Audio thread: `frames` of interleaved stereo, as they go to the device.
  void capture(const float* out, int frames) {
    if (!on_.load(std::memory_order_acquire)) return;
    std::size_t w = write_.load(std::memory_order_relaxed);
    const std::size_t r = read_.load(std::memory_order_acquire);
    for (int i = 0; i < frames; i++) {
      if (w - r >= kFrames) { dropped_.fetch_add(static_cast<std::size_t>(frames - i), std::memory_order_relaxed); break; }
      const std::size_t at = (w % kFrames) * 2;
      ring_[at] = out[i * 2];
      ring_[at + 1] = out[i * 2 + 1];
      w++;
    }
    write_.store(w, std::memory_order_release);
  }

private:
  std::vector<float> ring_;
  std::atomic<std::size_t> write_{0}, read_{0}, dropped_{0};
  std::atomic<bool> on_{false};
};

}  // namespace wax
