// A node's live picture for the window: the audio thread publishes what the node is doing now, the window thread reads it.
// The window asks again every frame it draws the picture (watch()); a node reports only for a few seconds after the last ask,
// so a picture nobody looks at costs nothing.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <vector>

namespace wax {

class SpectrumProbe {
public:
  // Window thread: "I am looking".
  void watch() { until_.store(nowMs() + kWatchMs, std::memory_order_relaxed); }
  // Audio thread: whether anyone is looking.
  bool watched() const { return nowMs() < until_.load(std::memory_order_relaxed); }

  // Audio thread: the latest pictures (values from 0 to 1 along the panel's log axis).
  void publish(const std::vector<float>& input, const std::vector<float>& output) {
    std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);   // never wait: the picture can skip one
    if (!lock.owns_lock()) return;
    input_ = input;
    output_ = output;
  }
  // Window thread: false until the first picture has come.
  bool read(std::vector<float>& input, std::vector<float>& output) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (input_.empty()) return false;
    input = input_;
    output = output_;
    return true;
  }

private:
  static constexpr std::int64_t kWatchMs = 3000;
  static std::int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
  }
  std::atomic<std::int64_t> until_{0};
  std::mutex mutex_;
  std::vector<float> input_, output_;
};

// Where each sounding voice of a sampler channel is in its sample, for the playheads of its window: the audio thread publishes now and then
// (while someone is watching), the window thread reads. The same give-and-take as the spectrum probe.
struct PlayheadVoice {
  // (the squelch node reports the one note it holds: its number in `uid`, and in `slot` 1 for an accent, 2 for a slide)
  int uid = 0;        // a number for each note, so a playhead keeps its colour
  int slot = 0;       // the sample slot it plays
  double frame = 0;   // where it is, in frames of the bank sample
  float level = 1;    // the volume its envelope and fadeout give it, 0 to 1
};

class PlayheadProbe {
public:
  void watch() { until_.store(nowMs() + kWatchMs, std::memory_order_relaxed); }
  bool watched() const { return nowMs() < until_.load(std::memory_order_relaxed); }
  void publish(const std::vector<PlayheadVoice>& voices) {
    std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);   // never wait: a report can be skipped
    if (!lock.owns_lock()) return;
    voices_ = voices;
  }
  std::vector<PlayheadVoice> read() {
    std::lock_guard<std::mutex> lock(mutex_);
    return voices_;
  }

private:
  static constexpr std::int64_t kWatchMs = 3000;
  static std::int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
  }
  std::atomic<std::int64_t> until_{0};
  std::mutex mutex_;
  std::vector<PlayheadVoice> voices_;
};

}  // namespace wax
