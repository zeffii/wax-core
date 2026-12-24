#include "nodes/piano3_knock.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

#include "nodes/fft.h"
#include "nodes/piano3_strings.h"

namespace wax::piano3 {
namespace {

constexpr double kBandEdges[kKnockBands][2] = {{60, 250}, {250, 700}, {700, 1800}, {1800, 4500}, {4500, 8000}, {8000, 14000}};
constexpr double kAnchors[4] = {39, 57, 75, 87};                     // the keys the knock was measured round
constexpr double kHarder[kKnockBands] = {0, 0, 2, 6, 9, 9};           // dB a hard blow's bands gain on a middling one's, beyond the note itself
constexpr double kDamped[kKnockBands] = {0, 0.7, 1, 1, 0.5, 0};          // how much of `damp` each band takes
constexpr double kDampedLength = 4;                                  // full damping makes a band this many times shorter
constexpr double kDampedRoom = 30;                                   // and keeps this many dB of it out of the room
constexpr int kNoiseLength = 1 << 16;
// A key let go, from the recorded piano's: per band the level (dB against a middling middle C) and the length (s) of the lift and of the thud.
constexpr double kLiftLevel[kKnockBands] = {-39, -43, -58, -71, -88, -100}, kLiftLength[kKnockBands] = {0.03, 0.025, 0.018, 0.012, 0.01, 0.01};
constexpr double kThudLevel[kKnockBands] = {-28, -35, -43, -58, -77, -90}, kThudLength[kKnockBands] = {0.075, 0.05, 0.028, 0.018, 0.018, 0.01};
constexpr double kThudAfter = 0.055, kThudAfterMost = 0.09;          // seconds from the lift to the thud: no two alike
constexpr double kCombRing = 0.25;                                   // seconds the full comb takes to fall 60 dB, at most:
constexpr double kCombBack = 0.85;                                   // no more than this comes round again, or high keys would lose their blow
constexpr double kCombLowest = 20;                                   // Hz: a lower note is combed an octave up

std::shared_ptr<const KnockNoise> makeNoise(double sampleRate) {
  auto made = std::make_shared<KnockNoise>();
  const FftPlan& plan = fftPlan(kNoiseLength);
  std::uint32_t x = 88172645u;
  const auto spectrum = [&](std::vector<double>& re, std::vector<double>& im) {
    re.assign(kNoiseLength, 0.0);
    im.assign(kNoiseLength, 0.0);
    for (double& r : re) for (int i = 0; i < 4; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; r += x / 4294967296.0 - 0.5; }
    plan.run(re.data(), im.data());
  };
  for (std::size_t b = 0; b < kKnockBands; b++) {
    std::vector<double> midRe, midIm, sideRe, sideIm;
    spectrum(midRe, midIm);
    spectrum(sideRe, sideIm);
    const double low = kBandEdges[b][0], high = std::min(kBandEdges[b][1], 0.45 * sampleRate);
    for (std::size_t k = 0; k < midRe.size(); k++) {
      const double hz = static_cast<double>(std::min(k, midRe.size() - k)) * sampleRate / kNoiseLength;
      const double off = hz > 0 ? (hz * hz - low * high) / (hz * (high - low)) : 1e9, pass = 1 / std::sqrt(1 + std::pow(off * off, 5));
      for (std::vector<double>* v : {&midRe, &midIm, &sideRe, &sideIm}) (*v)[k] *= pass;
    }
    plan.run(midRe.data(), midIm.data(), true);
    plan.run(sideRe.data(), sideIm.data(), true);
    for (int ear = 0; ear < 2; ear++) {
      std::vector<float>& out = made->ear[ear][b];
      out.resize(kNoiseLength);
      double power = 0;
      for (std::size_t i = 0; i < out.size(); i++) { const double v = midRe[i] + (ear == 0 ? 0.45 : -0.45) * sideRe[i]; out[i] = static_cast<float>(v); power += v * v; }
      const float level = static_cast<float>(1 / std::sqrt(power / kNoiseLength));
      for (float& v : out) v *= level;
    }
  }
  return made;
}

double alongAnchors(const float* table, int key, std::size_t band) {   // table: [anchor * bands + band]
  const auto at = [&](std::size_t a) { return static_cast<double>(table[a * kKnockBands + band]); };
  std::size_t i = 0;
  while (i + 2 < std::size(kAnchors) && key > kAnchors[i + 1]) i++;
  const double a = std::clamp((key - kAnchors[i]) / (kAnchors[i + 1] - kAnchors[i]), 0.0, 1.0);
  return at(i) * (1 - a) + at(i + 1) * a;
}

// Lengths go by ratio between the anchors: halfway from 40 ms to 4 is 13, not 22.
double lengthAt(int key, std::size_t band) {
  static const std::array<float, std::size(kKnockLength)> logs = [] {
    std::array<float, std::size(kKnockLength)> all{};
    for (std::size_t i = 0; i < all.size(); i++) all[i] = std::log(kKnockLength[i]);
    return all;
  }();
  return std::exp(alongAnchors(logs.data(), key, band));
}

// How loud a note of this key and velocity is (dB, over its first third of a second): the knock is measured against it.
double noteLoudness(int key, double velocity) {
  static constexpr double kAt[4] = {0.2, 0.5, 0.8, 1};
  const auto at = [&](int i) { return static_cast<double>(kLoudness[(key - kLowestKey) * 4 + i]); };
  int i = 0;
  while (i < 2 && velocity > kAt[i + 1]) i++;
  return at(i) + (velocity - kAt[i]) / (kAt[i + 1] - kAt[i]) * (at(i + 1) - at(i));
}

}  // namespace

std::shared_ptr<const KnockNoise> knockNoise(double sampleRate) {
  static std::mutex guard;
  static std::map<double, std::shared_ptr<const KnockNoise>> known;
  const std::lock_guard<std::mutex> lock(guard);
  std::shared_ptr<const KnockNoise>& found = known[sampleRate];
  if (!found) found = makeNoise(sampleRate);
  return found;
}

PitchComb::PitchComb(double sampleRate) : sampleRate_(sampleRate), line_(static_cast<std::size_t>(sampleRate / kCombLowest) + 4) {}

void PitchComb::start(double hz, double amount) {
  back_ = 0;
  ringing_ = 0;
  if (amount <= 0) return;
  while (hz < kCombLowest) hz *= 2;
  const double back = std::min(kCombBack * std::sqrt(amount), std::pow(10.0, -3 / (hz * kCombRing * amount)));
  const double dark = std::exp(-kTwoPi * std::min(4000 + 3 * hz, 0.45 * sampleRate_) / sampleRate_), turn = kTwoPi * hz / sampleRate_;
  const double softenDelay = std::atan2(dark * std::sin(turn), 1 - dark * std::cos(turn)) / turn;   // (the softening is late too: the line is that much shorter)
  const double period = std::max(1.0, sampleRate_ / hz - softenDelay);
  whole_ = static_cast<std::size_t>(period);
  rest_ = static_cast<float>(period - static_cast<double>(whole_));
  back_ = static_cast<float>(back);
  soften_ = static_cast<float>(1 - dark);
  level_ = static_cast<float>(std::pow(1 - back * back, 0.25));   // halfway between keeping the blow as loud and keeping the whole as loud
  ringing_ = static_cast<int>(-6 / std::log10(back) * sampleRate_ / hz);
  at_ = 0;
  dark_ = {};
  std::fill(line_.begin(), line_.end(), Signals{});
}

void PitchComb::run(Signals& x) {
  const std::size_t size = line_.size(), near = at_ >= whole_ ? at_ - whole_ : at_ + size - whole_, far = near > 0 ? near - 1 : size - 1;
  for (std::size_t s = 0; s < kSignals; s++) {
    const float late = line_[near][s] + rest_ * (line_[far][s] - line_[near][s]);
    dark_[s] += soften_ * (late - dark_[s]);
    const float now = x[s] + back_ * dark_[s];
    line_[at_][s] = now;
    x[s] = now * level_;
  }
  if (++at_ == size) at_ = 0;
}

void LowCut::start() {
  age_ = 0;
  a_ = b_ = {};
}

void LowCut::moveTo(double hz) {
  const double g = std::tan(kPi * std::min(hz, 0.45 * sampleRate_) / sampleRate_);
  turn_ = static_cast<float>(g);
  scale_ = static_cast<float>(1 / (1 + g * (g + std::sqrt(2.0))));
}

void LowCut::run(PitchComb::Signals& x, const LowCutSettings& settings) {
  if (age_ % kStep == 0) {
    const double length = settings.seconds * sampleRate_, along = age_ < length ? std::pow(age_ / length, std::pow(8.0, settings.curve)) : 1;
    moveTo(kOff * std::pow(settings.hz / kOff, along));   // by ratio, as the ear hears it
  }
  age_ = age_ < (1 << 30) ? age_ + 1 : (1 << 30);
  for (std::size_t s = 0; s < x.size(); s++) {
    const float high = (x[s] - (turn_ + 1.41421356f) * a_[s] - b_[s]) * scale_, middle = turn_ * high + a_[s], low = turn_ * middle + b_[s];
    a_[s] = turn_ * high + middle;
    b_[s] = turn_ * middle + low;
    x[s] = high;
  }
}

Knocks::Knocks(double sampleRate) : sampleRate_(sampleRate), noise_(knockNoise(sampleRate)), combs_(kMost, PitchComb(sampleRate)), cuts_(kMost, LowCut(sampleRate)) {}

std::size_t Knocks::take() {
  const std::size_t which = nextKnock_;
  nextKnock_ = (nextKnock_ + 1) % kMost;
  dice_ ^= dice_ << 13;
  dice_ ^= dice_ >> 17;
  dice_ ^= dice_ << 5;
  knocks_[which] = {};
  knocks_[which].on = true;
  knocks_[which].at = dice_ % kNoiseLength;   // no two knocks alike
  combs_[which].start(440, 0);
  cuts_[which].start();
  return which;
}

void Knocks::letGo(int key, double velocity, double level) {
  if (level <= 0) return;
  const double middle = noteLoudness(60, 0.5) + 8 * (velocity - 0.5) - 2 * std::clamp((key - 60) / 48.0, -1.0, 1.0);   // (the longer bass keys are heavier)
  for (const bool thud : {false, true}) {
    Knock& k = knocks_[take()];
    const double chance = static_cast<double>(k.at) / kNoiseLength;
    if (thud) k.wait = static_cast<int>((kThudAfter + (kThudAfterMost - kThudAfter) * chance) * sampleRate_);
    for (std::size_t b = 0; b < kKnockBands; b++) {
      k.level[b] = static_cast<float>(level * std::pow(10.0, (middle + (thud ? kThudLevel : kLiftLevel)[b] + 3 * (chance - 0.5)) / 20) * std::sqrt(0.5));
      k.fade[b] = static_cast<float>(std::exp(-1 / ((thud ? kThudLength : kLiftLength)[b] * sampleRate_)));
      k.toRoom[b] = 1;
    }
  }
}

void Knocks::strike(int key, double velocity, const KnockSettings& settings) {
  if (settings.level <= 0) return;
  const std::size_t which = take();
  Knock& k = knocks_[which];
  PitchComb& comb = combs_[which];
  comb.start(440 * std::exp2((key - 69 + settings.tune) / 12), settings.comb);
  k.ringing = comb.ringing();
  const double note = noteLoudness(key, velocity);
  for (std::size_t b = 0; b < kKnockBands; b++) {
    const double level = note + alongAnchors(kKnockLevel, key, b) + kHarder[b] * (velocity - 0.52) / 0.45;
    k.level[b] = static_cast<float>(settings.level * std::pow(10.0, level / 20) * std::sqrt(0.5));
    const double damp = settings.damp * kDamped[b], seconds = lengthAt(key, b) * settings.length * std::pow(kDampedLength, -damp);
    k.fade[b] = static_cast<float>(std::exp(-1 / (seconds * sampleRate_)));
    k.toRoom[b] = static_cast<float>(std::pow(10.0, -damp * kDampedRoom / 20));
  }
}

void Knocks::add(float* left, float* right, float* roomLeft, float* roomRight, int n) {
  const float rise = static_cast<float>(1 - std::exp(-1 / (0.0009 * sampleRate_)));
  for (std::size_t which = 0; which < kMost; which++) {
    Knock& k = knocks_[which];
    PitchComb& comb = combs_[which];
    if (!k.on) continue;
    const int from = std::min(k.wait, n);
    k.wait -= from;
    for (int i = from; i < n; i++) {
      k.rise += rise * (1 - k.rise);
      float l = 0, r = 0, roomL = 0, roomR = 0;
      for (std::size_t b = 0; b < kKnockBands; b++) {
        const float bandL = noise_->ear[0][b][k.at] * k.level[b], bandR = noise_->ear[1][b][k.at] * k.level[b];
        l += bandL;
        r += bandR;
        roomL += bandL * k.toRoom[b];
        roomR += bandR * k.toRoom[b];
        k.level[b] *= k.fade[b];
      }
      PitchComb::Signals out = {l * k.rise, r * k.rise, roomL * k.rise, roomR * k.rise};
      if (comb.on()) comb.run(out);
      if (lowCut_.hz > LowCut::kOff) cuts_[which].run(out, lowCut_);
      left[i] += out[0];
      right[i] += out[1];
      roomLeft[i] += out[2];
      roomRight[i] += out[3];
      k.at = (k.at + 1) % kNoiseLength;
    }
    if (*std::max_element(k.level.begin(), k.level.end()) > 1e-6f) continue;
    k.ringing -= n;
    k.on = k.ringing > 0;
  }
}

bool Knocks::sounding() const { return std::any_of(knocks_.begin(), knocks_.end(), [](const Knock& k) { return k.on; }); }

void Knocks::clear() { for (Knock& k : knocks_) k.on = false; }

KnockRoom::KnockRoom(double sampleRate) : sampleRate_(sampleRate) {
  static constexpr double kMs[kLines] = {5.3, 7.1, 8.9, 11.3, 13.7, 16.1, 19.3, 22.7};   // (no two in a simple ratio)
  for (std::size_t i = 0; i < kLines; i++) line_[i].assign(static_cast<std::size_t>(kMs[i] * 0.001 * sampleRate), 0.0f);
  for (auto& b : before_) b.assign(static_cast<std::size_t>(0.2 * sampleRate) + 1, 0.0f);
}

void KnockRoom::set(const RoomSettings& settings) {
  if (set_ && settings == settings_) return;
  set_ = true;
  settings_ = settings;
  double kept = 0;
  for (std::size_t i = 0; i < kLines; i++) {
    gain_[i] = static_cast<float>(std::exp(-6.9 * static_cast<double>(line_[i].size()) / sampleRate_ / std::max(0.02, settings.seconds)));
    kept += gain_[i] * gain_[i] / kLines;
  }
  soften_ = static_cast<float>(1 - std::exp(-kTwoPi * 700 * std::exp2(settings.tone * 4.3) / sampleRate_));
  mix_ = static_cast<float>(settings.mix * std::sqrt((1 - kept) * 8));   // a longer room is not a louder one
  wait_ = std::min(before_[0].size() - 1, static_cast<std::size_t>(settings.delay * 0.001 * sampleRate_));
}

bool KnockRoom::add(const float* inLeft, const float* inRight, float* left, float* right, int n) {
  float loudest = 0;
  for (int i = 0; i < n; i++) {
    before_[0][beforeAt_] = inLeft[i];
    before_[1][beforeAt_] = inRight[i];
    const std::size_t from = (beforeAt_ + before_[0].size() - wait_) % before_[0].size();
    beforeAt_ = (beforeAt_ + 1) % before_[0].size();
    const float l = before_[0][from], r = before_[1][from];
    std::array<float, kLines> v;
    for (std::size_t k = 0; k < kLines; k++) {
      dark_[k] += soften_ * (line_[k][at_[k]] - dark_[k]);
      v[k] = dark_[k] * gain_[k];
    }
    const float outL = v[0] - v[2] + v[4] - v[6], outR = v[1] - v[3] + v[5] - v[7];
    for (std::size_t half = 1; half < kLines; half *= 2)   // every line feeds every other, evenly
      for (std::size_t a = 0; a < kLines; a += 2 * half)
        for (std::size_t b = a; b < a + half; b++) { const float x = v[b], y = v[b + half]; v[b] = x + y; v[b + half] = x - y; }
    for (std::size_t k = 0; k < kLines; k++) {
      line_[k][at_[k]] = v[k] * 0.35355339f + ((k & 1) ? r : l) * 0.5f;
      if (++at_[k] == line_[k].size()) at_[k] = 0;
    }
    left[i] += outL * mix_;
    right[i] += outR * mix_;
    loudest = std::max({loudest, std::abs(outL), std::abs(outR), std::abs(l), std::abs(r)});
  }
  return loudest > 1e-6f;
}

void KnockRoom::clear() {
  for (auto& line : line_) std::fill(line.begin(), line.end(), 0.0f);
  for (auto& b : before_) std::fill(b.begin(), b.end(), 0.0f);
  dark_.fill(0);
}

}  // namespace wax::piano3
