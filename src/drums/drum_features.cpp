#include "drums/drum_features.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "project/spectrogram.h"

namespace wax::drums {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr std::array<double, 11> kBandEdges = {25, 60, 120, 250, 500, 1000, 2000, 4000, 7000, 11000, 18000};   // Hz
constexpr int kBands = static_cast<int>(kBandEdges.size()) - 1;
constexpr std::array<double, 4> kPartEdges = {0, 0.030, 0.100, 0.250};   // seconds: the strike, the body, the tail
constexpr int kParts = static_cast<int>(kPartEdges.size()) - 1;

// The power spectrum of `length` samples from `from` (zero where the hit has ended), `size` a power of two.
std::vector<double> powerSpectrum(const std::vector<float>& x, int from, int length, int size) {
  std::vector<double> re(static_cast<std::size_t>(size), 0.0), im(static_cast<std::size_t>(size), 0.0);
  for (int i = 0; i < length && i < size; i++) {
    const int at = from + i;
    if (at >= static_cast<int>(x.size())) break;
    re[static_cast<std::size_t>(i)] = x[static_cast<std::size_t>(at)] * (0.5 - 0.5 * std::cos(2 * kPi * (i + 0.5) / length));
  }
  fft(re, im);
  std::vector<double> power(static_cast<std::size_t>(size / 2));
  for (std::size_t k = 0; k < power.size(); k++) power[k] = re[k] * re[k] + im[k] * im[k];
  return power;
}

int powerOfTwoFrom(double samples) { int size = 256; while (size < samples) size *= 2; return size; }

// 0 for one pure tone, 1 for even noise, between two frequencies.
double flatness(const std::vector<double>& power, double binHz, double from, double to) {
  double logs = 0, sum = 0;
  int n = 0;
  for (std::size_t k = static_cast<std::size_t>(from / binHz); k < power.size() && k * binHz < to; k++) { logs += std::log(power[k] + 1e-12); sum += power[k] + 1e-12; n++; }
  return n ? std::exp(logs / n) / (sum / n) : 0;
}

// The strongest tone between 30 and 600 Hz, as 0..1 in octaves.
float deepestTone(const std::vector<double>& power, double binHz) {
  double best = 0, bestHz = 30;
  for (std::size_t k = 1; k < power.size() && k * binHz < 600; k++) if (k * binHz > 30 && power[k] > best) { best = power[k]; bestHz = k * binHz; }
  return static_cast<float>(std::log2(bestHz / 30) / 4.4);
}

// Peak level in each millisecond.
std::vector<double> envelopeMs(const std::vector<float>& x, double rate) {
  const double step = rate / 1000;
  std::vector<double> out(static_cast<std::size_t>(std::max(1.0, std::ceil(x.size() / step))), 0.0);
  for (std::size_t i = 0; i < x.size(); i++) { double& e = out[std::min(out.size() - 1, static_cast<std::size_t>(i / step))]; e = std::max(e, static_cast<double>(std::abs(x[i]))); }
  return out;
}

}  // namespace

std::vector<float> measureHit(const std::vector<float>& input, double rate) {
  std::vector<float> x = input;
  float peak = 0;
  for (const float v : x) peak = std::max(peak, std::abs(v));
  if (peak > 0) for (float& v : x) v /= peak;
  std::vector<float> out;
  out.reserve(kFeatures);

  // the energy per band in the strike, the body and the tail, in dB below the strongest of them all
  std::array<double, kBands * kParts> energy{};
  for (int part = 0; part < kParts; part++) {
    const std::size_t p = static_cast<std::size_t>(part);
    const int from = static_cast<int>(kPartEdges[p] * rate), length = static_cast<int>((kPartEdges[p + 1] - kPartEdges[p]) * rate);
    if (from >= static_cast<int>(x.size())) continue;
    const int size = powerOfTwoFrom(std::max<double>(length, rate / 20));
    // (the strike is taken from a little before, so that its window does not fade in over the attack)
    const std::vector<double> power = part == 0 ? powerSpectrum([&] { std::vector<float> early(static_cast<std::size_t>(length / 2), 0.0f); early.insert(early.end(), x.begin(), x.begin() + std::min<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(x.size()), length)); return early; }(), 0, length + length / 2, size * 2)
                                                : powerSpectrum(x, from, length, size);
    const double binHz = rate / (part == 0 ? size * 2 : size);
    for (std::size_t k = 1; k < power.size(); k++) {
      const double hz = k * binHz;
      if (hz < kBandEdges.front() || hz >= kBandEdges.back()) continue;
      const int band = static_cast<int>(std::upper_bound(kBandEdges.begin(), kBandEdges.end(), hz) - kBandEdges.begin()) - 1;
      energy[static_cast<std::size_t>(part * kBands + band)] += power[k] * binHz / rate;
    }
  }
  const double strongest = *std::max_element(energy.begin(), energy.end());
  for (const double e : energy) out.push_back(static_cast<float>(std::max(-60.0, 10 * std::log10((e + 1e-15) / (strongest + 1e-15))) / 60));

  // noise or tone; and the deepest strong tone
  const int bodyLength = static_cast<int>(0.120 * rate), bodySize = powerOfTwoFrom(bodyLength * 2);
  const std::vector<double> body = powerSpectrum(x, static_cast<int>(0.004 * rate), bodyLength, bodySize);
  const double binHz = rate / bodySize;
  for (const auto& [from, to] : {std::pair{200.0, 1500.0}, std::pair{1500.0, 5000.0}, std::pair{5000.0, 12000.0}}) out.push_back(static_cast<float>(flatness(body, binHz, from, to)));
  out.push_back(deepestTone(body, binHz));
  // ...and early and late: a kick sweeps down, a tom stays near its note
  for (const auto& [from, length] : {std::pair{0.004, 0.045}, std::pair{0.060, 0.090}}) {
    const std::vector<double> part = powerSpectrum(x, static_cast<int>(from * rate), static_cast<int>(length * rate), bodySize);
    out.push_back(deepestTone(part, binHz));
  }

  // how fast it dies: the last millisecond within 10, 20 and 35 dB of its peak
  const std::vector<double> envelope = envelopeMs(x, rate);
  for (const double db : {10.0, 20.0, 35.0}) {
    const double floor = std::pow(10, -db / 20);
    std::size_t last = 0;
    for (std::size_t i = 0; i < envelope.size(); i++) if (envelope[i] >= floor) last = i;
    out.push_back(static_cast<float>(std::log2(1 + static_cast<double>(last)) / 11));
  }
  out.push_back(static_cast<float>(std::log2(1 + static_cast<double>(envelope.size())) / 11));
  std::size_t top = 0;
  for (std::size_t i = 0; i < envelope.size() && i < 100; i++) if (envelope[i] > envelope[top]) top = i;
  out.push_back(static_cast<float>(std::log2(1 + static_cast<double>(top)) / 7));

  // several bursts at the start (a clap): how much the upper part of the sound rises again after having fallen, in the first 60 ms
  std::vector<float> upper(std::min(x.size(), static_cast<std::size_t>(0.06 * rate)));
  const double pole = std::exp(-2 * kPi * 700 / rate);
  double low = 0;
  for (std::size_t i = 0; i < upper.size(); i++) { low = pole * low + (1 - pole) * x[i]; upper[i] = static_cast<float>(x[i] - low); }
  std::vector<double> bursts = envelopeMs(upper, rate), smooth(bursts.size());
  for (std::size_t i = 0; i < bursts.size(); i++) smooth[i] = (bursts[i > 0 ? i - 1 : 0] + bursts[i] + bursts[std::min(bursts.size() - 1, i + 1)]) / 3;
  const double loudest = *std::max_element(smooth.begin(), smooth.end()) + 1e-9;
  double lowest = smooth[0], risen = 0, count = 0;
  bool falling = false;
  double high = smooth[0];
  for (const double e : smooth) {
    if (!falling) { high = std::max(high, e); if (e < high * 0.6 && high > loudest * 0.15) { falling = true; lowest = e; } }
    else { lowest = std::min(lowest, e); if (e > lowest * 1.6 && e > loudest * 0.15) { falling = false; high = e; count++; risen += (e - lowest) / loudest; } }
  }
  out.push_back(static_cast<float>(std::min(1.0, count / 5)));
  out.push_back(static_cast<float>(std::min(1.0, risen / 3)));
  // how the level sits: the average against the peak
  double sum = 0;
  for (const double e : envelope) sum += e * e;
  out.push_back(static_cast<float>(std::sqrt(sum / static_cast<double>(envelope.size()))));
  return out;
}

}  // namespace wax::drums
