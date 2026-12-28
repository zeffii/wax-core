// Names a drum hit: kick, snare, clap, hat, ride, or perc for everything else and for whatever is not clear.
#pragma once

#include <string>
#include <vector>

namespace wax::drums {

enum class Kind { Kick, Snare, Clap, Hat, Ride, Perc };
inline constexpr int kKinds = 6;

const char* kindFolder(Kind kind);   // the folder its hits go in: "kicks", "snares", "claps", "hats", "rides", "perc"

struct Named {
  Kind kind = Kind::Perc;
  double sureness = 0;   // 0..1
};

// From the measurements of drum_features.h. A hit no kind is sure of is perc.
Named nameHit(const std::vector<float>& features);

// The kind a file's own name gives ("Kick 03.wav", "BD_808.wav"); false when it says nothing. For files that hold one sound.
bool kindFromName(const std::string& fileName, Kind& kind);

}  // namespace wax::drums
