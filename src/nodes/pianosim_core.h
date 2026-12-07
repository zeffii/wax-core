// PianoSim: a piano built the way the physics papers build it, as separate parts that can be used on their own.
//
//   hammer        a mass on a nonlinear felt spring (force = K * compression^p, p from 2.3 in the bass to 3.3 in the treble). It is
//                 solved together with the string, a few steps per sample: the string's velocity under the hammer pushes back on
//                 the felt, so a hard blow is shorter and brighter by itself, and a key struck while its strings still move sounds
//                 different from one struck on still strings. The note's velocity is the hammer's speed.
//   strings       one, two or three per key (by register), each a digital waveguide: one delay loop holding the waves going both
//                 ways, with the hammer reading and driving them at its strike point. At the bridge end of the loop sit
//                   a 3-tap linear-phase FIR (the loss filter: the highs die sooner than the lows),
//                   a chain of first-order allpasses (dispersion: the stiff string's partials run sharp, f_n = n f0 sqrt(1 + B n^2);
//                   their one coefficient is found when the note starts so that partial k_ref lands where B puts it), and
//                   a first-order allpass for the fractional part of the length (tuning).
//                 The strings of a key are detuned a few cents, so they beat; one of them loses its energy sooner (the prompt sound).
//   longitudinal  the string stretches as it swings, so its tension follows the square of its motion (Bank & Sujbert): that square
//                 drives the longitudinal part one way only. A 31-tap FIR bandpass passes its forced part (the phantom partials around
//                 the longitudinal band) and three resonators ring at the longitudinal modes (the free part). It is the metallic bite
//                 of the bass and fades out towards the middle of the keyboard.
//   soundboard    everything after the bridge is linear, so it is kept apart from the strings: in the complete pianosim a small modal
//                 body per voice; on its own (the soundboard node, after the voices) one FIR body shared by every note, run at two
//                 rates: the low band, where the body's long resonances are, at a quarter of the sample rate.
//
// Units: the waves are string velocities (m/s), the hammer in metres and kilograms; the output is the force on the bridge, scaled.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

#include "nodes/shared_dsp.h"

namespace wax::pianosim {

inline constexpr int kMaxStrings = 3;
inline constexpr int kMaxDispersion = 12;     // allpass stages at most
inline constexpr int kHammerSteps = 4;        // hammer steps per sample
inline constexpr int kLongTaps = 31;          // the longitudinal FIR
inline constexpr int kLongModes = 3;
inline constexpr int kBodyModes = 40;         // the modal body of the complete pianosim

// What a key's strings and hammer are, from its MIDI number and the knobs that shape them.
struct KeyModel {
  double f0 = 440;
  int strings = 3;
  double inharmonicity = 0;   // B
  double hammerMass = 0.008;  // kg
  double feltK = 4.5e9;       // N / m^p
  double feltP = 2.5;
  double impedance = 4;       // N s / m, of one string
  double t60 = 10;            // seconds, the after sound
  double longWeight = 0;      // how much longitudinal sound this key has (bass 1, middle and up 0)
  double longFreq = 1000;     // Hz, the first longitudinal mode
  bool damped = true;         // the top keys have no dampers
};

inline KeyModel keyModel(double midi, double hard, double inharm, double decay) {
  KeyModel k;
  const double m = std::clamp(midi, 21.0, 108.0), t = (m - 21) / 87;
  k.f0 = 440 * std::pow(2.0, (midi - 69) / 12);
  k.strings = m < 29 ? 1 : m < 41 ? 2 : 3;
  k.inharmonicity = 0.55e-4 * std::pow(10.0, 0.0225 * (m - 21)) * 2 * inharm;   // about 4e-4 at middle C, as measured
  k.hammerMass = 0.011 * (1 - t) + 0.0045 * t;
  k.feltP = 2.3 + 1.0 * t;
  // the felt's stiffness at 1 mm of compression: soft in the bass, hard in the treble, and `hard` moves it 3 octaves either way
  const double k1 = 1.2e5 * std::pow(10.0, 1.1 * t) * std::pow(2.0, (hard - 0.5) * 6);
  k.feltK = k1 / (k.feltP * std::pow(1e-3, k.feltP - 1));
  k.impedance = 14 * std::pow(0.11, t);
  k.t60 = std::clamp(decay * std::pow(2.0, -(m - 60) / 14), 0.4, decay * 4);
  k.longWeight = std::clamp((72 - m) / 36, 0.0, 1.0);   // strongest in the bass, gone by C5 (the precursor reaches the tenor too)
  k.longFreq = std::clamp(17 * k.f0, 500.0, 3500.0);
  k.damped = m < 89;
  return k;
}

// One first-order allpass, y = a x + x1 - a y1 (written with one state).
struct Allpass1 {
  double a = 0, z = 0;
  double step(double x) { const double y = a * x + z; z = x - a * y; return y; }
};

// The phase delay of a first-order allpass with coefficient a at w radians per sample, in samples.
inline double allpassDelay(double a, double w) {
  const std::complex<double> e = std::polar(1.0, -w);
  const std::complex<double> h = (a + e) / (1.0 + a * e);
  double phase = std::arg(h);
  if (phase > 0) phase -= kTwoPi;
  return -phase / w;
}

// One string: the delay loop, its loss FIR, its dispersion chain and its tuning allpass. Memory is taken once, for the longest string.
class StringLoop {
public:
  void reserve(std::size_t samples) {
    std::size_t size = 1;
    while (size < samples + 8) size <<= 1;
    buffer_.assign(size, 0.0);
    mask_ = size - 1;
  }

  // Tunes the loop to `freq` Hz with inharmonicity B, the after sound falling 60 dB in t60 seconds, `dull` (0..0.25) the loss FIR's
  // pull on the highs, `stages` dispersion allpasses at most. The hammer sits at `pos` (fraction of the length from the agraffe).
  void tune(double fs, double freq, double B, double t60, double dull, int stages, double pos) {
    const double f1 = freq * std::sqrt(1 + B), total = fs / f1;   // the loop's whole delay at the fundamental, in samples
    lossA_ = dull;
    lossG_ = std::pow(10.0, -3.0 / (t60 * freq));
    damp_ = 1;
    // dispersion: as many stages as the loop has room for, their coefficient found by bisection so partial kRef sits where B puts it
    stages_ = 0;
    const int kRef = std::clamp(static_cast<int>(std::floor(std::min(4000.0, fs * 0.2) / freq)), 0, 24);
    if (B > 1e-7 && kRef >= 2) {
      for (int n = std::min(stages, kMaxDispersion); n >= 1 && stages_ == 0; n--) {
        const double wRef = kTwoPi * kRef * freq * std::sqrt(1 + B * kRef * kRef) / fs, w1 = kTwoPi * f1 / fs;
        const double wanted = kRef * fs / (kRef * freq * std::sqrt(1 + B * kRef * kRef));   // the loop delay partial kRef needs
        double lo = -0.95, hi = 0;
        for (int it = 0; it < 40; it++) {   // more negative a: more delay at the lows than the highs, partials sharper
          const double a = 0.5 * (lo + hi);
          const double rest = total - 1 - n * allpassDelay(a, w1);            // what the line and the tuning allpass must make up
          const double atRef = rest + 1 + n * allpassDelay(a, wRef);          // the loop's delay at partial kRef
          if (atRef > wanted) hi = a; else lo = a;
        }
        const double a = 0.5 * (lo + hi), rest = total - 1 - n * allpassDelay(a, w1);
        if (rest >= 4) { stages_ = n; dispA_ = a; }
      }
    }
    for (int i = 0; i < kMaxDispersion; i++) { disp_[static_cast<std::size_t>(i)].a = dispA_; }
    const double rest = total - 1 - stages_ * (stages_ ? allpassDelay(dispA_, kTwoPi * f1 / fs) : 0);
    length_ = std::max(2, static_cast<int>(std::floor(rest - 0.5)));
    const double frac = rest - length_;
    tuneAp_.a = (1 - frac) / (1 + frac);
    const double half = 0.5 * length_, h = std::clamp(pos, 0.02, 0.5) * half;
    lagNear_ = std::clamp(static_cast<int>(std::lround(half - h)), 1, length_ - 1);   // the waves passing the hammer on their way to the agraffe
    lagFar_ = std::clamp(static_cast<int>(std::lround(half + h)), 1, length_ - 1);    // and coming back from it
  }

  void clear() { std::fill(buffer_.begin(), buffer_.end(), 0.0); x1_ = x2_ = 0; for (auto& d : disp_) d.z = 0; tuneAp_.z = 0; }

  // The string's velocity under the hammer, from the waves passing there now.
  double atHammer() const { return buffer_[(write_ - lagNear_) & mask_] + buffer_[(write_ - lagFar_) & mask_]; }
  // The hammer's push: each of the two waves passing it gets `v` added.
  void drive(double v) { buffer_[(write_ - lagNear_) & mask_] += v; buffer_[(write_ - lagFar_) & mask_] += v; }
  // The damper: from now on the loop loses `damp` of its amplitude per round trip on top of the string's own loss (1: none).
  void setDamp(double damp) { damp_ = damp; }

  // One sample: the wave arriving at the bridge (returned: what the bridge feels) goes through the loop's filters and on round.
  double step() {
    const double x = buffer_[(write_ - static_cast<std::size_t>(length_)) & mask_];
    double y = lossG_ * damp_ * (lossA_ * x + (1 - 2 * lossA_) * x1_ + lossA_ * x2_);   // linear-phase FIR: one sample of delay
    x2_ = x1_; x1_ = x;
    for (int i = 0; i < stages_; i++) y = disp_[static_cast<std::size_t>(i)].step(y);
    y = tuneAp_.step(y);
    buffer_[write_ & mask_] = y;
    write_++;
    return x;
  }

private:
  std::vector<double> buffer_;
  std::size_t mask_ = 0, write_ = 0;
  int length_ = 2, lagNear_ = 1, lagFar_ = 1, stages_ = 0;
  double lossA_ = 0.05, lossG_ = 0.999, damp_ = 1, x1_ = 0, x2_ = 0, dispA_ = 0;
  std::array<Allpass1, kMaxDispersion> disp_{};
  Allpass1 tuneAp_;
};

// A resonator with unit gain at its peak: rings at `freq` and falls 60 dB in t60 seconds.
struct Resonator {
  double b0 = 0, a1 = 0, a2 = 0, y1 = 0, y2 = 0, x1 = 0;
  void set(double fs, double freq, double t60) {
    const double r = std::pow(10.0, -3.0 / (t60 * fs)), w = kTwoPi * std::min(freq, fs * 0.45) / fs;
    a1 = 2 * r * std::cos(w);
    a2 = -r * r;
    b0 = (1 - r * r) * 0.5;
  }
  double step(double x) { const double y = b0 * (x - x1) + a1 * y1 + a2 * y2; x1 = x; y2 = y1; y1 = y; return y; }
  void clear() { y1 = y2 = x1 = 0; }
};

// The longitudinal part: the squared motion (tension) through a FIR bandpass (forced) and three resonators (free).
class Longitudinal {
public:
  void set(double fs, double freq) {
    const double lo = std::min(0.8 * freq, fs * 0.4) / fs, hi = std::min(4 * freq, fs * 0.45) / fs;
    const int mid = kLongTaps / 2;
    const auto lowpass = [](double fc, double n) { return n == 0 ? 2 * fc : std::sin(kTwoPi * fc * n) / (kPi * n); };   // ideal, cutoff fc
    for (int i = 0; i < kLongTaps; i++) {   // windowed-sinc bandpass: the difference of two lowpasses, Blackman window
      const double n = i - mid, w = 0.42 - 0.5 * std::cos(kTwoPi * i / (kLongTaps - 1)) + 0.08 * std::cos(2 * kTwoPi * i / (kLongTaps - 1));
      taps_[static_cast<std::size_t>(i)] = (lowpass(hi, n) - lowpass(lo, n)) * w;
    }
    for (int k = 0; k < kLongModes; k++) modes_[static_cast<std::size_t>(k)].set(fs, freq * (k + 1) * (1 + 0.003 * k), 0.35 / (k + 1));
  }
  void clear() { history_.fill(0); at_ = 0; dc_ = 0; for (auto& m : modes_) m.clear(); }
  double step(double tension) {
    dc_ += 0.001 * (tension - dc_);   // the steady stretch carries no sound
    const double x = tension - dc_;
    history_[static_cast<std::size_t>(at_)] = x;
    double forced = 0;
    for (int i = 0; i < kLongTaps; i++) forced += taps_[static_cast<std::size_t>(i)] * history_[static_cast<std::size_t>((at_ - i + kLongTaps) % kLongTaps)];
    at_ = (at_ + 1) % kLongTaps;
    double free = 0;
    for (auto& m : modes_) free += m.step(x);
    return forced + 3 * free;
  }

private:
  std::array<double, kLongTaps> taps_{}, history_{};
  int at_ = 0;
  double dc_ = 0;
  std::array<Resonator, kLongModes> modes_{};
};

// A small wooden body: resonances spread from 70 Hz to 4 kHz, the low ones ringing longest (the complete pianosim's own soundboard).
class ModalBody {
public:
  // `decay` scales how long the modes ring (1: as built; the treble's short, stiff stretch of bridge rings the body less long)
  void set(double fs, std::uint32_t seed, double decay = 1) {
    // a soundboard, not a box: many modes, closely and unevenly spaced, broad (low Q) and quick to die, of either sign at random,
    // with a gentle tilt and the lowest held back. Few strong, narrow low modes of alternating sign (as it was) make a guitar's body.
    for (int i = 0; i < kBodyModes; i++) {
      seed = seed * 1664525u + 1013904223u;
      const double jitter = (static_cast<double>(seed >> 8) / 16777216.0 - 0.5) * 0.6;
      const double u = (i + 0.5 + jitter) / kBodyModes, freq = 55 * std::pow(5000.0 / 55, u);
      modes_[static_cast<std::size_t>(i)].set(fs, freq, 0.09 * std::pow(0.12, u) * decay);
      seed = seed * 1664525u + 1013904223u;
      const double sign = (seed >> 31) ? -1.0 : 1.0, low = 1 - std::exp(-freq / 220);
      gains_[static_cast<std::size_t>(i)] = sign * std::pow(freq / 70, -0.15) * low * kLevel;
    }
  }
  void clear() { for (auto& m : modes_) m.clear(); }
  double step(double x) {
    double y = 0;
    for (int i = 0; i < kBodyModes; i++) y += gains_[static_cast<std::size_t>(i)] * modes_[static_cast<std::size_t>(i)].step(x);
    return y;
  }

private:
  static constexpr double kLevel = 0.9;   // (keeps the body about as loud as the eighteen-mode one was)
  std::array<Resonator, kBodyModes> modes_{};
  std::array<double, kBodyModes> gains_{};
};

// The noises of the strike that are not the string (Askenfelt, "Observations on the transient components of the piano tone"):
//   knock  the hammer hitting the strings: one short click (a half-sine push, shorter the harder the blow, as the felt stiffens)
//          ringing two brief resonances of the plate; no noise. Strongest in the treble, louder the faster the blow
//   thump  the key hitting the keybed: a dull wooden knock (a few low resonances of the keybed and frame). At about mezzo forte
//          it lands with the strike; the harder the blow, the later it comes after it (up to 15 ms), as measured.
// Both go into the soundboard with the strings, as on the instrument.
class StrikeNoise {
public:
  void set(double fs) {
    fs_ = fs;
    const double freqs[kThumpModes] = {95, 210, 520, 1250}, t60s[kThumpModes] = {0.09, 0.07, 0.045, 0.025};
    for (int i = 0; i < kThumpModes; i++) thump_[static_cast<std::size_t>(i)].set(fs, freqs[i], t60s[i]);
    ping_[0].set(fs, 1850, 0.018);
    ping_[1].set(fs, 3400, 0.010);
  }
  void clear() { for (auto& m : thump_) m.clear(); for (auto& m : ping_) m.clear(); knockLeft_ = thumpWait_ = thumpLeft_ = 0; }

  // A key is struck: `speed` 0..1 (the blow's strength), `midi` its key.
  void strike(double speed, double midi, double knock, double thump) {
    const double treble = std::clamp((midi - 21) / 87, 0.0, 1.0);
    knockAmp_ = knock * std::pow(speed, 2.0) * (0.3 + 0.7 * treble) * kKnockScale;
    knockLength_ = std::max(2.0, (1.2 - 0.8 * speed) * 0.001 * fs_);   // 1.2 ms soft to 0.4 ms at a full blow
    knockLeft_ = static_cast<int>(knockLength_);
    knockAge_ = 0;
    thumpAmp_ = thump * std::pow(speed, 1.8) * kThumpScale;
    thumpWait_ = static_cast<int>(std::clamp((speed - 0.55) * 0.035, 0.0, 0.015) * fs_);
    thumpLeft_ = static_cast<int>(0.002 * fs_);   // a 2 ms push into the keybed
    thumpAge_ = 0;
  }

  double step() {
    double x = 0;
    double click = 0;
    if (knockLeft_ > 0) {
      knockLeft_--;
      click = std::sin(kPi * knockAge_++ / knockLength_) * knockAmp_;
    }
    x += 0.3 * click + ping_[0].step(click) + 0.6 * ping_[1].step(click);   // the click itself, and the plate it rings
    double push = 0;
    if (thumpWait_ > 0) thumpWait_--;
    else if (thumpLeft_ > 0) {
      const double total = 0.002 * fs_;
      push = std::sin(kPi * thumpAge_++ / total) * thumpAmp_;
      thumpLeft_--;
    }
    for (int i = 0; i < kThumpModes; i++) x += thump_[static_cast<std::size_t>(i)].step(push) * (i == 0 ? 1.0 : 0.7 / i);
    return x;
  }

private:
  static constexpr int kThumpModes = 4;
  static constexpr double kKnockScale = 300, kThumpScale = 480;   // against the strings' bridge force at a full blow
  double fs_ = 48000, knockAmp_ = 0, thumpAmp_ = 0, knockAge_ = 0, thumpAge_ = 0, knockLength_ = 20;
  int knockLeft_ = 0, thumpWait_ = 0, thumpLeft_ = 0;
  std::array<Resonator, kThumpModes> thump_{};
  std::array<Resonator, 2> ping_{};
};

// The sparkle: a burst of brightness just after the strike. For the first 1.5 ms the sound is left as it is (the hammer's own
// transient), then within 3 ms the highs above the note's upper partials are pushed up and slightly saturated (tanh: the louder the
// note, the more it adds partials of its own), and the push dies away smoothly. How long it lasts follows the pitch, as the high
// partials of a real string die sooner the higher it is: about 60 ms at middle C, 180 ms at the bottom, 15 ms at the top (times
// `length`, 0.25 to 4).
class AttackSparkle {
public:
  void strike(double fs, double f0, double speed, double amount, double length) {
    fs_ = fs;
    age_ = 0;
    const double fc = std::clamp(5 * f0, 1500.0, 7000.0);
    hpPole_ = std::exp(-kTwoPi * fc / fs);
    hold_ = 0.0015 * fs;
    rise_ = 0.003 * fs;
    const double ms = std::clamp(60 * std::sqrt(261.6 / f0), 15.0, 180.0) * length;
    fall_ = std::exp(-1 / (ms * 0.001 * fs));
    peak_ = amount * (0.4 + 0.6 * speed) * 3;   // up to about +12 dB on the highs at a full blow
    env_ = 0;
  }
  void clear() { lp1_ = lp2_ = 0; env_ = 0; age_ = 1e12; }

  double step(double x) {
    // the highs: x minus two one-pole lowpasses at the corner (a gentle highpass)
    lp1_ = x + hpPole_ * (lp1_ - x);
    lp2_ = lp1_ + hpPole_ * (lp2_ - lp1_);
    const double high = x - lp2_;
    if (peak_ <= 0 || age_ > 4 * fs_) return x;
    age_++;
    if (age_ < hold_) return x;
    if (age_ < hold_ + rise_) env_ = peak_ * (age_ - hold_) / rise_;
    else env_ *= fall_;
    if (env_ < 1e-5) return x;
    const double drive = 1.0 / 12;   // (the bridge force of a loud note runs to some tens: tanh bites on the loud ones)
    return x + env_ * std::tanh(high * drive) / drive;
  }

private:
  double fs_ = 48000, age_ = 1e12, hold_ = 72, rise_ = 144, fall_ = 0.999, peak_ = 0, env_ = 0, hpPole_ = 0.5, lp1_ = 0, lp2_ = 0;
};

// The dense part of the soundboard: Van Duyne and Smith build the soundboard's response as noise that decays faster in the highs.
// Here it is a small feedback delay network (four lines, 3 to 9 ms, a Householder matrix) with a lowpass in each line, so the
// highs die first: thousands of overlapping resonances, where the modal body has eighteen. Its echo density is what a piano's
// board and frame give the onset.
class DenseBoard {
public:
  void set(double fs) {
    const double ms[kLines] = {3.13, 4.71, 6.37, 8.93};
    std::size_t size = 1;
    while (size < static_cast<std::size_t>(0.01 * fs) + 4) size <<= 1;
    for (int i = 0; i < kLines; i++) {
      Line& l = lines_[static_cast<std::size_t>(i)];
      l.buffer.assign(size, 0.0);
      l.length = static_cast<int>(ms[i] * 0.001 * fs);
    }
    mask_ = size - 1;
    fs_ = fs;
    tune(0.32, 2500);
  }
  // How long it rings (seconds for the low end to fall 60 dB) and where the highs start dying sooner (Hz). The bass's board is
  // short and dark; for the treble it is tuned towards a plate: longer and brighter.
  void tune(double t60, double corner) {
    for (auto& l : lines_) l.gain = std::pow(10.0, -3.0 * l.length / (t60 * fs_));
    damp_ = std::exp(-kTwoPi * corner / fs_);
  }
  void clear() { for (auto& l : lines_) { std::fill(l.buffer.begin(), l.buffer.end(), 0.0); l.lp = 0; } }
  double step(double x) {
    std::array<double, kLines> out{};
    double sum = 0;
    for (int i = 0; i < kLines; i++) {
      Line& l = lines_[static_cast<std::size_t>(i)];
      const double y = l.buffer[(at_ - static_cast<std::size_t>(l.length)) & mask_];
      l.lp = y + damp_ * (l.lp - y);
      out[static_cast<std::size_t>(i)] = l.lp * l.gain;
      sum += out[static_cast<std::size_t>(i)];
    }
    double y = 0;
    for (int i = 0; i < kLines; i++) {
      Line& l = lines_[static_cast<std::size_t>(i)];
      const double v = out[static_cast<std::size_t>(i)];
      l.buffer[at_ & mask_] = v - 0.5 * sum + (i % 2 ? -x : x);   // Householder: v - 2/N sum
      y += i < 2 ? v : -v;
    }
    at_++;
    return y;
  }

private:
  static constexpr int kLines = 4;
  struct Line { std::vector<double> buffer; int length = 1; double gain = 0.9, lp = 0; };
  std::array<Line, kLines> lines_{};
  std::size_t mask_ = 0, at_ = 0;
  double damp_ = 0.7, fs_ = 48000;
};

// The settings a voice reads every block.
struct VoiceSettings {
  double hard = 0.5, pos = 0.12, decay = 12, bright = 0.6, inharm = 0.5, detune = 1.5, longAmount = 0.35;
  double release = 150, pedal = 0, tune = 0, velSense = 1;
  // the overtone LFO (see OvertoneLfo): on, how deep, c (its rate as a share of each overtone's frequency), every n-th cycle, and
  // the ms it takes to come in after the strike
  bool lfoOn = false;
  int lfoEvery = 1;   // the overtone sounds on every n-th cycle of its LFO (1 to 5)
  double lfoSpread = 0.6, lfoAmount = 0.5, lfoRatio = 0.005, lfoOnset = 120;
  bool eco = false;
};

// The overtone LFO: an amplitude LFO on each overtone of the note (partials 2 and up; the fundamental is left alone). Each overtone
// is picked out by a bandpass at its own frequency (f_n = n f0 sqrt(1 + B n^2), the string's stretched partials) and its level
// swells up and down smoothly (a sine-squared bump) at a rate in proportion to that overtone's frequency (c x f_n): the higher the
// overtone, the faster it pulses. With `every` above 1 it sounds only on every 2nd (3rd ...) cycle and is silent in between. It
// fades in after the strike, so the hammer's transient is untouched. The overtones start at staggered points of their cycles, as
// a real string's overtones trade energy with each other at their own times.
class OvertoneLfo {
public:
  static constexpr int kPartials = 16;

  // A note starts: the bands are tuned to its overtones (those below 9 kHz).
  void strike(double fs, double f0, double B, double spread, int every) {
    fs_ = fs;
    age_ = 0;
    count_ = 0;
    const double width = std::max(8.0, f0 * 0.35);                 // each band's width, well inside the gap to its neighbours
    const double t60 = 6.91 / (kPi * width);
    for (int n = 2; n <= kPartials + 1 && count_ < kPartials; n++) {
      const double fn = n * f0 * std::sqrt(1 + B * n * n);
      if (fn > std::min(9000.0, fs * 0.4)) break;
      Band& b = bands_[static_cast<std::size_t>(count_++)];
      b.freq = fn;
      b.filter.set(fs, fn, t60);
      b.filter.clear();
      // where each overtone's cycle starts: spread out (by the golden ratio, so no two land together), so they do not all swell at
      // once; `spread` 0 starts them together, 1 anywhere in the whole every-n cycle
      const double start = n * 0.6180339887498949;
      b.phase = (start - std::floor(start)) * spread * std::clamp(every, 1, 5);
      b.gain = 1;
    }
  }

  // One sample in, the note with its overtones pulsing out.
  double step(double x, const VoiceSettings& s) {
    if (age_ < 10 * fs_) age_++;
    if (!s.lfoOn || s.lfoAmount <= 0 || count_ == 0) return x;
    double in = std::clamp((age_ - 0.012 * fs_) / std::max(1.0, s.lfoOnset * 0.001 * fs_), 0.0, 1.0);
    in = in * in * (3 - 2 * in);
    const int every = std::clamp(s.lfoEvery, 1, 5);
    const double depth = s.lfoAmount * in;
    double change = 0;
    for (int i = 0; i < count_; i++) {
      Band& b = bands_[static_cast<std::size_t>(i)];
      const double band = b.filter.step(x);
      b.phase += s.lfoRatio * b.freq / fs_;                        // counted in cycles, so every n-th can be told apart
      if (b.phase >= every) b.phase -= every;
      const double bump = b.phase < 1 ? std::sin(kPi * b.phase) : 0;   // a smooth swell up and down in the cycle it sounds, silence in the others
      b.gain = bump * bump;
      change += band * (b.gain - 1) * depth;                       // (1 everywhere: the overtone as it was)
    }
    return x + change;
  }

private:
  struct Band {
    Resonator filter;
    double freq = 0, phase = 0, gain = 1;
  };
  double fs_ = 48000, age_ = 0;
  int count_ = 0;
  std::array<Band, kPartials> bands_{};
};

// The hammer and the strings of one key, with the longitudinal part: what one note puts on the bridge.
class PianoVoice {
public:
  explicit PianoVoice(double fs) : fs_(fs) {
    const std::size_t longest = static_cast<std::size_t>(fs / 25) + 16;   // below A0, with room for the allpasses' share
    for (auto& s : strings_) s.reserve(longest);
  }

  // A key goes down: the strings are tuned for it and the hammer leaves at a speed set by the velocity.
  void strike(int note, double velocity, double pitchOffset, const VoiceSettings& s) {
    key_ = keyModel(note + s.tune + pitchOffset, s.hard, s.inharm, s.decay);
    const double vel = 1 - s.velSense + s.velSense * std::clamp(velocity, 0.0, 1.0);
    const bool restrike = sounding_;
    count_ = s.eco ? std::max(1, key_.strings - 1) : key_.strings;
    static const double spread[kMaxStrings][kMaxStrings] = {{0, 0, 0}, {-0.5, 0.5, 0}, {0, 1, -1}};
    for (int i = 0; i < count_; i++) {
      StringLoop& str = strings_[static_cast<std::size_t>(i)];
      if (!restrike) str.clear();
      const double cents = spread[count_ - 1][i] * s.detune;
      const double t60 = i == 1 ? key_.t60 * 0.3 : key_.t60;   // one string gives its energy away sooner: the prompt sound
      str.tune(fs_, key_.f0 * std::pow(2.0, cents / 1200), key_.inharmonicity, t60, 0.002 + 0.06 * std::pow(1 - s.bright, 1.5), s.eco ? 4 : 10, s.pos);   // (a real piano's upper partials ring on: the loss FIR is gentle)
    }
    if (!restrike) longi_.clear();
    longi_.set(fs_, key_.longFreq);
    hammerY_ = 0; stringY_ = 0;
    // m/s: pianissimo (0.15) to fortissimo (6). The curve is gentler than a square: a tracker's middling velocities are a mezzo forte (1.5 to
    // 2 m/s), where the felt is firm enough to bring out the upper partials (squared, they were a soft piano: a dull note)
    hammerV_ = 0.15 + 5.85 * std::pow(vel, 1.5);
    hammerOn_ = true;
    age_ = 0;
    keyDown_ = true;
    sounding_ = true;
    applyDamper(s);
  }

  void release(const VoiceSettings& s) { keyDown_ = false; applyDamper(s); }
  void cut() { sounding_ = false; hammerOn_ = false; for (auto& str : strings_) str.clear(); longi_.clear(); }
  bool sounding() const { return sounding_; }
  double fundamental() const { return key_.f0; }
  double inharmonicity() const { return key_.inharmonicity; }
  // The pedal or the release time changed while the key is up: the dampers follow.
  void applyDamper(const VoiceSettings& s) {
    const bool damped = !keyDown_ && s.pedal < 0.5 && key_.damped;
    const double damp = damped ? std::pow(10.0, -3.0 / (std::max(0.02, s.release / 1000) * key_.f0)) : 1;
    for (int i = 0; i < count_; i++) strings_[static_cast<std::size_t>(i)].setDamp(damp);
  }

  // One sample: the force on the bridge.
  double step(double longAmount) {
    if (!sounding_) return 0;
    if (hammerOn_) hammer();
    double bridge = 0, tension = 0;
    for (int i = 0; i < count_; i++) {
      const double w = strings_[static_cast<std::size_t>(i)].step();
      bridge += w;
      tension += w * w;
    }
    const double z2 = 2 * key_.impedance;
    double out = bridge * z2;
    if (key_.longWeight > 0 && longAmount > 0) out += longi_.step(tension) * z2 * key_.impedance * longAmount * key_.longWeight * 0.07;
    level_ = std::max(std::abs(out), level_ * 0.9995);
    if (age_ < fs_) age_++;   // (the first waves take a while to reach the bridge: no silence is trusted before 50 ms)
    if (!hammerOn_ && age_ > fs_ * 0.05 && level_ < 1e-6) sounding_ = false;
    return out;
  }

private:
  // The felt and the strings under it, a few small steps per sample: the felt's force slows the hammer and moves the strings.
  void hammer() {
    double vin = 0;
    for (int i = 0; i < count_; i++) vin += strings_[static_cast<std::size_t>(i)].atHammer();
    vin /= count_;
    const double dt = 1 / (fs_ * kHammerSteps), share = 1.0 / (count_ * 2 * key_.impedance);
    double force = 0;
    for (int k = 0; k < kHammerSteps; k++) {
      const double compression = hammerY_ - stringY_;
      const double f = compression > 0 ? key_.feltK * std::pow(compression, key_.feltP) : 0;
      hammerV_ -= f / key_.hammerMass * dt;
      hammerY_ += hammerV_ * dt;
      stringY_ += (vin + f * share) * dt;
      force += f;
    }
    force /= kHammerSteps;
    for (int i = 0; i < count_; i++) strings_[static_cast<std::size_t>(i)].drive(force * share);
    if (force == 0 && hammerV_ < 0 && hammerY_ < stringY_ - 1e-4) hammerOn_ = false;   // it has bounced off and is falling back
  }

  double fs_;
  KeyModel key_;
  std::array<StringLoop, kMaxStrings> strings_{};
  Longitudinal longi_;
  int count_ = 1;
  double hammerY_ = 0, hammerV_ = 0, stringY_ = 0, level_ = 0, age_ = 0;
  bool hammerOn_ = false, keyDown_ = false, sounding_ = false;
};

// The shared soundboard: one FIR body for every note, at two rates (Bank's multi-rate soundboard). The low band, where the body's
// long resonances live, is taken down to a quarter of the sample rate, filtered by a long FIR there and brought back up; the high
// band, whose resonances die within milliseconds, gets a short FIR at the full rate. The two bands are complementary (the high band
// is the input minus its lowpass) and are lined up again, so the body adds colour and no gap. Its impulse response is built from
// damped resonances (the low ones ring longest), different for the left and the right channel.
class Soundboard {
public:
  static constexpr int kDown = 4, kHalfTaps = 24, kSplitTaps = 2 * kHalfTaps + 1, kHighTaps = 192;
  static constexpr double kMaxMs = 200;

  explicit Soundboard(double fs) : fs_(fs) {
    lowMax_ = static_cast<int>(kMaxMs / 1000 * fs / kDown) + 1;
    lowIr_.assign(static_cast<std::size_t>(lowMax_), 0.0);
    lowHist_.assign(static_cast<std::size_t>(lowMax_), 0.0);
    const double fc = 0.5 / kDown * 0.9;   // the split: just under the low band's Nyquist frequency
    for (int i = 0; i < kSplitTaps; i++) {
      const double n = i - kHalfTaps, w = 0.42 - 0.5 * std::cos(kTwoPi * i / (kSplitTaps - 1)) + 0.08 * std::cos(2 * kTwoPi * i / (kSplitTaps - 1));
      split_[static_cast<std::size_t>(i)] = (n == 0 ? 2 * fc : std::sin(kTwoPi * fc * n) / (kPi * n)) * w;
    }
  }

  // Builds the body: `ms` long, `tone` 0 dark to 1 bright, `seed` the channel's own resonances.
  void design(double ms, double tone, std::uint32_t seed) {
    const double fr = fs_ / kDown;
    lowLen_ = std::clamp(static_cast<int>(ms / 1000 * fr), 8, lowMax_);
    lowAt_ = std::min(lowAt_, lowLen_ - 1);
    std::fill(lowIr_.begin(), lowIr_.end(), 0.0);
    highIr_.fill(0);
    const auto next = [&seed] { seed = seed * 1664525u + 1013904223u; return static_cast<double>(seed >> 8) / 16777216.0; };
    const auto tilt = [&](double f) { return std::pow(f / 1000, (tone - 0.5) * 0.9); };
    const double lowTop = 0.5 * fr * 0.85;
    for (int m = 0; m < 140; m++) {   // the low band: the body's long resonances
      const double f = 50 * std::pow(lowTop / 50, (m + next()) / 140), t60 = std::clamp(0.35 * std::pow(f / 100, -0.6), 0.02, 0.4);
      const double amp = (next() < 0.5 ? -1 : 1) * std::pow(f / 100, -0.3) * tilt(f), r = std::pow(10.0, -3.0 / (t60 * fr)), w = kTwoPi * f / fr;
      const double phase = next() * kTwoPi;
      double env = amp;
      for (int n = 0; n < lowLen_; n++, env *= r) lowIr_[static_cast<std::size_t>(n)] += env * std::sin(w * n + phase);
    }
    for (int n = 0; n < lowLen_; n++) {   // fades out over its last fifth, so the cut is not heard
      const double u = static_cast<double>(n) / lowLen_;
      if (u > 0.8) lowIr_[static_cast<std::size_t>(n)] *= 0.5 + 0.5 * std::cos(kPi * (u - 0.8) / 0.2);
    }
    for (int m = 0; m < 40; m++) {   // the high band: short, dense resonances
      const double f = lowTop * std::pow(std::min(16000.0, fs_ * 0.4) / lowTop, (m + next()) / 40), t60 = 0.004 * std::pow(lowTop / f, 0.5);
      const double amp = (next() < 0.5 ? -1 : 1) * std::pow(f / 100, -0.3) * tilt(f) * 0.5, r = std::pow(10.0, -3.0 / (t60 * fs_)), w = kTwoPi * f / fs_;
      const double phase = next() * kTwoPi;
      double env = amp;
      for (int n = 0; n < kHighTaps; n++, env *= r) highIr_[static_cast<std::size_t>(n)] += env * std::sin(w * n + phase);
    }
    // scaled so that white noise comes out as loud as it went in: each band's share of the noise times its response's energy
    const double lowShare = 2 * (0.5 / kDown * 0.9);
    double energy = 0;
    for (int n = 0; n < lowLen_; n++) energy += lowIr_[static_cast<std::size_t>(n)] * lowIr_[static_cast<std::size_t>(n)] * lowShare;
    for (const double h : highIr_) energy += h * h * (1 - lowShare);
    const double scale = energy > 0 ? 1 / std::sqrt(energy) : 0;
    for (int n = 0; n < lowLen_; n++) lowIr_[static_cast<std::size_t>(n)] *= scale;
    for (double& h : highIr_) h *= scale;
  }

  void clear() {
    std::fill(lowHist_.begin(), lowHist_.end(), 0.0);
    inHist_.fill(0); upHist_.fill(0); highHist_.fill(0); align_.fill(0);
  }

  double step(double x) {
    inAt_ = (inAt_ + 1) % kSplitTaps;
    inHist_[static_cast<std::size_t>(inAt_)] = x;
    const double low = dot(split_, inHist_, inAt_);
    if (++phase_ == kDown) {   // the low band, at a quarter of the rate
      phase_ = 0;
      lowAt_ = (lowAt_ + 1) % lowLen_;
      lowHist_[static_cast<std::size_t>(lowAt_)] = low;
      double y = 0;
      for (int k = 0, j = lowAt_; k < lowLen_; k++, j = j == 0 ? lowLen_ - 1 : j - 1) y += lowIr_[static_cast<std::size_t>(k)] * lowHist_[static_cast<std::size_t>(j)];
      pushUp(y * kDown);
    } else pushUp(0);
    const double up = dot(split_, upHist_, upAt_);
    const double high = inHist_[static_cast<std::size_t>((inAt_ - kHalfTaps + kSplitTaps) % kSplitTaps)] - low;   // the rest of the input
    highAt_ = (highAt_ + 1) % kHighTaps;
    highHist_[static_cast<std::size_t>(highAt_)] = high;
    double yh = 0;
    for (int k = 0, j = highAt_; k < kHighTaps; k++, j = j == 0 ? kHighTaps - 1 : j - 1) yh += highIr_[static_cast<std::size_t>(k)] * highHist_[static_cast<std::size_t>(j)];
    alignAt_ = (alignAt_ + 1) % kHalfTaps;   // the low band went through the split filter twice: the high band waits for it
    const double late = align_[static_cast<std::size_t>(alignAt_)];
    align_[static_cast<std::size_t>(alignAt_)] = yh;
    return up + late;
  }

private:
  template <std::size_t N>
  static double dot(const std::array<double, N>& taps, const std::array<double, N>& hist, int newest) {
    double y = 0;
    for (std::size_t k = 0, j = static_cast<std::size_t>(newest); k < N; k++, j = j == 0 ? N - 1 : j - 1) y += taps[k] * hist[j];
    return y;
  }
  void pushUp(double v) { upAt_ = (upAt_ + 1) % kSplitTaps; upHist_[static_cast<std::size_t>(upAt_)] = v; }

  double fs_;
  int lowMax_ = 0, lowLen_ = 8, lowAt_ = 0, phase_ = 0, inAt_ = 0, upAt_ = 0, highAt_ = 0, alignAt_ = 0;
  std::vector<double> lowIr_, lowHist_;
  std::array<double, kSplitTaps> split_{}, inHist_{}, upHist_{};
  std::array<double, kHighTaps> highIr_{}, highHist_{};
  std::array<double, kHalfTaps> align_{};
};

}  // namespace wax::pianosim
