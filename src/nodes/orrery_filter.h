// The orrery's two filters (orrery.cpp). Its sound is a sum of partials, so a filter is only a gain for each of them: any slope will do,
// nothing can become unstable, and the two ears can have their cutoffs apart.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

#include "nodes/filterpro_response.h"
#include "nodes/orrery_ring.h"

namespace wax::orrery {

enum class FilterKind { Off = 0, Low, High, Band, Notch, Comb, Vowel };

struct FilterSettings {
  FilterKind kind = FilterKind::Off;
  double cutoff = 20000;   // Hz, at middle C when it follows the note
  double slope = 24;       // dB per octave
  double resonance = 0;    // 0 to 1
  double track = 0;        // 0 to 1: how far the cutoff follows the note
  double split = 0;        // octaves the right ear's cutoff lies above the left's
  double vowel = 0;        // 0 a, 1 e, 2 i, 3 o, 4 u

  bool operator==(const FilterSettings&) const = default;
};

// One filter for one ear, ready to be asked for the gain at any pitch. Pitches are in octaves (log2 of Hz).
class Response {
public:
  Response(const FilterSettings& settings, double cutoffOctave) : settings_(settings), cutoff_(cutoffOctave) {
    if (settings.kind != FilterKind::Vowel) return;
    const std::vector<double> formants = filterpro::formantsAt(settings.vowel, 1000, 1e6);   // (as written, for 1 kHz; the cutoff moves them below)
    for (std::size_t f = 0; f < 3; f++) formant_[f] = std::log2(formants[f] / 1000);
  }

  double gainAt(double octave) const {
    const double above = octave - cutoff_;
    switch (settings_.kind) {
      case FilterKind::Off: return 1;
      case FilterKind::Low: return pass(above) * peak(above);
      case FilterKind::High: return pass(-above) * peak(above);
      case FilterKind::Band: return 2 * pass(above) * pass(-above) * peak(above);
      case FilterKind::Notch: return 1 - 2 * pass(above) * pass(-above);
      case FilterKind::Comb: {   // teeth at every multiple of the cutoff; resonance is their depth
        const double tooth = std::cos(kPi * std::exp2(above));
        return 1 - settings_.resonance * (1 - tooth * tooth);
      }
      case FilterKind::Vowel: {   // three formants; resonance narrows them
        const double sharpness = 6 + 60 * settings_.resonance;
        double sum = 0.02;
        for (std::size_t f = 0; f < 3; f++) {
          const double off = above - formant_[f];
          sum += 2 * filterpro::kFormantGain[f] / (1 + sharpness * off * off);
        }
        return sum;
      }
    }
    return 1;
  }

private:
  // the slope: 1 below the cutoff, falling above it, 3 dB down at it
  double pass(double octavesAbove) const { return 1 / std::sqrt(1 + std::exp2(std::min(200.0, settings_.slope / 3.0103 * octavesAbove))); }
  // the resonance: a hump at the cutoff, up to 18 dB
  double peak(double octavesAbove) const { return 1 + 7 * settings_.resonance * settings_.resonance * std::exp(-30 * octavesAbove * octavesAbove); }

  FilterSettings settings_;
  double cutoff_;
  std::array<double, 3> formant_{};
};

// Both filters together, as a gain for each partial and ear. Working a response out is the dear part, so it is done at most once every
// kStepsPerUpdate control steps, and only when something has moved; the gains glide in between.
class PartialFilters {
public:
  using Pair = std::array<FilterSettings, 2>;
  using Octaves = std::array<double, kPartials>;

  std::array<double, kPartials> left{}, right{};   // the gains now

  // One control step. `octaves`: the pitch of each partial, `keyOctaves`: how far the note is from middle C, `count`: how many partials sound.
  // `jump`: go there at once (a note from silence).
  void step(const Pair& settings, const Octaves& octaves, double keyOctaves, int count, bool jump) {
    if (jump) stepsLeft_ = 0;
    if (stepsLeft_ == 0) {
      gliding_ = false;
      const bool moved = settings != settings_ || keyOctaves != keyOctaves_ || octaves[0] != lowest_ || octaves[kPartials - 1] != highest_ || count > count_;
      if (moved || jump) aim(settings, octaves, keyOctaves, count, jump);
    }
    if (!gliding_) return;
    stepsLeft_--;
    for (int k = 0; k < count_; k++) {
      left[k] = stepsLeft_ == 0 ? toLeft_[k] : left[k] + stepLeft_[k];
      right[k] = stepsLeft_ == 0 ? toRight_[k] : right[k] + stepRight_[k];
    }
  }

private:
  static constexpr int kStepsPerUpdate = 4;
  static constexpr double kMostGain = 8;   // the two resonances together lift a partial no further than this

  void aim(const Pair& settings, const Octaves& octaves, double keyOctaves, int count, bool jump) {
    const int before = jump ? 0 : count_;   // partials that were not sounding have nothing to glide from
    settings_ = settings;
    keyOctaves_ = keyOctaves;
    lowest_ = octaves[0];
    highest_ = octaves[kPartials - 1];
    count_ = count;
    toLeft_.fill(1);
    toRight_.fill(1);
    for (const FilterSettings& filter : settings) {
      if (filter.kind == FilterKind::Off) continue;
      const double cutoff = std::log2(filter.cutoff) + filter.track * keyOctaves;
      const Response forLeft(filter, cutoff - filter.split / 2), forRight(filter, cutoff + filter.split / 2);
      for (int k = 0; k < count; k++) {
        const double gain = forLeft.gainAt(octaves[k]);
        toLeft_[k] *= gain;
        toRight_[k] *= filter.split == 0 ? gain : forRight.gainAt(octaves[k]);
      }
    }
    for (int k = 0; k < count; k++) {
      toLeft_[k] = std::min(toLeft_[k], kMostGain);
      toRight_[k] = std::min(toRight_[k], kMostGain);
      if (k >= before) { left[k] = toLeft_[k]; right[k] = toRight_[k]; }
      stepLeft_[k] = (toLeft_[k] - left[k]) / kStepsPerUpdate;
      stepRight_[k] = (toRight_[k] - right[k]) / kStepsPerUpdate;
    }
    gliding_ = !jump;
    stepsLeft_ = jump ? 0 : kStepsPerUpdate;
  }

  Pair settings_{};
  double keyOctaves_ = 0, lowest_ = -1, highest_ = -1;
  int count_ = 0, stepsLeft_ = 0;
  bool gliding_ = false;
  std::array<double, kPartials> toLeft_{}, toRight_{}, stepLeft_{}, stepRight_{};
};

}  // namespace wax::orrery
