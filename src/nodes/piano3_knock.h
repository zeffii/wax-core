// Piano 3, part 3 of 3: the knock. A blow is two events: the action (hammer, shank, key and frame), dry and over in a moment, and the strings
// opening up behind it. The knock is therefore made apart from the strings: it takes no part in their envelopes, dampers or pedal, does not
// go through the soundboard's bloom, and has a small room of its own. What ties it to the note is a comb tuned to the key's pitch.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace wax::piano3 {

inline constexpr int kKnockBands = 6;

// Noise in five bands, both ears, of level 1: what every knock is cut from.
struct KnockNoise {
  std::array<std::vector<float>, kKnockBands> ear[2];
};

std::shared_ptr<const KnockNoise> knockNoise(double sampleRate);   // made once per sample rate

struct KnockSettings {
  double level = 1;    // times the real one
  double length = 1;   // times the real one
  double damp = 0;     // 0 to 1: how much the middle of its sound (250 Hz to 4.5 kHz) is damped
  double comb = 0;     // 0 to 1: how much it rings at the pitch of its key
  double tune = 0;     // semitones, as the strings
};

// A comb filter tuned to a pitch: what goes in comes round again once per period, a little weaker and darker each time.
// It works on a knock's four signals (dry and to the room, left and right) at once.
class PitchComb {
public:
  static constexpr std::size_t kSignals = 4;
  using Signals = std::array<float, kSignals>;

  explicit PitchComb(double sampleRate);

  void start(double hz, double amount);     // empties it
  void run(Signals& x);
  bool on() const { return back_ > 0; }
  int ringing() const { return ringing_; }  // samples until what is in it has died away

private:
  double sampleRate_;
  std::vector<Signals> line_;
  std::size_t at_ = 0, whole_ = 1;          // the period: whole samples and the rest
  float rest_ = 0, back_ = 0, soften_ = 1, level_ = 1;
  int ringing_ = 0;
  Signals dark_{};
};

struct LowCutSettings {
  double hz = 20;          // where it ends up; at its lowest it is out of the way
  double seconds = 0;      // from open, at the blow, to there
  double curve = 0;        // -1 to 1. 0: evenly; above: it stays open and shuts late; below: it shuts at once and settles slowly
};

// Takes the low end out of one knock, 12 dB per octave. It opens at the blow and closes in from there, so the thump gets through and its tail does not.
class LowCut {
public:
  static constexpr double kOff = 20;

  explicit LowCut(double sampleRate) : sampleRate_(sampleRate) {}

  void start();
  void run(PitchComb::Signals& x, const LowCutSettings& settings);

private:
  static constexpr int kStep = 16;          // samples between two places of the cut

  void moveTo(double hz);

  double sampleRate_;
  int age_ = 0;                             // samples since the blow
  float turn_ = 0, scale_ = 1;
  PitchComb::Signals a_{}, b_{};
};

class Knocks {
public:
  explicit Knocks(double sampleRate);

  void setLowCut(const LowCutSettings& settings) { lowCut_ = settings; }
  void strike(int key, double velocity, const KnockSettings& settings);
  // The other end of the stroke: a key let go. A light sound as it lifts, and a moment later the thud of it coming to rest.
  void letGo(int key, double velocity, double level);
  // Adds the sounding knocks: dry to `left`, `right`, and what of them reaches their room to `roomLeft`, `roomRight`.
  void add(float* left, float* right, float* roomLeft, float* roomRight, int n);
  bool sounding() const;
  void clear();

private:
  struct Knock {
    bool on = false;
    int wait = 0;                                      // samples until it starts
    std::size_t at = 0;                                // where in the noise it reads
    std::array<float, kKnockBands> level{}, fade{}, toRoom{};
    float rise = 0;
    int ringing = 0;                                   // samples its comb goes on after the blow itself
  };
  std::size_t take();                                  // the next one, cleared

  static constexpr std::size_t kMost = 24;             // at once; one more takes the oldest

  double sampleRate_;
  std::shared_ptr<const KnockNoise> noise_;
  std::array<Knock, kMost> knocks_;
  std::vector<PitchComb> combs_;                       // one for each knock
  std::vector<LowCut> cuts_;                           // likewise
  LowCutSettings lowCut_;
  std::size_t nextKnock_ = 0;
  std::uint32_t dice_ = 2463534242u;
};

struct RoomSettings {
  double mix = 0.3;        // how loud the room is beside the dry knock
  double seconds = 0.5;    // until it has fallen 60 dB
  double tone = 0.5;       // 0 dark to 1 bright
  double delay = 0;        // ms before it answers

  bool operator==(const RoomSettings&) const = default;
};

// A small room: eight delay lines that feed each other, losing their highs a little faster than their lows.
class KnockRoom {
public:
  explicit KnockRoom(double sampleRate);

  void set(const RoomSettings& settings);
  // Adds the room's answer to `inLeft`, `inRight` to the outputs. False once it has died away.
  bool add(const float* inLeft, const float* inRight, float* left, float* right, int n);
  void clear();

private:
  static constexpr std::size_t kLines = 8;

  double sampleRate_;
  RoomSettings settings_;
  bool set_ = false;
  std::array<std::vector<float>, kLines> line_;
  std::array<std::size_t, kLines> at_{};
  std::array<float, kLines> gain_{}, dark_{};
  std::vector<float> before_[2];                       // the pre-delay
  std::size_t beforeAt_ = 0, wait_ = 0;
  float soften_ = 1, mix_ = 0;
};

}  // namespace wax::piano3
