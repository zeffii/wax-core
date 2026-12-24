// Piano 3: a whole grand piano in one node. Every key has its own strings and hammer (piano3_strings.h), all of them share one simulated
// soundboard (piano3_board.h), and the knock of the action runs beside them on a path of its own, with its own room (piano3_knock.h).
// It plays all the instrument's notes itself, so it needs no voices node. How it was made and tuned: docs/piano3.md.
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "nodes/all_nodes.h"
#include "nodes/piano3_board.h"
#include "nodes/piano3_knock.h"
#include "nodes/piano3_strings.h"

namespace wax {
namespace {

using namespace piano3;

enum Param {
  kLevel = 0, kVel, kHard, kDecay, kBright, kDetuneAmount, kTune, kRelease, kPedal, kSoftPedal,
  kClip, kSparkle, kBloom, kSympathy, kAir, kWidth,
  kKnock, kKnockLen, kKnockDamp, kKnockLowCut, kKnockCutIn, kKnockCutCurve, kKnockComb, kKnockRoom, kKnockTime, kKnockTone, kKnockDelay, kKeyUp, kQuality
};

constexpr int kFirstUndamped = 89;    // the top keys have no dampers
constexpr int kMostSamples = 128;     // worked on at a time

double fromDb(double db) { return db <= -59.9 ? 0 : std::pow(10.0, db / 20); }

// The bass gives way when it is hit hard: the string's peaks are rounded off before they reach the board, and a little brightness is put back
// after. Slightly lopsided, as a string pressing on a bridge is. The curve is averaged between samples, so it does not fold back down.
class BassClip {
public:
  float next(float in, double peak) {
    const double x = in / peak, area = areaTo(x), step = x - last_;
    const double y = std::abs(step) > 1e-4 ? (area - lastArea_) / step : curve(0.5 * (x + last_));
    last_ = x;
    lastArea_ = area;
    return static_cast<float>(y * peak);
  }

private:
  static constexpr double kLean = 0.18, kAtLean = 0.17808087;   // tanh(kLean)
  static constexpr double kScale = 1 / (1 - kAtLean * kAtLean);
  static double curve(double x) { return (std::tanh(x + kLean) - kAtLean) * kScale; }
  static double areaTo(double x) { const double a = std::abs(x + kLean); return (a + std::log1p(std::exp(-2 * a)) - 0.69314718 - kAtLean * x) * kScale; }
  double last_ = 0, lastArea_ = areaTo(0);
};

struct Key {
  Key(int number, double sampleRate, std::vector<KeyStrings::Oscillator>& scratch) : strings(number, sampleRate, scratch) {}

  KeyStrings strings;
  BassClip clip;
  bool held = false;
  double velocity = 0;                    // of the blow
  double age = 0;                         // seconds since the blow
  double letGo = 0;                       // seconds since the key came up
  std::array<double, 3> high{};           // the sparkle's highpass
  std::array<float, 3> into{};            // how much goes to its two zones of the bridge and to its wide input
  std::array<int, 3> zone{};
  double clipAmount = 0;                  // 1 in the bass, 0 from A3 up
  double opens = 0.02;                    // seconds the resonance takes to open behind the knock when `bloom` is up
};

class Piano3 final : public Node {
public:
  explicit Piano3(const NodeContext& context)
      : sampleRate_(context.sampleRate), responses_(pianoResponses(context.sampleRate)), board_(responses_->board), air_(responses_->air), knocks_(context.sampleRate), keyUps_(context.sampleRate), room_(context.sampleRate) {
    keys_.reserve(kKeys);
    for (int i = 0; i < kKeys; i++) {
      keys_.emplace_back(kLowestKey + i, sampleRate_, scratch_);
      place(keys_.back(), kLowestKey + i);
    }
    for (auto& b : bridge_) b.assign(kMostSamples, 0.0f);
  }

  bool busy() const override { return idle_ < kTail; }

  void note(const NoteEvent& event) override {
    const int at = event.note - kLowestKey;
    if (event.type == NoteType::AllOff) { for (Key& key : keys_) { key.letGo = key.held ? 0 : key.letGo; key.held = false; } return; }
    if (event.type == NoteType::Cut) { silence(); return; }
    if (at < 0 || at >= kKeys) return;
    if (waiting_ < blows_.size()) blows_[waiting_++] = {at, event.type == NoteType::On, event.vel};   // (in the order they came)
  }

  void process(const float* const*, float* const* outputs, int n, const float* params, const int* slots) override {
    const auto value = [&](int param) { return static_cast<double>(params[slots[param]]); };
    const StringSettings strings{value(kTune), value(kDetuneAmount), value(kDecay), value(kBright) * 2 - 1, value(kHard) * 2 - 1, value(kSoftPedal) >= 0.5, value(kQuality) >= 0.5};
    knocks_.setLowCut({value(kKnockLowCut), value(kKnockCutIn) * 0.001, value(kKnockCutCurve)});
    room_.set({value(kKnockRoom), value(kKnockTime), value(kKnockTone), value(kKnockDelay)});
    for (std::size_t i = 0; i < waiting_; i++) {
      const Blow& blow = blows_[i];
      if (blow.down) strike(blow.key, 1 - (1 - blow.velocity) * value(kVel), strings, {fromDb(value(kKnock)), value(kKnockLen), value(kKnockDamp), value(kKnockComb), value(kTune)});
      else letGo(blow.key, fromDb(value(kKeyUp)));
    }
    if (waiting_ > 0) idle_ = 0;
    waiting_ = 0;
    prepareAhead(strings);
    if (idle_ >= kTail) {
      std::fill(outputs[0], outputs[0] + n, 0.0f);
      std::fill(outputs[1], outputs[1] + n, 0.0f);
      return;
    }
    const double lift = std::clamp((value(kPedal) - 0.25) * 2, 0.0, 1.0);   // between a quarter and three quarters the dampers only brush the strings
    const double damping = -6.9 * (1 - lift) / (value(kRelease) * 0.001 * sampleRate_);   // (its logarithm, per sample)
    const float level = static_cast<float>(value(kLevel) * 2), width = static_cast<float>(value(kWidth)), air = static_cast<float>(value(kAir));
    for (int from = 0; from < n; from += kMostSamples) {
      const int count = std::min(kMostSamples, n - from);
      bool sounding = runKeys(count, damping, value(kClip), value(kSparkle), value(kBloom));
      if (value(kSympathy) > 0) sounding |= runOpenStrings(count, damping, lift, value(kSympathy), sounding);
      float *left = outputs[0] + from, *right = outputs[1] + from;
      runBoard(left, right, count, air, width);
      const bool knocking = runKnocks(left, right, count);
      for (int i = 0; i < count; i++) { left[i] *= level; right[i] *= level; }
      idle_ = sounding || knocking ? 0 : idle_ + count / sampleRate_;
    }
  }

private:
  struct Blow { int key; bool down; double velocity; };
  static constexpr double kTail = 2;   // seconds after the last string: longer than the board and its air ring

  // Where a key's strings stand on the bridges: between two of the simulated places, never across from the bass bridge to the treble's.
  static void place(Key& key, int number) {
    const bool bass = number < 41;
    int low = bass ? 0 : 3;
    while (low + 1 < (bass ? 3 : kZones) && kZoneKeys[low + 1] <= number) low++;
    const int high = std::min(low + 1, (bass ? 3 : kZones) - 1);
    const double a = high == low ? 0 : static_cast<double>(number - kZoneKeys[low]) / (kZoneKeys[high] - kZoneKeys[low]);
    key.zone = {low, high, kWideAt + (number < 41 ? 0 : number < 60 ? 1 : 2)};
    key.into = {static_cast<float>(1 - a), static_cast<float>(a), 1};
    key.clipAmount = std::clamp((57 - number) / 14.0, 0.0, 1.0);
    key.opens = 0.030 + std::clamp((number - 36) / 36.0, 0.0, 1.0) * (0.016 - 0.030);
  }

  void strike(int at, double velocity, const StringSettings& strings, const KnockSettings& knock) {
    Key& key = keys_[static_cast<std::size_t>(at)];
    key.strings.strike(velocity, strings);
    key.held = true;
    key.age = 0;
    key.velocity = velocity;
    knocks_.strike(kLowestKey + at, velocity, knock);
  }

  void letGo(int at, double level) {
    Key& key = keys_[static_cast<std::size_t>(at)];
    if (!key.held) return;
    key.held = false;
    key.letGo = 0;
    keyUps_.letGo(kLowestKey + at, key.velocity, level);
  }

  // What the damper of a key leaves each sample. It takes a moment to settle on the strings.
  static float damperOf(const Key& key, int at, double damping) {
    if (key.held || kLowestKey + at >= kFirstUndamped) return 1;
    const double settled = 1 - std::exp(-std::pow(key.letGo / 0.03, 2));
    return static_cast<float>(std::exp(damping * settled));
  }

  // Working a key out takes a moment, so after a change of settings the silent keys are done one per block, before they are needed.
  void prepareAhead(const StringSettings& settings) {
    for (int i = 0; i < kKeys; i++) {
      Key& key = keys_[static_cast<std::size_t>((ahead_ + i) % kKeys)];
      if (key.strings.sounding() || key.strings.ready(settings)) continue;
      key.strings.prepare(settings);
      ahead_ = (ahead_ + i + 1) % kKeys;
      return;
    }
  }

  void silence() {
    for (Key& key : keys_) { key.strings.silence(); key.held = false; }
    board_.clear();
    air_.clear();
    knocks_.clear();
    keyUps_.clear();
    room_.clear();
    waiting_ = 0;
    idle_ = kTail;
  }

  // Runs every sounding key and lays its force on the bridge. True while any sounds.
  bool runKeys(int n, double damping, double clip, double sparkle, double bloom) {
    for (std::vector<float>& place : bridge_) std::fill(place.begin(), place.begin() + n, 0.0f);
    together_.fill(0);
    bool sounding = false;
    for (int i = 0; i < kKeys; i++) {
      Key& key = keys_[static_cast<std::size_t>(i)];
      if (!key.held) key.letGo += n / sampleRate_;
      if (!key.strings.sounding()) continue;
      sounding = true;
      std::array<float, kMostSamples>& force = force_[static_cast<std::size_t>(i)];
      key.strings.run(force.data(), n, damperOf(key, i, damping));
      const double amount = key.clipAmount * clip;
      if (amount > 0.01) roundOff(key, force.data(), n, kClipPeak[i] / amount, sparkle * key.clipAmount);
      if (bloom > 0 && key.age < 0.15) for (int s = 0; s < n; s++) { const double t = (key.age + s / sampleRate_) / key.opens; force[static_cast<std::size_t>(s)] *= static_cast<float>(1 - bloom * std::exp(-t * t)); }
      float wide = static_cast<float>(std::exp(-key.age / 0.15));
      const float narrows = static_cast<float>(std::exp(-1 / (0.15 * sampleRate_)));
      float *first = bridge_[static_cast<std::size_t>(key.zone[0])].data(), *second = bridge_[static_cast<std::size_t>(key.zone[1])].data(), *open = bridge_[static_cast<std::size_t>(key.zone[2])].data();
      for (int s = 0; s < n; s++) {
        const float f = force[static_cast<std::size_t>(s)];
        together_[static_cast<std::size_t>(s)] += f;
        first[s] += f * key.into[0];
        second[s] += f * key.into[1];
        open[s] += f * wide;
        wide *= narrows;
      }
      key.age += n / sampleRate_;
    }
    return sounding;
  }

  // The strings no damper holds ring along with what the other keys do to the bridge. True while any does.
  bool runOpenStrings(int n, double damping, double lift, double amount, bool moved) {
    bool ringing = false;
    for (int i = 0; i < kKeys; i++) {
      Key& key = keys_[static_cast<std::size_t>(i)];
      const double open = key.held || kLowestKey + i >= kFirstUndamped ? 1 : lift;
      if (!key.strings.ringing() && (!moved || open <= 0)) continue;
      const bool struck = key.strings.sounding();
      const std::array<float, kMostSamples>& own = force_[static_cast<std::size_t>(i)];
      const float take = static_cast<float>(open * amount);
      std::array<float, kMostSamples> others, force{};
      for (std::size_t s = 0; s < static_cast<std::size_t>(n); s++) others[s] = (together_[s] - (struck ? own[s] : 0)) * take;
      key.strings.ringAlong(others.data(), force.data(), n, damperOf(key, i, damping));
      ringing |= key.strings.ringing();
      for (std::size_t zone = 0; zone < 2; zone++) {
        float* at = bridge_[static_cast<std::size_t>(key.zone[zone])].data();
        for (int s = 0; s < n; s++) at[s] += force[static_cast<std::size_t>(s)] * key.into[zone];
      }
    }
    return ringing;
  }

  void roundOff(Key& key, float* force, int n, double peak, double sparkle) {
    const double k = 1 - std::exp(-kTwoPi * 5200 / sampleRate_);
    for (int s = 0; s < n; s++) {
      const float y = key.clip.next(force[s], peak);
      double high = y;
      for (double& low : key.high) { low += k * (high - low); high -= low; }
      force[s] = y + static_cast<float>(high * sparkle * (0.6 + 2.2 * std::exp(-(key.age + s / sampleRate_) / 0.12)));
    }
  }

  // Through the board to both ears, and the air round it.
  void runBoard(float* left, float* right, int n, float air, float width) {
    std::array<float, kBoardInputs> in;
    for (int s = 0; s < n; s++) {
      for (std::size_t z = 0; z < static_cast<std::size_t>(kBoardInputs); z++) in[z] = bridge_[z][static_cast<std::size_t>(s)];
      float l = 0, r = 0, airLeft = 0, airRight = 0;
      board_.next(in.data(), l, r);
      const float heard = (l + r) * air;
      air_.next(&heard, airLeft, airRight);
      l += airLeft;
      r += airRight;
      const float mid = (l + r) * 0.5f, side = (l - r) * 0.5f * width;
      left[s] = mid + side;
      right[s] = mid - side;
    }
  }

  bool runKnocks(float* left, float* right, int n) {
    std::array<float, kMostSamples> dryLeft{}, dryRight{}, toRoomLeft{}, toRoomRight{};
    const bool knocking = knocks_.sounding();
    const bool lifting = keyUps_.sounding();
    if (lifting) keyUps_.add(dryLeft.data(), dryRight.data(), toRoomLeft.data(), toRoomRight.data(), n);
    if (knocking) knocks_.add(dryLeft.data(), dryRight.data(), toRoomLeft.data(), toRoomRight.data(), n);
    if (knocking || lifting) roomAwake_ = true;
    if (!roomAwake_) return false;
    for (int s = 0; s < n; s++) { left[s] += dryLeft[static_cast<std::size_t>(s)]; right[s] += dryRight[static_cast<std::size_t>(s)]; }
    roomQuiet_ = room_.add(toRoomLeft.data(), toRoomRight.data(), left, right, n) ? 0 : roomQuiet_ + n / sampleRate_;
    if (roomQuiet_ > 0.3) roomAwake_ = false;
    return roomAwake_;
  }

  double sampleRate_;
  std::shared_ptr<const PianoResponses> responses_;
  ConvolutionBank board_, air_;
  std::vector<KeyStrings::Oscillator> scratch_;
  std::vector<Key> keys_;
  Knocks knocks_, keyUps_;                          // keys going down, and coming up
  KnockRoom room_;
  std::array<std::vector<float>, kBoardInputs> bridge_;   // the force on each place of the bridge, this stretch
  std::array<std::array<float, kMostSamples>, kKeys> force_{};   // each sounding key's, this stretch
  std::array<float, kMostSamples> together_{};      // and all of them
  std::array<Blow, 128> blows_;                     // keys that went down or up since the last block
  std::size_t waiting_ = 0;
  int ahead_ = 0;
  double idle_ = kTail, roomQuiet_ = 0;
  bool roomAwake_ = false;
};

}  // namespace

void registerPiano3(NodeRegistry& registry) {
  NodeType type;
  type.type = "piano3";
  type.outputs = {"out"};
  type.kinds = {{"out", PortKind::Stereo}};
  type.shared = true;   // one piano for the instrument, never copied for each voice
  type.params = {
    {"level", 0, 1, 0.5}, {"vel", 0, 1, 1}, {"hard", 0, 1, 0.5}, {"decay", 0.2, 4, 1}, {"bright", 0, 1, 0.5}, {"detune", 0, 6, 1}, {"tune", -24, 24, 0},
    {"release", 30, 4000, 620}, {"pedal", 0, 1, 0}, {"soft", 0, 1, 0, true},
    {"clip", 0, 4, 1}, {"sparkle", 0, 3, 0.5}, {"bloom", 0, 1, 0.3}, {"sympathy", 0, 4, 1}, {"air", 0, 3, 1}, {"width", 0, 1.5, 1},
    {"knock", -60, 18, 3}, {"knocklen", 0.25, 6, 1}, {"knockdamp", 0, 1, 0.5}, {"knocklowcut", 20, 2000, 200}, {"knockcutin", 0, 500, 40}, {"knockcutcurve", -1, 1, 0.5}, {"knockcomb", 0, 1, 0.5}, {"knockroom", 0, 2, 0.3}, {"knocktime", 0.05, 6, 0.5}, {"knocktone", 0, 1, 0.5}, {"knockdelay", 0, 200, 0}, {"keyup", -60, 24, 0},
    {"quality", 0, 1, 0, true},   // 0 standard, 1 eco (no sideways swing, nothing above 9 kHz)
  };
  type.create = [](const NodeContext& context) { return std::make_unique<Piano3>(context); };
  registry.add(std::move(type));
}

}  // namespace wax
