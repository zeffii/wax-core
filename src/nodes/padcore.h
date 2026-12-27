// The spread table behind the pad synth (padsynth) and the spread oscillator (spreadosc): a few harmonics, each smeared into a band of
// frequencies with random phases, made into a table by one inverse FFT and played at a speed (the PADsynth idea). A table is made for each
// octave band and channel, and kept by its settings. Port of webtracker src/audio/nodes/padcore.js, to the last bit.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "core/node.h"

namespace wax {

inline constexpr double kSpreadTiltPower = 0.16609640474436813;   // log2(10) / 20: harmonic h is h ^ (tilt * this) as loud as without the tilt (as the web's DB_PER_OCTAVE)

struct SpreadSettings {
  double bandwidth, spread, tilt, evenodd, stretch;
  int harmonics;
  bool operator==(const SpreadSettings&) const = default;
};

// Which tables: the settings (rounded), the table size and the octave band.
struct SpreadWant {
  double sampleRate = 0;
  int size = 0, band = 0;
  SpreadSettings settings{};
  bool operator==(const SpreadWant&) const = default;
  bool sameSound(const SpreadWant& o) const { return sampleRate == o.sampleRate && size == o.size && settings == o.settings; }   // (another octave is the same sound)
};

struct SpreadTables {
  int size = 0;
  std::vector<float> left, right;
};

int spreadBandOf(double note);
double spreadBandPitch(int band);

// The tables for a band and settings (made the first time, then kept; shared by every node and thread).
std::shared_ptr<const SpreadTables> spreadTables(double sampleRate, int quality, int band, const SpreadSettings& settings);

// Reads a pair of tables at a speed: each channel has its own place in its table and its own slow wobble of the speed (`motion`, in cents).
class SpreadPlayer {
public:
  explicit SpreadPlayer(double sampleRate, std::uint32_t seed = 0x1234abcdu) : sampleRate_(sampleRate), rng_(seed) {}
  void restart();   // a new note starts the tables at a random place and the wobble at a random phase
  // `speed`: table steps per sample (the note's frequency over the table's pitch). Fills outL / outR for n samples.
  void render(const SpreadTables& tables, int n, double speed, double motion, double width, float* outL, float* outR);

private:
  double sampleRate_;
  std::uint32_t rng_;
  double posL_ = 0, posR_ = 0, lfoL_ = 0, lfoR_ = 0;
  bool fresh_ = false;
};

class SpreadBuild;

// The oscillator of one voice: it plays the tables of its note and settings. Settings that have changed are taken up by the next note: its
// tables are made in pieces while the old ones go on playing, and then faded in. That takes a set time whether or not the tables were
// already there, so a song always renders the same.
class SpreadVoice {
public:
  explicit SpreadVoice(const NodeContext& context);
  // A note begins. `silent`: the voice was not sounding, so it starts afresh; otherwise only its pitch moves (unless the settings have changed).
  void start(double note, int quality, const SpreadSettings& settings, bool silent);
  // `freq`: the pitch, in Hz.
  void render(int n, double freq, double motion, double width, float* outL, float* outR);

private:
  struct Side {
    Side(double sampleRate, std::uint32_t seed) : player(sampleRate, seed) {}
    SpreadPlayer player;
    std::shared_ptr<const SpreadTables> tables;
    SpreadWant want;
  };
  struct Coming {   // what the voice will play next; `left` and `time` in samples
    SpreadWant want;
    std::shared_ptr<const SpreadTables> tables;
    std::shared_ptr<SpreadBuild> build;
    double left = 0, time = 0;
  };
  void ask(const SpreadWant& want, double ms);
  void bringNew(int n);

  double sampleRate_;
  std::shared_ptr<void> shared_;     // the tables the node's voices are making
  Side playing_, fading_;            // fading_: the one before, while it fades out
  double fadeAt_ = 1;                // how far the fade is, 0 to 1
  std::optional<Coming> coming_;
  std::vector<float> oldL_, oldR_;
};

}  // namespace wax
