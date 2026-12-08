// Tap delay, stereo: a few repeats of the sound at times that follow the song (in ticks, straight, dotted or triplet) or in
// milliseconds, with the feedback going round through a low cut, a high cut and a little drive, so each pass of the repeats
// comes back thinner and darker. Port of webtracker src/audio/nodes/tapdelay.js (the same arithmetic, in the same order).
#include <algorithm>
#include <cmath>
#include <vector>

#include "core/js_math.h"
#include "nodes/all_nodes.h"
#include "nodes/shared_dsp.h"

namespace wax {
namespace {

enum Param { kSync = 0, kTicks, kFeel, kMs, kTaps, kShape, kDecay, kFade, kPingpong, kFeedback, kLowcut, kHighcut, kDrive, kMix };

constexpr int kMaxTaps = 8;
constexpr double kMaxSeconds = 8;
constexpr double kFeelTimes[] = {1, 1.5, 2.0 / 3};

// Where tap k (1..taps) sits in a pass of `taps` steps: evenly at shape 0, bunched early or late otherwise (the web's tapPosition).
double tapPosition(int k, int taps, double shape) { return taps * js::pow(static_cast<double>(k) / taps, js::pow(2, -shape)); }

class TapDelay final : public Node {
public:
  explicit TapDelay(const NodeContext& context)
      : sampleRate_(context.sampleRate), clock_(context.clock),
        size_(static_cast<int>(std::ceil(context.sampleRate * kMaxSeconds)) + 4),
        buf_(static_cast<std::size_t>(size_), 0.0f),
        slew_(1 - js::exp(-1 / (context.sampleRate * 0.08))) {}

  void process(const float* const* inputs, float* const* outputs, int n, const float* params, const int* slots) override {
    const float* inL = inputs[0];
    const float* inR = inputs[1];
    float* outL = outputs[0];
    float* outR = outputs[1];
    const int taps = std::min(kMaxTaps, std::max(1, jsRoundInt(params[slots[kTaps]])));
    const double shape = params[slots[kShape]];
    const double tick = clock_ ? clock_->tickSamples : sampleRate_ * 0.125;
    const double feel = kFeelTimes[std::min(2, std::max(0, jsRoundInt(params[slots[kFeel]])))];
    const double step = params[slots[kSync]] >= 0.5 ? params[slots[kTicks]] * feel * tick : params[slots[kMs]] * 0.001 * sampleRate_;
    const double target = std::min(std::max(step, 1.0), static_cast<double>(size_ - 4) / taps);
    if (d_ < 0) d_ = target;
    const double decay = params[slots[kDecay]], fade = params[slots[kFade]], ping = params[slots[kPingpong]];
    const double fb = params[slots[kFeedback]], drive = params[slots[kDrive]], mix = params[slots[kMix]];
    const double highcut = params[slots[kHighcut]], aHp = onePole(params[slots[kLowcut]]), aLp = onePole(highcut);
    for (int k = 0; k < taps; k++) {   // per tap: where it sits, its level and pan, how dark it is (once a block)
      pos_[k] = tapPosition(k + 1, taps, shape);
      const double level = js::pow(decay, k), p = (k % 2 == 0 ? -1 : 1) * ping, a = (p + 1) * kPi / 4;
      gl_[k] = level * kSqrt2 * js::cos(a);
      gr_[k] = level * kSqrt2 * js::sin(a);
      fadeA_[k] = onePole(highcut * js::pow(1 - 0.85 * fade, k) + 200);
    }
    const double g = 1 + 6 * drive, dryGain = std::min(1.0, 2 * (1 - mix)), wetGain = std::min(1.0, 2 * mix);
    for (int i = 0; i < n; i++) {
      d_ += (target - d_) * slew_;
      double wl = 0, wr = 0, last = 0;
      for (int k = 0; k < taps; k++) {
        double r = w_ - d_ * pos_[k];
        if (r < 0) r += size_;
        const int j = static_cast<int>(r), j1 = j + 1 == size_ ? 0 : j + 1;
        const double f = r - j;
        const double raw = static_cast<double>(buf_[static_cast<std::size_t>(j)]) +
                           (static_cast<double>(buf_[static_cast<std::size_t>(j1)]) - buf_[static_cast<std::size_t>(j)]) * f;
        fadeL_[k] += (raw - fadeL_[k]) * fadeA_[k];
        const double v = fadeL_[k];
        wl += v * gl_[k];
        wr += v * gr_[k];
        last = raw;
      }
      // the feedback: the last tap, through the low cut (one pole), the high cut (two poles) and the drive
      hp_ = (1 - aHp) * (hp_ + last - hpIn_);
      hpIn_ = last;
      lp1_ += (hp_ - lp1_) * aLp;
      lp2_ += (lp1_ - lp2_) * aLp;
      const double back = drive > 0 ? js::tanh(lp2_ * g) / g : lp2_;
      const double l = inL[i], r = inR[i];
      outL[i] = static_cast<float>(l * dryGain + wl * wetGain);
      outR[i] = static_cast<float>(r * dryGain + wr * wetGain);
      const double v = (l + r) * 0.5 + back * fb;
      buf_[static_cast<std::size_t>(w_)] = static_cast<float>(std::abs(v) < 1e-20 ? 0 : v);   // no slow denormals in a long tail
      if (++w_ == size_) w_ = 0;
    }
    if (std::abs(hp_) < 1e-20) hp_ = 0;
    if (std::abs(lp1_) < 1e-20) lp1_ = 0;
    if (std::abs(lp2_) < 1e-20) lp2_ = 0;
    for (int k = 0; k < taps; k++) if (std::abs(fadeL_[k]) < 1e-20) fadeL_[k] = 0;
  }

private:
  double onePole(double f) const { return 1 - js::exp(-2 * kPi * std::min(f, sampleRate_ * 0.45) / sampleRate_); }

  double sampleRate_;
  const Clock* clock_;
  int size_;
  std::vector<float> buf_;
  double slew_;
  int w_ = 0;
  double d_ = -1;
  double pos_[kMaxTaps] = {}, gl_[kMaxTaps] = {}, gr_[kMaxTaps] = {}, fadeA_[kMaxTaps] = {}, fadeL_[kMaxTaps] = {};
  double hp_ = 0, hpIn_ = 0, lp1_ = 0, lp2_ = 0;
};

}  // namespace

void registerTapDelay(NodeRegistry& registry) {
  NodeType type;
  type.type = "tapdelay";
  type.inputs = {"in"};
  type.outputs = {"out"};
  type.isEffect = true;
  type.kinds = {{"in", PortKind::Stereo}, {"out", PortKind::Stereo}};
  type.params = {
    {"sync", 0, 1, 1, true},            // the time in ticks of the song (1) or in milliseconds (0)
    {"ticks", 0.25, 64, 6},             // ticks between taps, when synced
    {"feel", 0, 2, 0, true},            // straight, dotted, triplet
    {"ms", 1, 2000, 250},               // milliseconds between taps, when not synced
    {"taps", 1, kMaxTaps, 3, true},
    {"shape", -1, 1, 0},
    {"decay", 0, 1, 0.7},
    {"fade", 0, 1, 0.3},
    {"pingpong", 0, 1, 0.6},
    {"feedback", 0, 0.98, 0.35},
    {"lowcut", 20, 2000, 120},          // Hz, in the feedback
    {"highcut", 500, 20000, 6000},      // Hz, in the feedback (and the fade of the taps)
    {"drive", 0, 1, 0},
    {"mix", 0, 1, 0.35},
  };
  type.create = [](const NodeContext& context) { return std::make_unique<TapDelay>(context); };
  registry.add(std::move(type));
}

}  // namespace wax
