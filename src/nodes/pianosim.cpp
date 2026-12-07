// PianoSim and its parts (pianosim_core.h has the physics):
//
//   pianosim     the complete piano voice: hammer, strings, longitudinal part and a small modal soundboard of its own.
//   pianostring  the same hammer, strings and longitudinal part without a body: the dry force on the bridge. Put one soundboard
//                after the voices node and every note shares it (more body for less work).
//   soundboard   the shared body: a multi-rate FIR, one per channel.
//
// Each note's velocity is its hammer's speed (`vel` sets how much it counts); `gain` is the overall level.
// Monophonic like the other synths: the voices node gives each key its own copy. Not in the web app yet.
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <memory>

#include "nodes/all_nodes.h"
#include "nodes/pianosim_core.h"

namespace wax {
namespace {

using namespace pianosim;

enum StringParam { kGain = 0, kVel, kHard, kPos, kDecay, kBright, kInharm, kDetune, kLong, kRelease, kPedal, kTune, kWidth, kQuality, kOvLfo, kOvAmount, kOvRatio, kOvEvery, kOvSpread, kOvOnset, kKnock, kThump, kSparkle, kSparkleLength, kBloom, kBoard, kDense, kPlate };

std::vector<ParamSpec> stringParams() {
  return {
    {"gain", 0, 1, 0.75},         // the overall level (1 is what 0.333 was: the old top end was far too loud)
    {"vel", 0, 1, 1},             // how much a note's velocity sets the hammer's speed (0: every note at full speed)
    {"hard", 0, 1, 0.7},          // the felt: soft and mellow to hard and bright (0.7: a firm, voiced-up felt)
    {"pos", 0.04, 0.4, 0.12},     // where the hammer strikes, as a fraction of the string from the agraffe
    {"decay", 1, 40, 12},         // seconds for the after sound to fall 60 dB at middle C
    {"bright", 0, 1, 0.6},        // the loss FIR: how long the high partials last
    {"inharm", 0, 1, 0.5},        // the strings' stiffness: how far the partials run sharp (0.5 is a real piano)
    {"detune", 0, 10, 1.5},       // cents between the strings of a key
    {"long", 0, 1, 0.35},         // the longitudinal part: the metallic bite of the bass
    {"release", 20, 2000, 150},   // ms for the damper to still a released key
    {"pedal", 0, 1, 0},           // the sustain pedal: above half, the dampers stay up
    {"tune", -48, 48, 0},
    {"width", 0, 1, 0.5},         // the keys spread from left (bass) to right (treble)
    {"quality", 0, 1, 0, true},   // 0 standard, 1 eco (one string fewer, a shorter dispersion chain)
    {"ovlfo", 0, 1, 0, true},     // the overtone LFO on (1) or off: each overtone's level swells at c x its own frequency
    {"ovamt", 0, 1, 0.5},         // how deep: 1 takes an overtone to silence between its pulses
    {"ovratio", 0, 1, 0.5},       // c, the LFO's rate as a share of each overtone's frequency: 0.0005 at 0 to 0.05 at 1 (log)
    {"ovevery", 1, 5, 1, true},
    {"ovspread", 0, 1, 0.6},      // how far apart the overtones' cycles start (0: all together)   // the overtone sounds on every n-th cycle of its LFO
    {"ovonset", 10, 1000, 120},
    {"knock", 0, 1, 0.3},         // the hammer hitting the strings: a short click ringing the plate, strongest in the treble
    {"thump", 0, 1, 0.5},
    {"sparkle", 0, 1, 0.4},       // a burst of brightness just after the strike, dying away (how much)
    {"sparklen", 0.25, 4, 1},
    {"bloom", 0, 1, 0.8},         // how much the note swells over its first few ms instead of starting at full level     // how long it lasts, times the length the pitch gives it (60 ms at middle C)         // the key hitting the keybed: a dull wooden knock, later after the strike the harder the blow   // ms it takes to come in after the strike (it shapes the body, not the transient)
  };
}

VoiceSettings settingsOf(const float* params, const int* slots) {
  const auto g = [&](int i) { return static_cast<double>(params[slots[i]]); };
  VoiceSettings s;
  s.velSense = g(kVel); s.hard = g(kHard); s.pos = g(kPos); s.decay = g(kDecay); s.bright = g(kBright); s.inharm = g(kInharm);
  s.detune = g(kDetune); s.longAmount = g(kLong); s.release = g(kRelease); s.pedal = g(kPedal); s.tune = g(kTune);
  s.eco = g(kQuality) >= 0.5;
  s.lfoOn = g(kOvLfo) >= 0.5; s.lfoAmount = g(kOvAmount); s.lfoRatio = 0.0005 * std::pow(100.0, g(kOvRatio)); s.lfoEvery = static_cast<int>(std::lround(g(kOvEvery))); s.lfoSpread = g(kOvSpread); s.lfoOnset = g(kOvOnset);
  return s;
}

// The strings of one key; with `body`, also the complete pianosim's own soundboard.
class PianoSimNode final : public Node {
public:
  PianoSimNode(const NodeContext& context, bool body)
      : fs_(context.sampleRate), body_(body), pitchOn_(!context.connected.empty() && context.connected[0]), voice_(context.sampleRate) {
    if (body_) { board_.set(fs_, 0x5eed1234u); dense_.set(fs_); }
    noise_.set(fs_);
  }

  void note(const NoteEvent& event) override {
    if (event.type == NoteType::On) { pending_ = true; note_ = event.note; velocity_ = event.vel; }
    else if (event.type == NoteType::Off || event.type == NoteType::AllOff) released_ = true;
    else if (event.type == NoteType::Cut) { voice_.cut(); board_.clear(); dense_.clear(); noise_.clear(); sparkle_.clear(); dcIn_ = dcOut_ = 0; }
  }

  void process(const float* const* inputs, float* const* outputs, int n, const float* params, const int* slots) override {
    const VoiceSettings s = settingsOf(params, slots);
    if (pending_) {
      pending_ = false;
      voice_.strike(note_, velocity_, pitchOn_ ? inputs[0][0] : 0.0, s);
      lfo_.strike(fs_, voice_.fundamental(), voice_.inharmonicity(), s.lfoSpread, s.lfoEvery);
      const double speed = 1 - s.velSense + s.velSense * std::clamp(velocity_, 0.0, 1.0);
      noise_.strike(speed, note_ + s.tune, params[slots[kKnock]], params[slots[kThump]]);
      sparkle_.strike(fs_, voice_.fundamental(), speed, params[slots[kSparkle]], params[slots[kSparkleLength]]);
      // the bloom: a recorded piano note does not start at full level. Measured on a grand (C2, C4): it rises some 30 dB over its
      // first 3 to 4 ms, then swells by another 6 or 7 dB over the next 10 to 20 ms as the strings hand their energy to the bridge
      // and the board (the bass slower). Two exponential approaches, the fast one and the swell, both scaled by the note's pitch.
      bloomDepth_ = params[slots[kBloom]];
      bloomAge_ = -(1 - s.pos) * 0.5 / voice_.fundamental() * fs_;   // it starts when the first wave reaches the bridge (in the bass, ms after the strike)
      const double scale = std::clamp(std::pow(261.6 / voice_.fundamental(), 0.6), 0.4, 3.0);
      bloomFast_ = 0.0012 * std::pow(scale, 1.5) * fs_;   // (the bass rises much more slowly: 4 ms or so at C2)
      bloomTau_ = 0.008 * scale * fs_;
      if (body_) {
        // up the keyboard the strings sit on a short, stiff stretch of bridge: the board's modes ring less and less long, and the
        // ring is more and more the frame's and the case's: a short, bright, plate-like diffuse one (from middle C up)
        treble_ = std::clamp((note_ + s.tune - 60) / 48.0, 0.0, 1.0) * params[slots[kPlate]];
        middle_ = std::exp(-std::pow((note_ + s.tune - 60) / 14.0, 2));   // around middle C
        board_.set(fs_, 0x5eed1234u, 1 - 0.75 * treble_);
        dense_.tune(0.32 - 0.12 * treble_, 2500 + 8000 * treble_);   // short and bright up there
      }
      // the keys spread across the stereo field like a piano seen from the player's seat
      const double pan = std::clamp((note_ - 64) / 44.0, -1.0, 1.0) * params[slots[kWidth]];
      panL_ = std::cos((pan + 1) * kPi / 4); panR_ = std::sin((pan + 1) * kPi / 4);
    }
    if (released_) { released_ = false; voice_.release(s); }
    if (s.pedal != lastPedal_ || s.release != lastRelease_) { voice_.applyDamper(s); lastPedal_ = s.pedal; lastRelease_ = s.release; }
    const double gain = params[slots[kGain]] * kOutScale, board = body_ ? params[slots[kBoard]] : 0, dense = body_ ? params[slots[kDense]] : 0;
    const double dcPole = 1 - 2 * kPi * 8 / fs_;   // the DC blocker: a highpass at 8 Hz
    float* left = outputs[0];
    float* right = outputs[1];
    for (int i = 0; i < n; i++) {
      double y = voice_.sounding() ? voice_.step(s.longAmount) + noise_.step() : 0;   // the strings, and the strike's own noises
      if (body_) {
        const double plate = dense + (1 - dense) * (0.4 * treble_ + 0.25 * middle_);   // (the middle and the treble lean a little more on the dense ring)
        y = y * (1 - 0.7 * board) + board * ((1 - plate) * (1 - 0.3 * treble_) * board_.step(y) + plate * dense_.step(y) * kDenseGain) * kBodyGain;
      }
      if (voice_.sounding()) y = lfo_.step(y, s);
      y = sparkle_.step(y);   // the burst of brightness after the strike
      if (bloomDepth_ > 0 && bloomAge_ < 12 * bloomTau_) {
        const double age = std::max(0.0, bloomAge_);
        const double fast = 1 - std::exp(-age / bloomFast_), swell = 1 - 0.55 * std::exp(-age / bloomTau_);
        y *= 1 - bloomDepth_ * (1 - fast * swell);
        bloomAge_++;
      }   // the overtones' LFO (nothing when it is off, or the voice is silent)
      // the string's bridge force has an offset that follows the note's level (it pushed the output well off centre): taken out here
      const double centred = y - dcIn_ + dcPole * dcOut_;
      dcIn_ = y;
      dcOut_ = centred;
      y = centred;
      left[i] = static_cast<float>(y * gain * panL_);
      right[i] = static_cast<float>(y * gain * panR_);
    }
  }

  bool busy() const override { return voice_.sounding(); }

private:
  static constexpr double kOutScale = 0.008 / 3, kBodyGain = 6, kDenseGain = 0.1;   // (gain 1 = the old 0.333)
  double fs_;
  bool body_, pitchOn_;
  PianoVoice voice_;
  ModalBody board_;
  bool pending_ = false, released_ = false;
  int note_ = 60;
  double velocity_ = 1, panL_ = 0.7071, panR_ = 0.7071, lastPedal_ = -1, lastRelease_ = -1;
  double dcIn_ = 0, dcOut_ = 0;
  OvertoneLfo lfo_;
  double treble_ = 0, middle_ = 0, bloomDepth_ = 0, bloomAge_ = 1e12, bloomTau_ = 240, bloomFast_ = 60;   // how far up the keyboard (from middle C), times the plate setting
  StrikeNoise noise_;
  AttackSparkle sparkle_;
  DenseBoard dense_;   // the DC blocker's last input and output
};

// One FIR body per channel, shared by all the notes that reach it.
class SoundboardNode final : public Node {
public:
  explicit SoundboardNode(const NodeContext& context) : left_(context.sampleRate), right_(context.sampleRate) {}

  void process(const float* const* inputs, float* const* outputs, int n, const float* params, const int* slots) override {
    const double mix = params[slots[0]], length = params[slots[1]], tone = params[slots[2]], gain = params[slots[3]];
    if (std::abs(length - length_) > 0.5 || std::abs(tone - tone_) > 0.005) {   // the body is built again when its shape changes
      length_ = length; tone_ = tone;
      left_.design(length, tone, 0x1badf00du);
      right_.design(length, tone, 0x0ddba11u);
    }
    const double wet = std::sin(mix * kPi / 2), dry = std::cos(mix * kPi / 2);
    for (int i = 0; i < n; i++) {
      const double l = inputs[0][i], r = inputs[1][i];
      // the dry signal waits as long as the body's low band does, so the two line up
      dryL_[static_cast<std::size_t>(at_)] = l; dryR_[static_cast<std::size_t>(at_)] = r;
      at_ = (at_ + 1) % kLatency;
      const double bl = left_.step(l), br = right_.step(r);
      outputs[0][i] = static_cast<float>((dry * dryL_[static_cast<std::size_t>(at_)] + wet * bl) * gain);
      outputs[1][i] = static_cast<float>((dry * dryR_[static_cast<std::size_t>(at_)] + wet * br) * gain);
    }
  }

private:
  static constexpr int kLatency = 2 * Soundboard::kHalfTaps;
  Soundboard left_, right_;
  double length_ = -1, tone_ = -1;
  std::array<double, kLatency> dryL_{}, dryR_{};
  int at_ = 0;
};

}  // namespace

void registerPianoSim(NodeRegistry& registry) {
  for (const bool body : {true, false}) {
    NodeType type;
    type.type = body ? "pianosim" : "pianostring";
    type.inputs = {"pitch"};
    type.outputs = {"out"};
    type.kinds = {{"pitch", PortKind::Control}, {"out", PortKind::Stereo}};
    type.params = stringParams();
    if (body) type.params.push_back({"board", 0, 1, 0.6});
    if (body) type.params.push_back({"dense", 0, 1, 0.4});
    if (body) type.params.push_back({"plate", 0, 1, 0.7});   // how far the treble moves from the board's modes to a plate-like ring   // the board's dense part (many overlapping resonances) against its modal part   // its own soundboard: 0 the bare strings, 1 all body
    type.create = [body](const NodeContext& context) { return std::make_unique<PianoSimNode>(context, body); };
    registry.add(std::move(type));
  }
  NodeType board;
  board.type = "soundboard";
  board.inputs = {"in"};
  board.outputs = {"out"};
  board.kinds = {{"in", PortKind::Stereo}, {"out", PortKind::Stereo}};
  board.isEffect = true;
  board.params = {
    {"mix", 0, 1, 0.8},          // the body against the bare bridge
    {"length", 20, 200, 80},     // ms of body response
    {"tone", 0, 1, 0.5},         // dark to bright wood
    {"gain", 0, 2, 1},
  };
  board.latency = [](const std::map<std::string, double>&, double) { return 2.0 * Soundboard::kHalfTaps; };
  board.create = [](const NodeContext& context) { return std::make_unique<SoundboardNode>(context); };
  registry.add(std::move(board));
}

}  // namespace wax
