// Piano 3, part 1 of 3: the strings and hammer of one key.
//
// Every partial of every string is one decaying oscillator, a complex number that turns and shrinks. The two or three strings of a key meet
// on the bridge, whose give (measured on the simulated soundboard, kBridgeRe/Im) couples them: moving together they lose their energy to the
// board quickly, against each other hardly at all. That gives the two-stage decay and the beating by itself. The coupling is worked out once
// when a note starts, so afterwards each oscillator runs on its own.
// The hammer is a mass on a nonlinear felt spring, stepped two to four times a sample against the moving strings while it touches them.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

#include "nodes/piano3_tables.inc"
#include "nodes/shared_dsp.h"

namespace wax::piano3 {

inline constexpr int kLowestKey = 21, kKeys = 88;
inline constexpr int kLanes = 8;            // oscillators are run eight at a time

struct StringSettings {
  double tune = 0;       // semitones
  double detune = 1;     // times the key's own
  double decay = 1;      // times the key's own
  double bright = 0;     // -1 to 1: how long the high partials last
  double hard = 0;       // -1 to 1: the felt
  bool soft = false;     // the soft pedal: the hammer misses a string
  bool eco = false;

  bool operator==(const StringSettings&) const = default;
};

class KeyStrings {
public:
  struct Oscillator { std::complex<double> rate, push, felt, out; };   // `push`: what a force on the hammer's place does to it; `felt`: its share in the string's speed there

  // `scratch` is lent by the piano for working a key out, so that nothing is allocated while it plays.
  KeyStrings(int key, double sampleRate, std::vector<Oscillator>& scratch) : key_(key), sampleRate_(sampleRate), made_(&scratch) {
    const std::size_t most = static_cast<std::size_t>((kFirstPartial[index() + 1] - kFirstPartial[index()]) * 6 + kLanes);
    made_->reserve(std::max(made_->capacity(), most));
    for (std::vector<float>* v : {&re_, &im_, &turnRe_, &turnIm_, &fineRe_, &fineIm_, &pushRe_, &pushIm_, &feltRe_, &feltIm_, &outRe_, &outIm_}) v->reserve(most);
  }

  bool ready(const StringSettings& settings) const { return prepared_ > 0 && settings == settings_; }

  bool sounding() const { return count_ > 0; }
  bool hammerOn() const { return hammerOn_; }

  // Strikes the key. Strings that still ring are struck as they are.
  void strike(double velocity, const StringSettings& settings) {
    if (!ready(settings)) prepare(settings);
    count_ = prepared_;
    hammerSpeed_ = speedFor(velocity);
    hammerPlace_ = stringPlace_ = force_ = 0;
    hammerAge_ = 0;
    hammerOn_ = true;
  }

  void silence() {
    std::fill(re_.begin(), re_.end(), 0.0f);
    std::fill(im_.begin(), im_.end(), 0.0f);
    count_ = 0;
    hammerOn_ = false;
  }

  // The force on the bridge, sample by sample. `damping`: what the damper leaves of the swing each sample (1: it is up).
  void run(float* force, int n, float damping) {
    int i = 0;
    for (; i < n && hammerOn_; i++) force[i] = hammerSample();
    const std::size_t count = static_cast<std::size_t>(count_);
    float *swingRe = re_.data(), *swingIm = im_.data();
    const float *turnRe = turnRe_.data(), *turnIm = turnIm_.data(), *outRe = outRe_.data(), *outIm = outIm_.data();
    for (; i < n; i++) {
      float sum[kLanes] = {};
      for (std::size_t k = 0; k < count; k += kLanes) {
        for (std::size_t lane = 0; lane < kLanes; lane++) {
          const std::size_t o = k + lane;
          const float a = (swingRe[o] * turnRe[o] - swingIm[o] * turnIm[o]) * damping, b = (swingRe[o] * turnIm[o] + swingIm[o] * turnRe[o]) * damping;
          swingRe[o] = a;
          swingIm[o] = b;
          sum[lane] += a * outRe[o] - b * outIm[o];
        }
      }
      float total = 0;
      for (const float s : sum) total += s;
      force[i] = total;
    }
    if (!hammerOn_) retire();
  }

  // Works the key out for these settings: some tenths of a millisecond, so the piano does it ahead of time, key by key.
  void prepare(const StringSettings& settings);

private:
  using Complex = std::complex<double>;

  template <typename Table>
  double of(const Table& table, int column = 0, int columns = 1) const { return table[static_cast<std::size_t>(index() * columns + column)]; }
  int index() const { return key_ - kLowestKey; }

  double speedFor(double velocity) const {
    static constexpr double kAt[5] = {0.05, 0.19, 0.5, 0.81, 1};
    const double v = std::clamp(velocity, 0.02, 1.0);
    int i = 0;
    while (i < 3 && v > kAt[i + 1]) i++;
    const double a = (v - kAt[i]) / (kAt[i + 1] - kAt[i]);
    return std::exp(std::log(of(kHammerSpeed, i, 5)) * (1 - a) + std::log(of(kHammerSpeed, i + 1, 5)) * a);
  }

  // A steady random number for a partial of a string: every string has small flaws of its own, always the same ones.
  double flaw(int partial, int string) const {
    std::uint32_t x = static_cast<std::uint32_t>(key_ * 7919 + partial * 104729 + string * 1299709 + 12345);
    double sum = 0;
    for (int i = 0; i < 4; i++) {
      x ^= x << 13; x ^= x >> 17; x ^= x << 5;
      sum += x / 4294967296.0 - 0.5;
    }
    return sum * 1.732;   // (about a normal distribution)
  }

  // Loss per second of a partial, apart from what the bridge takes.
  double lossAt(double hz) const {
    static const double kCentres[5] = {std::log2(80.0), std::log2(250.0), std::log2(640.0), std::log2(1600.0), std::log2(3900.0)};
    const double octave = std::log2(hz);
    int i = 0;
    while (i < 3 && octave > kCentres[i + 1]) i++;
    const double a = std::clamp((octave - kCentres[i]) / (kCentres[i + 1] - kCentres[i]), 0.0, 1.0);
    const double band = of(kBandLoss, i, 5) * (1 - a) + of(kBandLoss, i + 1, 5) * a;
    const double tilt = std::exp2(-settings_.bright * std::clamp(std::log2(hz / 500), 0.0, 4.0));
    return std::max(0.02, (of(kLoss1) + of(kLoss2) * hz + of(kLoss3) * hz * hz + band) * tilt);
  }

  static double sinc(double x) { return x == 0 ? 1 : std::sin(kPi * x) / (kPi * x); }

  // The strings of a key that share a bridge, for one partial. Their matrix is a diagonal plus the same number everywhere, so its modes
  // come from a short polynomial (one root per string) and each mode is 1 / (own rate - root) on every string.
  static void addCoupled(std::vector<Oscillator>& made, const std::array<Complex, 3>& own, const std::array<double, 3>& share, int strings, Complex bond,
                         double reach, double perForce, double toBridge) {
    const std::size_t count = static_cast<std::size_t>(strings);
    std::array<Complex, 3> root{};
    const Complex centre = own[0];
    if (count == 1) root[0] = own[0] + bond;
    else {
      std::array<Complex, 3> d{};
      for (std::size_t i = 0; i < count; i++) d[i] = own[i] - centre;
      const auto value = [&](Complex x) {
        Complex all = 1, sum = 0;
        for (std::size_t i = 0; i < count; i++) { Complex others = 1; for (std::size_t j = 0; j < count; j++) if (j != i) others *= x - d[j]; sum += others; all *= x - d[i]; }
        return all - bond * sum;
      };
      const double size = std::abs(bond) * strings + std::abs(d[1]) + std::abs(d[2]) + 1e-6;
      for (std::size_t i = 0; i < count; i++) root[i] = size * std::pow(Complex(0.4, 0.9), static_cast<double>(i + 1));
      for (int pass = 0; pass < 60; pass++) {   // all roots together (Durand-Kerner)
        double moved = 0;
        for (std::size_t i = 0; i < count; i++) {
          Complex below = 1;
          for (std::size_t j = 0; j < count; j++) if (j != i) below *= root[i] - root[j];
          const Complex step = value(root[i]) / below;
          root[i] -= step;
          moved = std::max(moved, std::abs(step));
        }
        if (moved < 1e-9 * size) break;
      }
      for (std::size_t i = 0; i < count; i++) root[i] += centre;
    }
    for (std::size_t m = 0; m < count; m++) {
      std::array<Complex, 3> shape{};
      Complex square = 0;
      for (std::size_t i = 0; i < count; i++) {
        Complex gap = root[m] - own[i];
        if (std::abs(gap) < 1e-9) gap = 1e-9;
        shape[i] = count == 1 ? Complex(1) : 1.0 / gap;
        square += shape[i] * shape[i];
      }
      const Complex scale = 1.0 / std::sqrt(square);
      Oscillator o;
      o.rate = root[m];
      Complex struck = 0, sum = 0;
      for (std::size_t i = 0; i < count; i++) { struck += shape[i] * scale * share[i]; sum += shape[i] * scale; }
      o.push = struck * reach * perForce;
      o.felt = struck * reach / static_cast<double>(strings);
      o.out = Complex(0, -1) * toBridge * sum;
      made.push_back(o);
    }
  }

  // Keeps the swing of strings that still sound when only the settings changed (the same partials, turned a little faster or slower).
  void store(const std::vector<Oscillator>& made) {
    const std::size_t size = (made.size() + kLanes - 1) / kLanes * kLanes;
    const bool same = size == re_.size();
    for (std::vector<float>* v : {&turnRe_, &turnIm_, &fineRe_, &fineIm_, &pushRe_, &pushIm_, &feltRe_, &feltIm_, &outRe_, &outIm_}) v->assign(size, 0.0f);
    if (!same) { re_.assign(size, 0.0f); im_.assign(size, 0.0f); }
    for (std::size_t i = 0; i < made.size(); i++) {
      const Oscillator& o = made[i];
      const Complex turn = std::exp(o.rate / sampleRate_), fine = std::exp(o.rate / (sampleRate_ * steps_)), push = o.push / (sampleRate_ * steps_);
      turnRe_[i] = static_cast<float>(turn.real()); turnIm_[i] = static_cast<float>(turn.imag());
      fineRe_[i] = static_cast<float>(fine.real()); fineIm_[i] = static_cast<float>(fine.imag());
      pushRe_[i] = static_cast<float>(push.real()); pushIm_[i] = static_cast<float>(push.imag());
      feltRe_[i] = static_cast<float>(o.felt.real()); feltIm_[i] = static_cast<float>(o.felt.imag());
      outRe_[i] = static_cast<float>(o.out.real()); outIm_[i] = static_cast<float>(o.out.imag());
    }
    prepared_ = static_cast<int>(size);
  }

  float hammerSample() {
    const double step = 1 / (sampleRate_ * steps_), mass = of(kHammerMass), power = of(kFeltPower), felt = of(kFeltStiffness) * std::exp2(settings_.hard * 3);
    const std::size_t count = static_cast<std::size_t>(count_);
    float *re = re_.data(), *im = im_.data();
    const float *turnRe = fineRe_.data(), *turnIm = fineIm_.data(), *pushRe = pushRe_.data(), *pushIm = pushIm_.data(), *feltRe = feltRe_.data(), *feltIm = feltIm_.data();
    for (int u = 0; u < steps_; u++) {
      const float f = static_cast<float>(force_);
      float sum[kLanes] = {};
      for (std::size_t k = 0; k < count; k += kLanes) {
        for (std::size_t lane = 0; lane < kLanes; lane++) {
          const std::size_t o = k + lane;
          const float a = re[o] * turnRe[o] - im[o] * turnIm[o] + pushRe[o] * f, b = re[o] * turnIm[o] + im[o] * turnRe[o] + pushIm[o] * f;
          re[o] = a;
          im[o] = b;
          sum[lane] += a * feltRe[o] - b * feltIm[o];
        }
      }
      double stringSpeed = 0;
      for (const float s : sum) stringSpeed += s;
      const double squeeze = hammerPlace_ - stringPlace_;
      force_ = squeeze > 0 ? felt * std::pow(squeeze, power) : 0;
      hammerSpeed_ -= force_ / mass * step;
      hammerPlace_ += hammerSpeed_ * step;
      stringPlace_ += stringSpeed * step;
    }
    hammerAge_++;
    if (hammerAge_ > 0.03 * sampleRate_ || (hammerAge_ > 40 && hammerPlace_ - stringPlace_ < -1e-3)) hammerOn_ = false;
    float sum[kLanes] = {};
    for (std::size_t k = 0; k < count; k += kLanes)
      for (std::size_t lane = 0; lane < kLanes; lane++) sum[lane] += re_[k + lane] * outRe_[k + lane] - im_[k + lane] * outIm_[k + lane];
    float out = 0;
    for (const float x : sum) out += x;
    return out;
  }

  // The high partials die first: those at the end of the list that have fallen silent are no longer run.
  void retire() {
    while (count_ > 0) {
      float loudest = 0;
      for (int o = count_ - kLanes; o < count_; o++) {
        const std::size_t i = static_cast<std::size_t>(o);
        loudest = std::max(loudest, (std::abs(re_[i]) + std::abs(im_[i])) * (std::abs(outRe_[i]) + std::abs(outIm_[i])));
      }
      if (loudest > kSilent) break;
      for (int o = count_ - kLanes; o < count_; o++) re_[static_cast<std::size_t>(o)] = im_[static_cast<std::size_t>(o)] = 0;
      count_ -= kLanes;
    }
  }

  static constexpr float kSilent = 2e-6f;

  int key_;
  double sampleRate_;
  std::vector<Oscillator>* made_;
  StringSettings settings_;
  int steps_ = key_ < 60 ? 2 : key_ < 76 ? 3 : 4;   // hammer steps per sample: the hard, light hammers of the treble need the most
  int prepared_ = 0, count_ = 0;   // oscillators made, and still running
  std::vector<float> re_, im_, turnRe_, turnIm_, fineRe_, fineIm_, pushRe_, pushIm_, feltRe_, feltIm_, outRe_, outIm_;
  double hammerSpeed_ = 0, hammerPlace_ = 0, stringPlace_ = 0, force_ = 0;
  int hammerAge_ = 0;
  bool hammerOn_ = false;
};

inline void KeyStrings::prepare(const StringSettings& settings) {
  settings_ = settings;
  const int strings = static_cast<int>(of(kStrings));
  const double nominal = 440 * std::exp2((key_ - 69) / 12.0), f0 = nominal * std::exp2(settings.tune / 12);
  const double length = of(kLength), weight = of(kWeight), impedance = weight * 2 * length * nominal, stiffness = of(kInharmonicity);
  std::array<double, 3> share{};
  double shares = 0;
  for (int s = 0; s < strings; s++) { share[static_cast<std::size_t>(s)] = settings.soft && s == strings - 1 && strings > 1 ? 0.15 : of(kStringShare, s, 3); shares += share[static_cast<std::size_t>(s)]; }
  for (double& s : share) s *= strings / shares;

  const int first = kFirstPartial[index()], partials = kFirstPartial[index() + 1] - first;
  const double top = std::min(settings.eco ? 9000.0 : 17000.0, 0.45 * sampleRate_);
  std::vector<Oscillator>& made = *made_;
  made.clear();
  for (int n = 1; n <= partials; n++) {
    const double hz = f0 * n * std::sqrt((1 + stiffness * n * n) / (1 + stiffness));
    if (hz > top) break;
    const std::size_t at = static_cast<std::size_t>(first + n - 1);
    const Complex give(kBridgeRe[at] * 1e-6, kBridgeIm[at] * 1e-6);
    const double gain = std::pow(10.0, kPartialGain[at] / 2000.0), loss = lossAt(hz) / settings.decay;
    const double reach = std::sin(kPi * n * of(kStrikePlace)) * sinc(n * 0.011 / length);   // how well the hammer reaches this partial
    const double sign = (n & 1) ? -1 : 1;
    std::array<Complex, 3> own;
    std::array<double, 3> turn{};
    for (int s = 0; s < strings; s++) {
      const std::size_t i = static_cast<std::size_t>(s);
      const double cents = settings.detune * (of(kDetune, s, 3) + of(kOwnCents) * flaw(n, s) + 865 * of(kOwnStiffness) * stiffness * n * n * flaw(0, s));
      turn[i] = kTwoPi * hz * std::exp2(cents / 1200);
      own[i] = Complex(-loss, turn[i]);
    }
    const double taken = 2 * f0 * impedance / settings.decay;
    addCoupled(made, own, share, strings, -taken * give, reach, 2 / (weight * length) / strings, impedance * sign * gain);
    if (!settings.eco) {   // the sideways swing: the bridge hardly gives that way, so it rings on
      for (int s = 0; s < strings; s++) {
        const std::size_t i = static_cast<std::size_t>(s);
        Oscillator o;
        o.rate = Complex(-loss - taken * 0.06 * std::abs(give), turn[i] * std::exp2(0.4 / 1200));
        o.push = share[i] * reach * 2 / (weight * length) / strings * of(kSideways);
        o.out = -impedance * sign * gain * of(kSideways);
        made.push_back(o);
      }
    }
  }
  store(made);
}

}  // namespace wax::piano3
