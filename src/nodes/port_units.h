// A value in a parameter port's own units (Hz, ms, dB ...) as the 0 to 1 that the port expects, for the nodes that speak in the
// units of the port they feed (range, lfo). Port of webtracker src/audio/nodes/portunits.js.
#pragma once

#include <algorithm>
#include <cmath>

#include "core/js_math.h"
#include "core/node.h"

namespace wax {

// The value at x (0 to 1) of the way from lo to hi: evenly across octaves on a log port (a frequency) when both ends are above zero.
inline double portBetween(const RangeTarget& target, double lo, double hi, double x) {
  return target.log && lo > 0 && hi > 0 ? lo * js::pow(hi / lo, x) : lo + x * (hi - lo);
}

// The 0 to 1 that puts the port at `value`, held to the port's ends.
inline double toPortUnit(const RangeTarget& target, double value) {
  const double v = target.isInt ? jsRound(value) : value;
  const double r = target.log ? (v > 0 ? js::log(v / target.min) / js::log(target.max / target.min) : 0) : (v - target.min) / (target.max - target.min);
  return std::isfinite(r) ? std::min(1.0, std::max(0.0, r)) : 0;
}

}  // namespace wax
