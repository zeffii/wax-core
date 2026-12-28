#include "drums/drum_hits.h"

#include <algorithm>
#include <cmath>

#include "project/onsets.h"

namespace wax::drums {
namespace {

constexpr double kQuietest = 0.03;        // of the loop's peak: quieter hits are left out
constexpr double kShortestSeconds = 0.045;
constexpr double kLongestSeconds = 6;
constexpr double kFadedLevel = 0.0018;    // of the hit's own peak (-55 dB): from there on it is silence

// A quiet hit over the tail of a loud one: the onset is found where the level is high, which the tail already is. The steps from sample to sample
// show the new sound better than the level does; where they jump clear of what was there before is where it starts.
int sharpenStart(const std::vector<float>& mono, int start, double rate) {
  const auto step = [&](int i) { return i > 0 && i < static_cast<int>(mono.size()) ? std::abs(mono[static_cast<std::size_t>(i)] - mono[static_cast<std::size_t>(i - 1)]) : 0.0f; };
  const int reach = static_cast<int>(0.030 * rate), before = static_cast<int>(0.010 * rate), attack = static_cast<int>(0.0005 * rate);
  float strongest = 0, there = 0;
  for (int i = start; i < start + reach; i++) strongest = std::max(strongest, step(i));
  for (int i = start - before; i < start; i++) there = std::max(there, step(i));
  const float clear = strongest * 0.2f;
  if (clear < there * 1.5f) return start;
  for (int i = start; i < start + reach; i++) if (step(i) >= clear) return std::max(start, i - attack);
  return start;
}

}  // namespace

std::vector<float> toMono(const StereoAudio& audio) {
  std::vector<float> mono(audio.left.size());
  for (std::size_t i = 0; i < mono.size(); i++) mono[i] = 0.5f * (audio.left[i] + audio.right[i]);
  return mono;
}

std::vector<Hit> cutHits(const StereoAudio& loop) {
  const double rate = loop.sampleRate;
  const std::vector<float> mono = toMono(loop);
  float loudest = 0;
  for (const float v : mono) loudest = std::max(loudest, std::abs(v));
  if (loudest < 1e-4f) return {};

  // Silence in front, so that a hit on the very first sample is a rise like any other; and after, so that the shortest file can be measured.
  constexpr int kPad = 4096;
  std::vector<float> padded(mono.size() + 2 * kPad, 0.0f);
  std::copy(mono.begin(), mono.end(), padded.begin() + kPad);
  OnsetSettings settings;
  settings.sensitivity = 0.6;
  settings.minGapMs = 40;
  std::vector<int> starts;
  for (const int at : detectOnsets(padded, {}, rate, settings)) {
    const int start = sharpenStart(mono, std::clamp(at - kPad, 0, static_cast<int>(mono.size()) - 1), rate);
    if (starts.empty() || start > starts.back()) starts.push_back(start);
  }

  if (starts.empty()) {   // a sound that swells in has no sharp rise: it is one hit, from where it is first heard
    std::size_t at = 0;
    while (std::abs(mono[at]) < loudest * 0.01f) at++;
    starts.push_back(static_cast<int>(at));
  }

  std::vector<Hit> hits;
  for (std::size_t s = 0; s < starts.size(); s++) {
    Hit hit;
    hit.from = starts[s];
    const bool isLast = s + 1 == starts.size();
    int end = isLast ? static_cast<int>(mono.size()) : starts[s + 1] - static_cast<int>(0.001 * rate);
    end = std::min(end, hit.from + static_cast<int>(kLongestSeconds * rate));
    float peak = 0;
    for (int i = hit.from; i < end; i++) peak = std::max(peak, std::abs(mono[static_cast<std::size_t>(i)]));
    hit.level = peak;
    if (peak < loudest * kQuietest) continue;
    int faded = end;
    while (faded > hit.from && std::abs(mono[static_cast<std::size_t>(faded - 1)]) < peak * kFadedLevel) faded--;
    hit.cutShort = !isLast && end - faded < static_cast<int>(0.002 * rate);
    hit.to = hit.cutShort ? end : std::min(end, faded + static_cast<int>(0.005 * rate));
    if (hit.to - hit.from < kShortestSeconds * rate) continue;

    hit.audio.sampleRate = loop.sampleRate;
    hit.audio.left.assign(loop.left.begin() + hit.from, loop.left.begin() + hit.to);
    hit.audio.right.assign(loop.right.begin() + hit.from, loop.right.begin() + hit.to);
    const int length = hit.to - hit.from, fade = std::min(length / 4, static_cast<int>((hit.cutShort ? 0.012 : 0.004) * rate));
    for (int i = 0; i < fade; i++) {
      const float gain = static_cast<float>(0.5 - 0.5 * std::cos(3.14159265358979 * i / fade));
      hit.audio.left[static_cast<std::size_t>(length - 1 - i)] *= gain;
      hit.audio.right[static_cast<std::size_t>(length - 1 - i)] *= gain;
    }
    hits.push_back(std::move(hit));
  }
  return hits;
}

}  // namespace wax::drums
