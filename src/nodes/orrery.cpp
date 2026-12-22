// Orrery: a synth whose waveform is a slowly swaying ring. The note reads round the ring at audio rate, so the ring's shape is the tone;
// four LFOs travel round it as orbiters and press on it, and every note strikes it. An orbiter's phase is a place, so resetting it moves
// the push and the ring's inertia takes up the jump. Native first (the web app has none yet); the design is in docs/orrery.md.
// Monophonic, last note wins; put a voices node after it for chords.
#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "nodes/all_nodes.h"
#include "nodes/bezierenv.h"
#include "nodes/drawings.h"
#include "nodes/orrery_filter.h"
#include "nodes/orrery_matrix.h"
#include "nodes/orrery_ring.h"
#include "nodes/shared_dsp.h"

namespace wax {
namespace {

using namespace orrery;

constexpr int kOrbiters = 4;

enum Param {
  kTune = 0, kFine, kGlide, kTilt, kOdd, kStretch, kSpeed, kStiff, kRingTime, kStrike, kStrikePos, kStrikeSoft,
  kFirstOrbiter,   // kOrbiterParams for each of the four
  kPhaseAll = kFirstOrbiter + kOrbiters * 6, kRestart, kWidth, kFocus, kATime, kVel, kLevel,
  kFirstFilter,   // kFilterParams for each of the two
  kModTime = kFirstFilter + 2 * 7,
  kFirstAmount    // the sixteen amounts of the matrix
};
enum OrbiterParam { kRate = 0, kAmount, kSoft, kStart, kPhase, kReset, kOrbiterParams };
static_assert(kOrbiterParams == 6);
enum FilterParam { kKind = 0, kCut, kSlope, kRes, kTrack, kSplit, kVowel, kFilterParams };
static_assert(kFilterParams == 7);
constexpr int kFirstIn = 1;   // the input in1; in2 to in4 follow

std::vector<ParamSpec> orreryParams();

class Orrery final : public Node {
public:
  explicit Orrery(const NodeContext& context)
      : sampleRate_(context.sampleRate), clock_(context.clock), pitchOn_(!context.connected.empty() && context.connected[0]),
        amp_(context.sampleRate, defaultDrawing("orrery", "amp")), mod_(context.sampleRate, defaultDrawing("orrery", "mod")), bank_(context.sampleRate),
        specs_(orreryParams()), matrix_(specs_, kFirstAmount), dice_(2463534242u) {
    if (context.nextInstance) dice_ += 2654435761u * static_cast<std::uint32_t>(context.nextInstance("orrery"));   // every voice rolls its own
    if (dice_ == 0) dice_ = 1;
    amp_.setDrawing(context.data, "amp");
    mod_.setDrawing(context.data, "mod");
    if (context.data) matrix_.setRoutes(readRoutes(*context.data));
  }

  bool busy() const override { return !amp_.idle(); }

  void data(const Json& data) override {
    amp_.setDrawing(&data, "amp");
    mod_.setDrawing(&data, "mod");
    matrix_.setRoutes(readRoutes(data));
  }

  void note(const NoteEvent& event) override {
    if (event.type == NoteType::On) {
      if (amp_.idle()) fromSilence_ = true;
      note_ = event.note;
      velocity_ = event.vel;
      struck_ = true;
      amp_.on();
      mod_.on();
    } else if (event.type == NoteType::Off || event.type == NoteType::AllOff) { amp_.off(); mod_.off(); }
    else { amp_.cut(); mod_.cut(); }
  }

  void process(const float* const* inputs, float* const* outputs, int n, const float* params, const int* slots) override {
    if (amp_.idle() && silent_ && !struck_) {
      std::fill(outputs[0], outputs[0] + n, 0.0f);
      std::fill(outputs[1], outputs[1] + n, 0.0f);
      return;
    }
    params_ = params;
    slots_ = slots;
    inputs_ = inputs;
    bend_ = pitchOn_ ? static_cast<double>(inputs[0][0]) * 12 : 0;
    if (struck_) untilStep_ = 0;   // a note starts on its own sample, not at the next step
    for (int i = 0; i < n; i++) {
      if (untilStep_ == 0) { controlStep(i); untilStep_ = kControlStep; }
      untilStep_--;
      bank_.next(outputs[0][i], outputs[1][i]);
    }
    lastFrame_ = blockFrame() + n;
  }

private:
  double value(int param) const { return matrix_[param]; }                    // moved by the matrix
  double written(int param) const { return params_[slots_[param]]; }           // as the slider or the pattern has it
  std::int64_t blockFrame() const { return clock_ ? clock_->frame : lastFrame_; }

  // One step of everything slow, `at` samples into the block.
  void controlStep(int at) {
    const double seconds = kControlStep / sampleRate_;
    const bool struck = struck_, fromSilence = fromSilence_;
    struck_ = fromSilence_ = false;
    if (struck) startSources(fromSilence);
    matrix_.apply(params_, slots_, sources_);   // (what the sources move by: their own rates and times)
    const bool fresh = fromSilence || (struck && value(kRestart) >= 0.5);
    amp_.setTime(value(kATime));
    mod_.setTime(value(kModTime));
    double envelope = 0;
    for (int i = 0; i < kControlStep; i++) { envelope = amp_.next(); sources_[kModEnvelope] = mod_.next(); }
    sources_[kAmpEnvelope] = envelope;
    moveOrbiters(at, struck, fromSilence);
    for (int i = 0; i < 4; i++) sources_[static_cast<std::size_t>(kIn1 + i)] = inputs_[kFirstIn + i][at];
    if (!matrix_.empty()) matrix_.apply(params_, slots_, sources_);   // and with the sources where they are now, everything else
    const double byVelocity = 1 - value(kVel) + value(kVel) * velocity_;

    const double wantedNote = note_;
    glideNote_ = fromSilence || value(kGlide) < 1 ? wantedNote : wantedNote + (glideNote_ - wantedNote) * std::exp(-seconds * 3000 / value(kGlide));
    const double hz = 440 * std::exp2((glideNote_ + value(kTune) + value(kFine) / 100 + bend_ - 69) / 12);
    const int count = bank_.partialsBelowTop(hz);

    if (struck || ringSetIn_ == 0) {   // (the ring's inertia smooths this, and a moving setting is dear to work out)
      ring_.set({value(kTilt), value(kOdd), value(kSpeed), value(kStiff), value(kRingTime)}, seconds);
      ringSetIn_ = kStepsPerRingSetting;
    }
    ringSetIn_--;
    Harmonics pushes;
    for (int o = 0; o < kOrbiters; o++) {
      push_[o].set(orbiterParam(o, kAmount), orbiterParam(o, kSoft));
      push_[o].addAt(orbiter_[o].phase, pushes, kPartials);
    }
    if (fromSilence) bank_.silence();
    else if (fresh) bank_.restart();
    if (fresh) ring_.settle(pushes);
    if (struck) {
      Push blow;
      blow.set(value(kStrike) * byVelocity, value(kStrikeSoft));
      Harmonics hit;
      blow.addAt(value(kStrikePos), hit, kPartials);
      ring_.strike(hit);
    }
    ring_.step(pushes, kPartials);
    if (!matrix_.empty()) {
      const std::array<double, 2> bend = ring_.bend();
      sources_[kPickup1] = bend[0];
      sources_[kPickup2] = bend[1];
    }

    tunePartials(hz);
    filters_.step({filterSettings(0), filterSettings(1)}, octave_, (glideNote_ - 60) / 12, count, fromSilence);
    const double loudness = envelope * byVelocity * value(kLevel);
    silent_ = amp_.idle() && loudness == 0 && silentNext_;   // (one more step after the envelope ends, to glide down to nothing)
    silentNext_ = loudness == 0;
    bank_.glideTo(placePartials(loudness, count), count);
  }

  // The sources a new note sets. After silence the ones that move start from nothing, so the note does not depend on the last one.
  void startSources(bool fromSilence) {
    if (fromSilence) sources_ = {};
    sources_[kAlways] = 1;
    sources_[kVelocity] = velocity_;
    sources_[kKey] = (note_ - 60) / 60.0;
    dice_ ^= dice_ << 13;
    dice_ ^= dice_ >> 17;
    dice_ ^= dice_ << 5;
    sources_[kRandom] = dice_ / 2147483648.0 - 1;
  }

  double orbiterParam(int orbiter, int param) const { return value(kFirstOrbiter + orbiter * kOrbiterParams + param); }

  FilterSettings filterSettings(int filter) const {
    const auto of = [&](int param) { return value(kFirstFilter + filter * kFilterParams + param); };
    return {static_cast<FilterKind>(static_cast<int>(of(kKind) + 0.5)), of(kCut), of(kSlope), of(kRes), of(kTrack), of(kSplit), of(kVowel)};
  }

  // Moves the orbiters on by one step, after any reset that is due.
  void moveOrbiters(int at, bool struck, bool fromSilence) {
    const std::int64_t frame = blockFrame();
    const int allSlot = slots_[kPhaseAll];
    for (int o = 0; o < kOrbiters; o++) {
      const double rate = orbiterParam(o, kRate), start = orbiterParam(o, kStart);
      const OrbitReset reset = static_cast<OrbitReset>(static_cast<int>(orbiterParam(o, kReset) + 0.5));
      if (reset == OrbitReset::Song && clock_ && clock_->playing) {
        const double ticks = clock_->songPos + at / clock_->tickSamples;
        orbiter_[o].place(start + ticks * clock_->tickSamples / sampleRate_ * rate);
      } else {
        // it kept going round while the voice was silent and not run
        if (fromSilence) orbiter_[o].travel(static_cast<double>(frame - lastFrame_) / sampleRate_ * rate);
        const bool atStart = struck && reset == OrbitReset::Note;
        if (atStart) orbiter_[o].place(start);
        applyWrite(o, slots_[kFirstOrbiter + o * kOrbiterParams + kPhase], seenPhase_[o], written(kFirstOrbiter + o * kOrbiterParams + kPhase), rate, frame, fromSilence, atStart);
        applyWrite(o, allSlot, seenAll_[o], start + written(kPhaseAll), rate, frame, fromSilence, atStart);
        orbiter_[o].travel(kControlStep / sampleRate_ * rate);
      }
      sources_[static_cast<std::size_t>(kOrbit1 + o)] = std::sin(kTwoPi * orbiter_[o].phase);
    }
  }

  // A pattern has written an orbiter's phase: it goes there, also when the value is the same as before. A write made while this voice
  // was silent still counts for an orbiter that runs free (it has moved on since); one that a note has just put at its start only heeds a
  // write on the note's own row.
  void applyWrite(int orbiter, int slot, std::uint32_t& seen, double phase, double rate, std::int64_t frame, bool fromSilence, bool atStart) {
    if (!clock_) return;
    const std::size_t index = static_cast<std::size_t>(slot);
    const std::uint32_t stamp = clock_->stamps[index];
    if (stamp == seen) return;
    seen = stamp;
    const std::int64_t age = frame - clock_->writtenAt[index];
    if (atStart && age > 0) return;
    orbiter_[orbiter].place(phase);
    if (fromSilence) orbiter_[orbiter].travel(static_cast<double>(age) / sampleRate_ * rate);
  }

  void tunePartials(double hz) {
    const double stretch = value(kStretch);
    if (hz == tunedHz_ && stretch == tunedStretch_) return;
    tunedHz_ = hz;
    tunedStretch_ = stretch;
    const double stiffness = stretch * stretch * 0.02;   // as a stiff string: the higher, the further sharp
    for (int k = 0; k < kPartials; k++) {
      const double m = k + 1;
      frequency_[k] = hz * m * std::sqrt((1 + stiffness * m * m) / (1 + stiffness));
      octave_[k] = std::log2(frequency_[k]);
      room_[k] = bank_.roomFor(frequency_[k]);
      bank_.setFrequency(k, frequency_[k]);
    }
  }

  // Turns the ring's shape into levels for either ear. A partial stands to the left or right as its wave stands on the ring; what one ear
  // loses the other gains, so left plus right is always the plain partial (unless a filter is split between the ears).
  const Levels& placePartials(double loudness, int count) {
    const Harmonics& shape = ring_.shape;
    double power = 1e-6;
    for (int k = 0; k < kPartials; k++) power += shape.re[k] * shape.re[k] + shape.im[k] * shape.im[k];
    // An orbiter at the speed of the ring's own waves makes it swell a lot. Most of that is held back, so it is heard as tone, not as level.
    const double level = 0.5 * loudness / std::pow(power, 0.4);
    const double width = value(kWidth), focus = value(kFocus) * value(kFocus);
    for (int k = 0; k < count; k++) {
      const double re = shape.re[k], im = shape.im[k], f2 = frequency_[k] * frequency_[k];
      const double side = width * f2 / (f2 + focus) * im / std::sqrt(re * re + im * im + 1e-18);
      const double left = level * room_[k] * filters_.left[k] * (1 - side), right = level * room_[k] * filters_.right[k] * (1 + side);
      levels_.left.re[k] = left * re;
      levels_.left.im[k] = left * im;
      levels_.right.re[k] = right * re;
      levels_.right.im[k] = right * im;
    }
    return levels_;
  }

  double sampleRate_;
  const Clock* clock_;
  bool pitchOn_;
  BezierEnvelope amp_, mod_;
  Ring ring_;
  PartialBank bank_;
  std::array<Orbiter, kOrbiters> orbiter_;
  std::array<Push, kOrbiters> push_;
  std::array<std::uint32_t, kOrbiters> seenPhase_{}, seenAll_{};   // the pattern writes already heeded
  PartialFilters filters_;
  Levels levels_;
  std::vector<ParamSpec> specs_;
  Matrix matrix_;
  std::array<double, kSources> sources_{};
  std::uint32_t dice_;
  std::array<double, kPartials> frequency_{}, octave_{}, room_{};
  double tunedHz_ = 0, tunedStretch_ = 0;

  const float* params_ = nullptr;   // this block's
  const int* slots_ = nullptr;
  const float* const* inputs_ = nullptr;
  double bend_ = 0;                 // semitones from the pitch wire

  double glideNote_ = 60, velocity_ = 1;
  static constexpr int kStepsPerRingSetting = 4;
  int note_ = 60, untilStep_ = 0, ringSetIn_ = 0;
  bool struck_ = false, fromSilence_ = false, silent_ = true, silentNext_ = true;
  std::int64_t lastFrame_ = 0;      // up to where this voice has run
};

std::vector<ParamSpec> orreryParams() {
  std::vector<ParamSpec> params = {
    {"tune", -24, 24, 0}, {"fine", -100, 100, 0}, {"glide", 0, 2000, 0},
    {"tilt", 0, 24, 9}, {"odd", 0, 1, 0}, {"stretch", 0, 1, 0}, {"speed", 0.05, 40, 1.5}, {"stiff", 0, 1, 0.2}, {"ring", 0.05, 20, 2.5},
    {"strike", 0, 2, 0.6}, {"strikepos", 0, 1, 0.23}, {"strikesoft", 0, 1, 0.4},
  };
  static constexpr double kRates[kOrbiters] = {0.13, -0.37, 1.1, 5}, kAmounts[kOrbiters] = {0.5, 0.35, 0, 0};
  for (int o = 0; o < kOrbiters; o++) {
    const std::string number = std::to_string(o + 1);
    params.push_back({"rate" + number, -30, 30, kRates[o]});
    params.push_back({"amt" + number, 0, 2, kAmounts[o]});
    params.push_back({"soft" + number, 0, 1, 0.5});
    params.push_back({"start" + number, 0, 1, 0});
    params.push_back({"phase" + number, 0, 1, 0});
    params.push_back({"reset" + number, 0, 2, 0, true});   // OrbitReset
  }
  params.insert(params.end(), {{"phaseall", 0, 1, 0}, {"restart", 0, 1, 0, true}, {"width", 0, 1, 0.8}, {"focus", 20, 1000, 160},
                               {"atime", 5, 20000, 1500}, {"vel", 0, 1, 0.5}, {"level", 0, 1, 0.5}});
  for (const std::string number : {"1", "2"}) {
    params.push_back({"filter" + number, 0, 6, 0, true});   // FilterKind
    params.push_back({"cut" + number, 20, 20000, number == "1" ? 20000.0 : 1000.0});
    params.push_back({"slope" + number, 3, 96, 24});
    params.push_back({"res" + number, 0, 1, 0});
    params.push_back({"track" + number, 0, 1, 0});
    params.push_back({"split" + number, -3, 3, 0});
    params.push_back({"vowel" + number, 0, 4, 0});
  }
  params.push_back({"modtime", 5, 20000, 500});
  for (int route = 1; route <= kRoutes; route++) params.push_back({"mod" + std::to_string(route), -1, 1, 0});
  return params;
}

}  // namespace

void registerOrrery(NodeRegistry& registry) {
  NodeType type;
  type.type = "orrery";
  type.inputs = {"pitch", "in1", "in2", "in3", "in4"};
  type.outputs = {"out"};
  type.kinds = {{"pitch", PortKind::Control}, {"in1", PortKind::Control}, {"in2", PortKind::Control}, {"in3", PortKind::Control}, {"in4", PortKind::Control}, {"out", PortKind::Stereo}};
  type.params = orreryParams();
  type.create = [](const NodeContext& context) { return std::make_unique<Orrery>(context); };
  registry.add(std::move(type));
}

}  // namespace wax
