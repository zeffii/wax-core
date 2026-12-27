// A clean stereo low-pass of 24 dB per octave whose cutoff can be swept fast: two two-pole stages, the first flat and the second carrying the
// resonance. Without resonance it is a Butterworth. Port of webtracker src/audio/nodes/steeplowpass.js.
#pragma once

#include <algorithm>
#include <cmath>

#include "core/js_math.h"

namespace wax {

class SteepLowPass {
public:
  explicit SteepLowPass(double sampleRate) : sampleRate_(sampleRate) { set(20000, 0); }

  // cutoff in Hz; resonance 0 (none) to 1 (a strong, narrow peak; the rest is turned down to make room for it)
  void set(double cutoff, double resonance) {
    constexpr double kFlat = 1.847759065022574, kSharp = 0.7653668647301796;   // the damping of a four-pole Butterworth's two stages
    const double g = js::tan(kPi * std::min(0.45, std::max(10.0, cutoff) / sampleRate_));
    const double damp = kSharp * (1 - 0.85 * resonance);
    a1_ = 1 / (1 + g * (g + kFlat)); a2_ = g * a1_; a3_ = g * a2_;
    b1_ = 1 / (1 + g * (g + damp)); b2_ = g * b1_; b3_ = g * b2_;
    gain_ = 1 / (1 + resonance);
  }

  void reset() { std::fill(s_, s_ + 8, 0.0); }

  double left(double input) { return channel(input, s_); }
  double right(double input) { return channel(input, s_ + 4); }

private:
  static constexpr double kPi = 3.141592653589793;

  double channel(double input, double* s) {
    double v3 = input * gain_ - s[1], v1 = a1_ * s[0] + a2_ * v3;
    const double middle = s[1] + a2_ * s[0] + a3_ * v3;
    s[0] = 2 * v1 - s[0]; s[1] = 2 * middle - s[1];
    v3 = middle - s[3]; v1 = b1_ * s[2] + b2_ * v3;
    const double out = s[3] + b2_ * s[2] + b3_ * v3;
    s[2] = 2 * v1 - s[2]; s[3] = 2 * out - s[3];
    return out;
  }

  double sampleRate_, a1_ = 0, a2_ = 0, a3_ = 0, b1_ = 0, b2_ = 0, b3_ = 0, gain_ = 1;
  double s_[8] = {};
};

}  // namespace wax
