// The output as it goes to the device, for pictures of it (the Master instrument's waterfall): the audio thread keeps the last few
// thousand frames (left and right added) in a ring, while someone is looking; the window copies out the newest ones when it draws.
// Never waits on either side; a copy taken while the ring is being written may mix a few frames of two buffers, which a picture forgives.
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace wax {

class OutputTap {
public:
  static constexpr std::size_t kFrames = 8192;

  // Window thread: "I am looking" (the audio thread keeps the ring for a second after the last ask).
  void watch() { until_.store(nowMs() + 1000, std::memory_order_relaxed); }

  // Window thread: the newest `count` frames (count <= kFrames), oldest first, into `out`; false while nothing has come yet.
  bool latest(float* out, std::size_t count) const {
    const std::size_t end = written_.load(std::memory_order_acquire);
    if (end < count) return false;
    for (std::size_t i = 0; i < count; i++) out[i] = ring_[(end - count + i) % kFrames].load(std::memory_order_relaxed);
    return true;
  }
  // How many frames have been written in all: a picture can tell whether there is anything new.
  std::size_t written() const { return written_.load(std::memory_order_acquire); }

  // Audio thread: `frames` of interleaved stereo.
  void capture(const float* out, int frames) {
    if (nowMs() >= until_.load(std::memory_order_relaxed)) return;
    std::size_t w = written_.load(std::memory_order_relaxed);
    for (int i = 0; i < frames; i++, w++) ring_[w % kFrames].store(0.5f * (out[i * 2] + out[i * 2 + 1]), std::memory_order_relaxed);
    written_.store(w, std::memory_order_release);
  }

  // Audio thread: `frames` of separate left and right.
  void capturePlanar(const float* left, const float* right, int frames) {
    if (nowMs() >= until_.load(std::memory_order_relaxed)) return;
    std::size_t w = written_.load(std::memory_order_relaxed);
    for (int i = 0; i < frames; i++, w++) ring_[w % kFrames].store(0.5f * (left[i] + right[i]), std::memory_order_relaxed);
    written_.store(w, std::memory_order_release);
  }

private:
  static std::int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
  }
  std::array<std::atomic<float>, kFrames> ring_{};
  std::atomic<std::size_t> written_{0};
  std::atomic<std::int64_t> until_{0};
};

}  // namespace wax
