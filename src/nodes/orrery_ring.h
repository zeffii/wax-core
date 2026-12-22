// The three parts of the orrery (orrery.cpp), each usable on its own:
//   Orbiter      an LFO whose phase is a place on a ring
//   Ring         the ring itself: a slowly swaying shape, kept as its harmonics
//   PartialBank  makes the sound: one sine per harmonic of the ring, each with a level and phase for either ear
// The ring's slow side (Orbiter, Ring) moves once every kControlStep samples; the bank glides between those steps.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "nodes/shared_dsp.h"

namespace wax::orrery {

inline constexpr int kPartials = 128;     // the most harmonics a ring has
inline constexpr int kControlStep = 16;   // samples from one step of the ring to the next

// A complex number for each harmonic.
struct Harmonics {
  std::array<double, kPartials> re{}, im{};
};

enum class OrbitReset { Free = 0, Note, Song };

struct Orbiter {
  double phase = 0;   // 0 to 1, once round the ring

  void place(double at) { phase = at - std::floor(at); }
  void travel(double turns) { place(phase + turns); }
};

// A push on the ring: how strongly it reaches each harmonic. A hard (narrow) one reaches them all, a soft (broad) one only the lowest.
class Push {
public:
  void set(double amount, double softness) {
    if (amount == amount_ && softness == softness_) return;
    amount_ = amount;
    softness_ = softness;
    const double breadth = 0.02 * std::exp2(softness * 5);
    for (int k = 0; k < kPartials; k++) {
      const double m = k + 1;
      reach_[k] = amount * std::exp(-0.5 * m * m * breadth * breadth) / std::sqrt(m);
    }
  }

  // Adds the push, made at `place` (0 to 1) on the ring, to `sum`: harmonic m is turned m times as far.
  void addAt(double place, Harmonics& sum, int count) const {
    if (amount_ <= 0) return;
    const double c = std::cos(kTwoPi * place), s = std::sin(kTwoPi * place);
    double re = c, im = s;
    for (int k = 0; k < count; k++) {
      sum.re[k] += reach_[k] * re;
      sum.im[k] += reach_[k] * im;
      const double next = re * c - im * s;
      im = re * s + im * c;
      re = next;
    }
  }

private:
  double amount_ = 0, softness_ = -1;
  std::array<double, kPartials> reach_{};
};

struct RingSettings {
  double tilt = 9;       // dB per octave the harmonics fall at rest
  double odd = 0;        // 0 to 1: how much of the even harmonics is taken out at rest
  double speed = 1.5;    // Hz: how fast the lowest wave runs round the ring
  double stiff = 0.2;    // how much faster the higher ones run
  double ringTime = 2.5; // s

  bool operator==(const RingSettings&) const = default;
};

// Each harmonic is a wave that sways about where it is pushed to and dies away. A step is an exact damped rotation, so no setting makes it grow.
class Ring {
public:
  void set(const RingSettings& settings, double stepSeconds) {
    if (settings == settings_ && stepSeconds == stepSeconds_) return;
    settings_ = settings;
    stepSeconds_ = stepSeconds;
    for (int k = 0; k < kPartials; k++) {
      const double m = k + 1, octaves = std::log2(m);
      const double turn = std::min(kTwoPi * settings.speed * std::exp2(octaves * (1 + settings.stiff)) * stepSeconds, 1.5);
      const double fade = std::exp(-stepSeconds / settings.ringTime * (1 + 0.03 * m * m));   // the high harmonics settle first
      turnCos_[k] = std::cos(turn) * fade;
      turnSin_[k] = std::sin(turn) * fade;
      rest_[k] = std::exp2(-octaves * settings.tilt / 6.0206) * ((k & 1) ? 1 - settings.odd : 1);
    }
  }

  // Puts the ring at once where the pushes hold it, quite still.
  void settle(const Harmonics& pushes) {
    for (int k = 0; k < kPartials; k++) {
      shape.re[k] = rest_[k] + pushes.re[k];
      shape.im[k] = pushes.im[k];
      motion_.re[k] = motion_.im[k] = 0;
    }
  }

  // A blow sets the ring moving; its shape does not jump.
  void strike(const Harmonics& blow) {
    for (int k = 0; k < kPartials; k++) { motion_.re[k] += blow.re[k]; motion_.im[k] += blow.im[k]; }
  }

  void step(const Harmonics& pushes, int count) {
    for (int k = 0; k < count; k++) {
      const double c = turnCos_[k], s = turnSin_[k], restRe = rest_[k] + pushes.re[k], restIm = pushes.im[k];
      const double offRe = shape.re[k] - restRe, offIm = shape.im[k] - restIm;
      shape.re[k] = restRe + offRe * c + motion_.re[k] * s;
      shape.im[k] = restIm + offIm * c + motion_.im[k] * s;
      motion_.re[k] = motion_.re[k] * c - offRe * s;
      motion_.im[k] = motion_.im[k] * c - offIm * s;
    }
  }

  // How far the ring is bent from its shape at rest, at the place where its reading starts and a quarter turn on (roughly -1 to 1). The low
  // harmonics count most.
  std::array<double, 2> bend() const {
    double here = 0, quarterOn = 0;
    for (int k = 0; k < kPartials; k++) {
      const double m = k + 1, re = (shape.re[k] - rest_[k]) / m, im = shape.im[k] / m;
      here += re;
      quarterOn += (k & 1) ? ((k & 2) ? re : -re) : ((k & 2) ? -im : im);   // the cosine and sine of m quarter turns
    }
    return {std::tanh(here), std::tanh(quarterOn)};
  }

  Harmonics shape;   // where the ring is now

private:
  RingSettings settings_{-1};   // (no real setting, so the first set() always works it out)
  double stepSeconds_ = 0;
  Harmonics motion_;
  std::array<double, kPartials> turnCos_{}, turnSin_{}, rest_{};
};

// What the bank is to play after the next step: for either ear, the level and phase of each partial.
struct Levels {
  Harmonics left, right;
};

class PartialBank {
public:
  explicit PartialBank(double sampleRate) : sampleRate_(sampleRate) {
    // Starting phases that spread the partials' peaks out: the same tone as all starting together, with lower peaks.
    for (int k = 0; k < kPartials; k++) {
      const double angle = -kPi * k * (k + 1.0) / 40;
      startCos_[k] = static_cast<float>(std::cos(angle));
      startSin_[k] = static_cast<float>(std::sin(angle));
    }
    silence();
  }

  // How many partials of a note of this pitch lie in the range (a multiple of kLanes).
  int partialsBelowTop(double hz) const { return std::clamp((static_cast<int>(sampleRate_ * kTop / hz) / kLanes + 1) * kLanes, kLanes, kPartials); }

  // Level of a partial of this frequency: it fades out before the top of the range, so nothing folds back down.
  double roomFor(double hz) const { return std::clamp((sampleRate_ * kTop - hz) / (sampleRate_ * (kTop - kFadeFrom)), 0.0, 1.0); }

  void silence() {
    cos_ = startCos_;
    sin_ = startSin_;
    leftRe_ = leftIm_ = rightRe_ = rightIm_ = {};
    stepLeftRe_ = stepLeftIm_ = stepRightRe_ = stepRightIm_ = {};
    crossfade_ = 0;
  }

  // Starts the partials again from their starting phases. What is sounding is kept as it is and crossfades into what comes.
  void restart() {
    for (int k = 0; k < kPartials; k++) {
      const float c = cos_[k] * startCos_[k] + sin_[k] * startSin_[k], s = sin_[k] * startCos_[k] - cos_[k] * startSin_[k];
      old_.left.re[k] = leftRe_[k] * c - leftIm_[k] * s;
      old_.left.im[k] = leftRe_[k] * s + leftIm_[k] * c;
      old_.right.re[k] = rightRe_[k] * c - rightIm_[k] * s;
      old_.right.im[k] = rightRe_[k] * s + rightIm_[k] * c;
      leftRe_[k] = static_cast<float>(old_.left.re[k]);
      leftIm_[k] = static_cast<float>(old_.left.im[k]);
      rightRe_[k] = static_cast<float>(old_.right.re[k]);
      rightIm_[k] = static_cast<float>(old_.right.im[k]);
    }
    cos_ = startCos_;
    sin_ = startSin_;
    crossfade_ = 1;
  }

  void setFrequency(int k, double hz) {
    const double angle = kTwoPi * std::min(hz / sampleRate_, 0.49);
    turnCos_[k] = static_cast<float>(std::cos(angle));
    turnSin_[k] = static_cast<float>(std::sin(angle));
  }

  // The levels to reach kControlStep samples from now. `count`: how many partials the note has; those past it fade out and then cost nothing.
  void glideTo(const Levels& to, int count) {
    const int running = std::max(count, wanted_);
    wanted_ = count;
    running_ = running;
    if (crossfade_ > 0) crossfade_ = std::max(0.0, crossfade_ - kControlStep / (kCrossfadeSeconds * sampleRate_));
    const double in = 1 - crossfade_, out = crossfade_;
    for (int k = 0; k < running; k++) {
      const double now = k < count ? in : 0;
      stepLeftRe_[k] = static_cast<float>((to.left.re[k] * now + old_.left.re[k] * out - leftRe_[k]) / kControlStep);
      stepLeftIm_[k] = static_cast<float>((to.left.im[k] * now + old_.left.im[k] * out - leftIm_[k]) / kControlStep);
      stepRightRe_[k] = static_cast<float>((to.right.re[k] * now + old_.right.re[k] * out - rightRe_[k]) / kControlStep);
      stepRightIm_[k] = static_cast<float>((to.right.im[k] * now + old_.right.im[k] * out - rightIm_[k]) / kControlStep);
      // the running sines drift by rounding; this keeps them at their size
      const float size = 1.5f - 0.5f * (cos_[k] * cos_[k] + sin_[k] * sin_[k]);
      cos_[k] *= size;
      sin_[k] *= size;
    }
  }

  void next(float& left, float& right) {
    float sumLeft[kLanes] = {}, sumRight[kLanes] = {};   // (added up in lanes, so the compiler can run eight partials at a time)
    for (int k = 0; k < running_; k += kLanes) {
      for (int lane = 0; lane < kLanes; lane++) {
        const int i = k + lane;
        const float c = cos_[i], s = sin_[i];
        cos_[i] = c * turnCos_[i] - s * turnSin_[i];
        sin_[i] = s * turnCos_[i] + c * turnSin_[i];
        leftRe_[i] += stepLeftRe_[i];
        leftIm_[i] += stepLeftIm_[i];
        rightRe_[i] += stepRightRe_[i];
        rightIm_[i] += stepRightIm_[i];
        sumLeft[lane] += leftRe_[i] * c - leftIm_[i] * s;
        sumRight[lane] += rightRe_[i] * c - rightIm_[i] * s;
      }
    }
    left = right = 0;
    for (int lane = 0; lane < kLanes; lane++) { left += sumLeft[lane]; right += sumRight[lane]; }
  }

private:
  static constexpr int kLanes = 8;
  static constexpr double kTop = 0.46, kFadeFrom = 0.4;   // of the sample rate
  static constexpr double kCrossfadeSeconds = 0.004;
  using Row = std::array<float, kPartials>;

  double sampleRate_;
  int running_ = kPartials, wanted_ = 0;
  double crossfade_ = 0;   // 1 to 0 while the sound from before a restart leaves
  Levels old_;             // that sound's levels
  Row startCos_{}, startSin_{}, cos_{}, sin_{}, turnCos_{}, turnSin_{};
  Row leftRe_{}, leftIm_{}, rightRe_{}, rightIm_{}, stepLeftRe_{}, stepLeftIm_{}, stepRightRe_{}, stepRightIm_{};
};

}  // namespace wax::orrery
