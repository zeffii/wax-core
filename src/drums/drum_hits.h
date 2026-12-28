// The separate hits of a drum loop: where each starts and ends, cut out with a short fade.
#pragma once

#include <vector>

#include "io/wav.h"

namespace wax::drums {

struct Hit {
  int from = 0, to = 0;       // frames of the loop
  double level = 0;           // its peak
  bool cutShort = false;      // another hit begins before it has faded
  StereoAudio audio;
};

// In order of time. Hits much quieter than the loop, or too short to be of use, are left out. A file with one sound gives one hit.
std::vector<Hit> cutHits(const StereoAudio& loop);

std::vector<float> toMono(const StereoAudio& audio);

}  // namespace wax::drums
