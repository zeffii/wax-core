// Binaural: places a sound around the head, and above and below it, through the ears of a measured dummy head (the MIT KEMAR set:
// kemar_data.inc). For the angle and elevation asked for, the four nearest measured positions are blended into one pair of impulse
// responses (one per ear), brought to the sample rate, and the sound is convolved with them. A move fades from the old pair to the new
// one over a block. Mono in (the sides are summed), a pair of ears out: best on headphones. Port of webtracker
// src/audio/nodes/binaural.js (the same arithmetic in the same order, so the two sound the same).
#include <algorithm>
#include <cmath>
#include <vector>

#include "core/js_math.h"
#include "nodes/all_nodes.h"
#include "nodes/shared_dsp.h"

namespace wax {
namespace {

#include "nodes/kemar_data.inc"

enum Param { kAngle = 0, kElevation, kDistance, kMix };
constexpr int kTaps = 128;          // per ear, at the measurements' rate
constexpr double kRate = 44100;     // the measurements' rate
constexpr int kRings = static_cast<int>(sizeof(kKemarElevations) / sizeof(kKemarElevations[0]));
constexpr int kHalf = 16;           // the resampling kernel's reach, in source samples

// One measured position on an elevation's ring: its azimuth (0..360), where its taps start, and whether the ears are swapped (a
// position on the left side is a right-side one mirrored).
struct Spot { double azimuth; int at; bool swap; };

const std::vector<std::vector<Spot>>& rings() {
  static const std::vector<std::vector<Spot>> table = [] {
    std::vector<std::vector<Spot>> out(kRings);
    int position = 0;
    for (int e = 0; e < kRings; e++) {
      std::vector<Spot>& ring = out[static_cast<std::size_t>(e)];
      const int first = position;
      for (int k = 0; k < kKemarRingSizes[e]; k++, position++) ring.push_back({static_cast<double>(kKemarAzimuths[position]), position * 2 * kTaps, false});
      for (int k = kKemarRingSizes[e] - 1; k >= 0; k--) {   // the left side: 360 - azimuth, ears swapped (0 and 180 are on both)
        const int az = kKemarAzimuths[first + k];
        if (az != 0 && az != 180) ring.push_back({360.0 - az, (first + k) * 2 * kTaps, true});
      }
    }
    return out;
  }();
  return table;
}

double tap(int at, bool right, bool swap, int k) { return kKemarTaps[at + ((right != swap) ? kTaps : 0) + k] / 32768.0; }

// The pair for an azimuth on one ring, at the measurements' rate: the two nearest spots blended.
void ringPair(int e, double azimuth, std::vector<double>& left, std::vector<double>& right) {
  const std::vector<Spot>& ring = rings()[static_cast<std::size_t>(e)];
  std::size_t i = 0;
  while (i + 1 < ring.size() && ring[i + 1].azimuth <= azimuth) i++;
  const Spot& a = ring[i];
  const Spot& b = i + 1 < ring.size() ? ring[i + 1] : ring[0];
  const double span = (i + 1 < ring.size() ? b.azimuth : b.azimuth + 360) - a.azimuth;
  const double t = ring.size() == 1 ? 0.0 : (azimuth - a.azimuth) / span;
  for (int k = 0; k < kTaps; k++) {
    left[static_cast<std::size_t>(k)] = tap(a.at, false, a.swap, k) * (1 - t) + tap(b.at, false, b.swap, k) * t;
    right[static_cast<std::size_t>(k)] = tap(a.at, true, a.swap, k) * (1 - t) + tap(b.at, true, b.swap, k) * t;
  }
}

class Binaural final : public Node {
public:
  explicit Binaural(const NodeContext& context) : ratio_(context.sampleRate / kRate) {
    length_ = static_cast<int>(std::ceil(kTaps * ratio_));
    int size = 256;
    while (size < length_ + 1) size *= 2;
    ring_.assign(static_cast<std::size_t>(size), 0.0);
    mask_ = size - 1;
    for (auto* h : {&curL_, &curR_, &newL_, &newR_}) h->assign(static_cast<std::size_t>(length_), 0.0);
    std::vector<double> l(kTaps), r(kTaps);   // the loudness: one, for a sound straight ahead
    ringPair(4, 0, l, r);
    double energy = 0;
    for (int k = 0; k < kTaps; k++) energy += l[static_cast<std::size_t>(k)] * l[static_cast<std::size_t>(k)];
    norm_ = 1 / std::sqrt(energy);
  }

  void process(const float* const* inputs, float* const* outputs, int n, const float* params, const int* slots) override {
    const double angle = params[slots[kAngle]], elevation = params[slots[kElevation]];
    const double distance = params[slots[kDistance]], mix = params[slots[kMix]];
    const double gain = std::min(1.0, 1 / std::max(0.5, distance));
    const bool moved = !init_ || angle != angle_ || elevation != elevation_;
    if (moved) { pairAt(angle, elevation, newL_, newR_); angle_ = angle; elevation_ = elevation; }
    if (!init_) { curL_ = newL_; curR_ = newR_; gain_ = gain; mix_ = mix; init_ = true; }
    const bool fade = moved && curL_ != newL_;
    const double g0 = gain_, m0 = mix_;
    for (int i = 0; i < n; i++) {
      const double inL = inputs[0][i], inR = inputs[1][i];
      ring_[static_cast<std::size_t>(w_)] = (inL + inR) * 0.5;
      double yl = convolve(curL_), yr = convolve(curR_);
      const double f = static_cast<double>(i + 1) / n;
      if (fade) { yl += (convolve(newL_) - yl) * f; yr += (convolve(newR_) - yr) * f; }
      const double g = g0 + (gain - g0) * f, m = m0 + (mix - m0) * f;
      outputs[0][i] = static_cast<float>(inL + (yl * g - inL) * m);
      outputs[1][i] = static_cast<float>(inR + (yr * g - inR) * m);
      w_ = (w_ + 1) & mask_;
    }
    if (fade) { curL_ = newL_; curR_ = newR_; }
    gain_ = gain;
    mix_ = mix;
  }

private:
  double convolve(const std::vector<double>& h) const {
    double y = 0;
    for (int k = 0; k < length_; k++) y += h[static_cast<std::size_t>(k)] * ring_[static_cast<std::size_t>((w_ - k) & mask_)];
    return y;
  }

  // The pair for an angle (degrees, 0 ahead, 90 to the right) and an elevation: the rings above and below blended, then brought to
  // the sample rate (a windowed sinc, low-passed when the rate is lower) and to the loudness of a sound straight ahead.
  void pairAt(double angle, double elevation, std::vector<double>& left, std::vector<double>& right) const {
    double azimuth = std::fmod(angle, 360.0);
    if (azimuth < 0) azimuth += 360;
    const double el = std::clamp(elevation, static_cast<double>(kKemarElevations[0]), static_cast<double>(kKemarElevations[kRings - 1]));
    int e0 = 0;
    while (e0 + 1 < kRings && kKemarElevations[e0 + 1] <= el) e0++;
    const int e1 = std::min(e0 + 1, kRings - 1);
    const double te = e1 == e0 ? 0.0 : (el - kKemarElevations[e0]) / (kKemarElevations[e1] - kKemarElevations[e0]);
    std::vector<double> l0(kTaps), r0(kTaps), l1(kTaps), r1(kTaps), l(kTaps), r(kTaps);
    ringPair(e0, azimuth, l0, r0);
    ringPair(e1, azimuth, l1, r1);
    for (std::size_t k = 0; k < static_cast<std::size_t>(kTaps); k++) { l[k] = l0[k] * (1 - te) + l1[k] * te; r[k] = r0[k] * (1 - te) + r1[k] * te; }
    const double cut = std::min(1.0, ratio_);
    for (int j = 0; j < length_; j++) {
      double sl = 0, sr = 0;
      if (ratio_ == 1) { sl = l[static_cast<std::size_t>(j)]; sr = r[static_cast<std::size_t>(j)]; }
      else {
        const double at = j / ratio_;
        const int centre = static_cast<int>(std::floor(at));
        for (int k = std::max(0, centre - kHalf + 1); k <= std::min(kTaps - 1, centre + kHalf); k++) {
          const double x = at - k;
          if (std::abs(x) >= kHalf) continue;
          const double px = kPi * x * cut;
          const double sinc = px == 0 ? 1.0 : js::sin(px) / px;
          const double window = 0.42 + 0.5 * js::cos(kPi * x / kHalf) + 0.08 * js::cos(2 * kPi * x / kHalf);
          const double weight = sinc * cut * window;
          sl += l[static_cast<std::size_t>(k)] * weight;
          sr += r[static_cast<std::size_t>(k)] * weight;
        }
        sl /= ratio_;
        sr /= ratio_;
      }
      left[static_cast<std::size_t>(j)] = sl * norm_;
      right[static_cast<std::size_t>(j)] = sr * norm_;
    }
  }

  double ratio_;
  int length_ = kTaps, mask_ = 255, w_ = 0;
  double norm_ = 1;
  std::vector<double> ring_, curL_, curR_, newL_, newR_;
  bool init_ = false;
  double angle_ = 0, elevation_ = 0, gain_ = 1, mix_ = 1;
};

}  // namespace

void registerBinaural(NodeRegistry& registry) {
  NodeType type;
  type.type = "binaural";
  type.inputs = {"in"};
  type.outputs = {"out"};
  type.kinds = {{"in", PortKind::Stereo}, {"out", PortKind::Stereo}};
  type.isEffect = true;
  type.params = {
      {"angle", -180, 180, 40},       // degrees: 0 in front, 90 on the right, 180 behind
      {"elevation", -40, 90, 0},      // degrees: 0 at the ears, 90 straight above (the measurements reach 40 below)
      {"distance", 0.5, 20, 1.5},     // m: farther is quieter
      {"mix", 0, 1, 1},
  };
  type.create = [](const NodeContext& context) { return std::make_unique<Binaural>(context); };
  registry.add(std::move(type));
}

}  // namespace wax
