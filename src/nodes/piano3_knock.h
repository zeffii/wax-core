// Piano 3, part 3 of 3: the knock. A blow is two events: the action (hammer, shank, key and frame), dry and over in a moment, and the strings
// opening up behind it. The knock is therefore made apart from the strings: it takes no part in their envelopes, dampers or pedal, does not
// go through the soundboard's bloom, and has a small room of its own.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace wax::piano3 {

inline constexpr int kKnockBands = 5;

// Noise in five bands, both ears, of level 1: what every knock is cut from.
struct KnockNoise {
  std::array<std::vector<float>, kKnockBands> ear[2];
};

std::shared_ptr<const KnockNoise> knockNoise(double sampleRate);   // made once per sample rate

struct KnockSettings {
  double level = 1;    // times the real one
  double length = 1;   // times the real one
  double damp = 0;     // 0 to 1: how much the middle of its sound (250 Hz to 4.5 kHz) is damped
};

class Knocks {
public:
  explicit Knocks(double sampleRate);

  void strike(int key, double velocity, const KnockSettings& settings);
  // Adds the sounding knocks: dry to `left`, `right`, and what of them reaches their room to `roomLeft`, `roomRight`.
  void add(float* left, float* right, float* roomLeft, float* roomRight, int n);
  bool sounding() const;
  void clear();

private:
  struct Knock {
    bool on = false;
    std::size_t at = 0;                                // where in the noise it reads
    std::array<float, kKnockBands> level{}, fade{}, toRoom{};
    float rise = 0;
  };
  static constexpr std::size_t kMost = 24;             // at once; one more takes the oldest

  double sampleRate_;
  std::shared_ptr<const KnockNoise> noise_;
  std::array<Knock, kMost> knocks_;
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
