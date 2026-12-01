// Djembe: a goblet hand drum with a few eccentric habits. A bank of modes rings for the head, a low boom for the goblet body, noise for
// the hand, band-passed noise for the rim's jingles, and a drawn pitch curve bends every hit on top of the pitch the head makes itself.
// `stroke` slides between bass, tone and slap. Monophonic: a new hit adds to what is ringing. Port of webtracker
// src/audio/nodes/djembe.js; its comments say what each parameter does.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "core/js_math.h"
#include "nodes/all_nodes.h"
#include "nodes/bezier.h"
#include "nodes/drawings.h"
#include "nodes/shared_dsp.h"

namespace wax {
namespace {

enum Param { kStroke = 0, kDecay, kSkin, kBend, kGoblet, kBodyHz, kRattle, kChaos, kCrack, kHuman, kDraw, kDrawMs, kTune, kVel, kLevel };

// The head's modes: the ratios of a round skin, how loud each starts in an open tone, and whether it is radial (no node line through
// the middle, so a hit in the middle still rings it)
struct Mode { double ratio, weight; bool radial; };
constexpr Mode kModes[] = {{1, 1, true},       {1.594, 0.62, false}, {2.136, 0.46, false}, {2.296, 0.36, true}, {2.653, 0.28, false},
                           {2.918, 0.22, false}, {3.156, 0.18, false}, {3.501, 0.15, false}, {3.6, 0.13, false},  {4.06, 0.11, false}};
constexpr int kCount = 10;

struct Stroke { double decay, bright, crack, body, centre, level; };
constexpr Stroke kBass{0.7, -1.2, 0.1, 1, 1, 1}, kTone{1, 0, 0.25, 0.35, 0, 1}, kSlap{0.45, 1.4, 1, 0.12, 0, 1.1};
Stroke mixStroke(const Stroke& a, const Stroke& b, double t) {
  return {a.decay + (b.decay - a.decay) * t, a.bright + (b.bright - a.bright) * t, a.crack + (b.crack - a.crack) * t,
          a.body + (b.body - a.body) * t,    a.centre + (b.centre - a.centre) * t, a.level + (b.level - a.level) * t};
}
Stroke strokeAt(double s) { return s < 0.5 ? mixStroke(kBass, kTone, s * 2) : mixStroke(kTone, kSlap, (s - 0.5) * 2); }

class Djembe final : public Node {
public:
  explicit Djembe(const NodeContext& context) : sampleRate_(context.sampleRate) { setDrawing(context.data); }

  void data(const Json& data) override { setDrawing(&data); }

  void note(const NoteEvent& event) override {
    if (event.type == NoteType::On) { note_ = event.note; velocity_ = std::max(0.0, std::min(1.0, event.vel)); pending_ = true; }
    else if (event.type == NoteType::Cut) { for (double& a : amp_) a = 0; bodyAmp_ = crackAmp_ = 0; }
  }

  void process(const float* const*, float* const* outputs, int n, const float* params, const int* slots) override {
    float* outL = outputs[0];
    float* outR = outputs[1];
    auto g = [&](int i) { return static_cast<double>(params[slots[i]]); };
    const double sr = sampleRate_;
    const double human = g(kHuman);
    const Stroke s = strokeAt(g(kStroke));
    const double base = 440 * js::pow(2, (note_ + g(kTune) - 69) / 12);

    if (pending_) strike(g, s, human, base);

    const double out = g(kLevel) * 0.28;
    const double bend = g(kBend) * (0.4 + 0.6 * velocity_), chaos = g(kChaos), rattle = g(kRattle);
    const double drawRange = g(kDraw), drawLen = std::max(1.0, g(kDrawMs) * 0.001 * sr);
    const double bodyHz = g(kBodyHz), bodyDecay = js::exp(-1 / (0.16 * sr)), crackDecay = js::exp(-1 / (0.005 * sr));
    const double hpCoef = js::exp(-2 * kPi * 1500 / sr), lpCoef = 1 - js::exp(-2 * kPi * 8000 / sr);
    // the jingles: a band-pass round 4.2 kHz (RBJ, constant 0 dB peak)
    const double w0 = 2 * kPi * std::min(4200.0, 0.45 * sr) / sr, alpha = js::sin(w0) / (2 * 3);
    const double ra0 = 1 + alpha, rb0 = alpha / ra0, ra1 = -2 * js::cos(w0) / ra0, ra2 = (1 - alpha) / ra0;
    for (int i = 0; i < n; i++) {
      // the pitch: the bend of the swinging skin (the main mode's level, squared), and the drawn curve, in semitones
      const double swing = amp_[0] / start0_, tension = 1 + 0.3 * bend * swing * swing;
      const double drawn = js::pow(2, (bezier::readEnvelope(pitchTable_, age_ / drawLen) - 0.5) * 2 * drawRange / 12);
      const double lift = tension * drawn;
      double y = 0, y0 = 0;
      if (amp_[0] > 1e-7) {   // the main mode first: the others hear where it is (chaos)
        phase_[0] += freq_[0] * lift / sr; phase_[0] -= std::floor(phase_[0]);
        y0 = js::sin(2 * kPi * phase_[0]) * amp_[0];
        y += y0; amp_[0] *= decay_[0];
      }
      const double pull = 1 + chaos * 0.12 * y0 / start0_;
      for (int k = 1; k < kCount; k++) {
        if (amp_[k] < 1e-7) continue;
        phase_[k] += freq_[k] * lift * pull / sr; phase_[k] -= std::floor(phase_[k]);
        y += js::sin(2 * kPi * phase_[k]) * amp_[k];
        amp_[k] *= decay_[k];
      }
      if (bodyAmp_ > 1e-7) {   // the goblet: a low boom that starts a little sharp, and follows the drawn curve a little
        bodyPhase_ += bodyHz * (1 + 0.25 * js::exp(-age_ / (0.012 * sr))) * js::pow(drawn, 0.25) / sr; bodyPhase_ -= std::floor(bodyPhase_);
        y += js::sin(2 * kPi * bodyPhase_) * bodyAmp_; bodyAmp_ *= bodyDecay;
      }
      const double r = rand();
      if (crackAmp_ > 1e-6) {   // the hand on the skin
        hp_ = r - hpx_ + hpCoef * hp_; hpx_ = r;
        lp_ += (hp_ - lp_) * lpCoef;
        y += lp_ * crackAmp_ * 1.3; crackAmp_ *= crackDecay;
      }
      if (rattle > 0 && start0_ > 1e-6) {   // the jingles buzz while the head moves
        const double v = rb0 * r + rb1_;
        rb1_ = -ra1 * v + rb2_; rb2_ = -rb0 * r - ra2 * v;
        y += v * rattle * std::abs(y0) / start0_ * hitGain_ * 0.9;
      }
      age_++;
      const double o = y * out;
      outL[i] = static_cast<float>(o);
      outR[i] = static_cast<float>(o);
    }
    if (!std::isfinite(hp_ + lp_ + bodyPhase_ + rb1_ + rb2_)) {
      hp_ = lp_ = hpx_ = rb1_ = rb2_ = 0;
      for (double& a : amp_) a = 0;
      bodyAmp_ = 0;
    }
  }

private:
  // A new hit: the modes get their pitch, their share of the hit and how fast they die; the body and the hand start
  template <class Get>
  void strike(const Get& g, const Stroke& s, double human, double base) {
    pending_ = false; age_ = 0;
    const double velAmt = g(kVel), loud = 1 - velAmt + velAmt * velocity_;
    const double r1 = rand(), r2 = rand();
    const double pitchJitter = 1 + r1 * 0.01 * human, levelJitter = 1 - std::abs(r2) * 0.25 * human;
    hitGain_ = loud * levelJitter * s.level;
    const double r3 = rand();
    const double bright = s.bright + (velocity_ - 0.7) * velAmt * 1.2 + r3 * 0.3 * human;
    const double ring = g(kDecay) * 0.001 * s.decay, skin = g(kSkin);
    for (int k = 0; k < kCount; k++) {
      const Mode& m = kModes[k];
      freq_[k] = base * m.ratio * pitchJitter;
      const double centre = m.radial ? 1 : 1 - 0.85 * s.centre;
      amp_[k] += m.weight * centre * js::pow(m.ratio, bright) * hitGain_;
      const double t60 = std::max(0.004, ring * js::pow(m.ratio, -skin * 1.6));
      decay_[k] = js::pow(10, -3 / (t60 * sampleRate_));
    }
    start0_ = std::max(1e-6, amp_[0]);
    bodyAmp_ += g(kGoblet) * s.body * hitGain_ * 1.6; bodyPhase_ = 0;
    crackAmp_ = g(kCrack) * s.crack * hitGain_;
  }

  void setDrawing(const Json* data) { pitchTable_ = bezier::envelopeTable(bezier::drawingOf(data, "pitch", defaultDrawing("djembe", "pitch"))); }

  double rand() {
    seed_ ^= seed_ << 13; seed_ ^= seed_ >> 17; seed_ ^= seed_ << 5;
    return static_cast<double>(seed_) / 4294967296.0 * 2 - 1;
  }

  double sampleRate_;
  double phase_[kCount] = {}, amp_[kCount] = {}, decay_[kCount] = {}, freq_[kCount] = {};
  int note_ = 60;
  double velocity_ = 1;
  bool pending_ = false;
  double age_ = 1e9;
  double start0_ = 1e-9;   // the main mode's level at the hit, which the bend and the chaos measure against
  double bodyPhase_ = 0, bodyAmp_ = 0, crackAmp_ = 0, hp_ = 0, hpx_ = 0, lp_ = 0, hitGain_ = 1;
  double rb1_ = 0, rb2_ = 0;
  bezier::Table pitchTable_{};
  std::uint32_t seed_ = 0x1b873593u;
};

}  // namespace

void registerDjembe(NodeRegistry& registry) {
  NodeType type;
  type.type = "djembe";
  type.outputs = {"out"};
  type.kinds = {{"out", PortKind::Stereo}};
  type.params = {
    {"stroke", 0, 1, 0.5}, {"decay", 30, 2000, 380}, {"skin", 0, 1, 0.4},   {"bend", 0, 1, 0.35},   {"goblet", 0, 1, 0.5},
    {"bodyhz", 40, 200, 82}, {"rattle", 0, 1, 0},  {"chaos", 0, 1, 0.15}, {"crack", 0, 1, 0.5},   {"human", 0, 1, 0.3},
    {"draw", 0, 24, 12},   {"drawms", 20, 4000, 400}, {"tune", -48, 48, 0}, {"vel", 0, 1, 0.6}, {"level", 0, 1, 0.6},
  };
  type.create = [](const NodeContext& context) { return std::make_unique<Djembe>(context); };
  registry.add(std::move(type));
}

}  // namespace wax
