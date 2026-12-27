// Pad synth: a few harmonics, each smeared into a band of frequencies with random phases (the PADsynth idea), made into a table and played
// at the note's speed; see nodes/padcore.h. Monophonic, last note wins, with glide. Port of webtracker src/audio/nodes/padsynth.js.
#include <algorithm>
#include <cmath>

#include "core/js_math.h"
#include "nodes/adsr.h"
#include "nodes/all_nodes.h"
#include "nodes/padcore.h"
#include "nodes/steeplowpass.h"

namespace wax {
namespace {

enum Param { kBandwidth = 0, kSpread, kTilt, kEvenOdd, kStretch, kHarmonics, kWidth, kMotion, kTune, kGlide, kAtk, kDec, kSus, kRel, kVel, kLevel, kQuality, kFilter, kCutoff, kRes, kFenv, kKeytrack, kFatk, kFdec, kFsus, kFrel };

constexpr int kSubBlock = 8;          // samples between two settings of the cutoff
constexpr double kSwitchMs = 20;      // switching the filter while a note sounds is a crossfade

class PadSynth final : public Node {
public:
  explicit PadSynth(const NodeContext& context)
      : sampleRate_(context.sampleRate), pitchOn_(!context.connected.empty() && context.connected[0]), cutOn_(context.connected.size() > 1 && context.connected[1]),
        amp_(context.sampleRate), sweep_(context.sampleRate), lowpass_(context.sampleRate), osc_(context) {}

  void note(const NoteEvent& event) override {
    if (event.type == NoteType::On) {
      if (amp_.idle()) { pos_ = event.note; silent_ = true; }   // (a note on a sounding voice only moves the pitch)
      started_ = true;
      note_ = event.note; velocity_ = event.vel;
      amp_.on(); sweep_.on();
    } else if (event.type == NoteType::Off || event.type == NoteType::AllOff) {
      amp_.off(); sweep_.off();
    } else if (event.type == NoteType::Cut) {
      amp_.cut(); sweep_.cut();
    }
  }

  bool busy() const override { return !amp_.idle(); }   // the release runs to its end, so the voice's next note starts afresh

  void process(const float* const* inputs, float* const* outputs, int n, const float* params, const int* slots) override {
    float* outL = outputs[0];
    float* outR = outputs[1];
    if (amp_.idle()) { std::fill(outL, outL + n, 0.0f); std::fill(outR, outR + n, 0.0f); return; }
    auto g = [&](int i) -> double { return params[slots[i]]; };
    amp_.set(g(kAtk), g(kDec), g(kSus), g(kRel));
    const double filterOn = g(kFilter) >= 0.5 ? 1 : 0;
    const double glideMs = g(kGlide);
    if (glideMs > 0.5) pos_ += (note_ - pos_) * (1 - js::exp(-n / (sampleRate_ * glideMs * 0.001 / 3)));
    else pos_ = note_;
    if (started_) {
      osc_.start(note_, jsRoundInt(g(kQuality)), {g(kBandwidth), g(kSpread), g(kTilt), g(kEvenOdd), g(kStretch), jsRoundInt(g(kHarmonics))}, silent_);
      if (silent_) { wet_ = filterOn; lowpass_.reset(); }
      started_ = silent_ = false;
    }
    const double freq = 440 * js::pow(2, (pos_ + g(kTune) - 69) / 12);
    osc_.render(n, freq * (pitchOn_ ? js::pow(2, inputs[0][0]) : 1), g(kMotion), g(kWidth), outL, outR);
    if (filterOn > 0 || wet_ > 0) filterBlock(outL, outR, n, filterOn, params, slots, cutOn_ ? inputs[1] : nullptr);
    const double level = g(kLevel) * (1 - g(kVel) + g(kVel) * velocity_);
    for (int i = 0; i < n; i++) {
      const double e = amp_.next() * level;
      outL[i] = static_cast<float>(outL[i] * e); outR[i] = static_cast<float>(outR[i] * e);
    }
  }

private:
  // The filter over a block, in place.
  void filterBlock(float* outL, float* outR, int n, double on, const float* params, const int* slots, const float* cutIn) {
    auto g = [&](int i) -> double { return params[slots[i]]; };
    sweep_.set(g(kFatk), g(kFdec), g(kFsus), g(kFrel));
    const double cutoff = g(kCutoff), res = g(kRes), depth = g(kFenv), keyOct = (g(kKeytrack) * (pos_ - 60)) / 12, step = 1000 / (kSwitchMs * sampleRate_);
    if (wet_ == 0) lowpass_.reset();
    for (int i = 0; i < n; i++) {
      const double e = sweep_.next();
      if (i % kSubBlock == 0) lowpass_.set(cutoff * js::pow(2, depth * e + keyOct + (cutIn ? cutIn[i] : 0)), res);
      const double left = lowpass_.left(outL[i]), right = lowpass_.right(outR[i]);
      if (wet_ != on) wet_ = on > 0 ? std::min(1.0, wet_ + step) : std::max(0.0, wet_ - step);
      outL[i] = static_cast<float>(wet_ * left + (1 - wet_) * outL[i]);
      outR[i] = static_cast<float>(wet_ * right + (1 - wet_) * outR[i]);
    }
  }

  double sampleRate_;
  bool pitchOn_, cutOn_;
  Adsr amp_, sweep_;      // loudness, and the filter's cutoff
  SteepLowPass lowpass_;
  double wet_ = 0;        // how much of the filtered sound is heard: 0 or 1, or on the way when the filter was just switched
  SpreadVoice osc_;
  int note_ = 60;
  double pos_ = 60, velocity_ = 1;
  bool started_ = false, silent_ = true;   // started: a note has come since the last block; silent: it came to a silent voice
};

}  // namespace

void registerPadSynth(NodeRegistry& registry) {
  NodeType type;
  type.type = "padsynth";
  type.inputs = {"pitch", "cut"};
  type.outputs = {"out"};
  type.kinds = {{"pitch", PortKind::Control}, {"cut", PortKind::Control}, {"out", PortKind::Stereo}};
  type.params = {
    {"bandwidth", 1, 400, 45},
    {"spread", 0, 2, 1},
    {"tilt", -12, 12, 0},
    {"evenodd", -1, 1, 0},
    {"stretch", 0, 1, 0},
    {"harmonics", 1, 64, 32, true},
    {"width", 0, 1, 0.8},
    {"motion", 0, 1, 0.4},
    {"tune", -48, 48, 0},
    {"glide", 0, 2000, 0},
    {"atk", 0.1, 5000, 900},
    {"dec", 1, 5000, 800},
    {"sus", 0, 1, 0.9},
    {"rel", 1, 5000, 1500},
    {"vel", 0, 1, 0.4},
    {"level", 0, 1, 0.5},
    {"quality", 0, 2, 0, true},   // 0 standard, 1 eco (a shorter table), 2 high (a longer one)
    {"filter", 0, 1, 0, true},
    {"cutoff", 20, 20000, 500},
    {"res", 0, 1, 0.15},
    {"fenv", -8, 8, 3},
    {"keytrack", 0, 1, 0.5},
    {"fatk", 0.1, 5000, 1200},
    {"fdec", 1, 5000, 2500},
    {"fsus", 0, 1, 0.4},
    {"frel", 1, 5000, 1500},
  };
  for (std::size_t i = kCutoff; i < type.params.size(); i++) type.params[i].needs = "filter";
  type.create = [](const NodeContext& context) { return std::make_unique<PadSynth>(context); };
  registry.add(std::move(type));
}

}  // namespace wax
