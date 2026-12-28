// What a drum hit sounds like, as a short list of numbers: where its energy lies while it starts, sounds and fades, how noisy it is, how fast it
// dies. drum_kind.cpp names a hit from these. The numbers do not depend on the hit's level or on the sample rate.
// If anything here changes, the naming has to be fitted again: tools/drums/README.md.
#pragma once

#include <vector>

namespace wax::drums {

inline constexpr int kFeatures = 44;

// `mono` holds the hit from its start to its end.
std::vector<float> measureHit(const std::vector<float>& mono, double rate);

}  // namespace wax::drums
