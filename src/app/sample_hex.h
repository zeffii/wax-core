// A place in a sample as the pattern writes it: the Off column's 0000..FFFF through the sample, or the absolute frame (for a long
// sample, "hh:hhhh": the 65536-frame blocks passed, which Cmd FF sets, then the Off column's four digits).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace wax::app {

inline std::string hex4(int value) {
  char text[16];
  std::snprintf(text, sizeof text, "%04X", value & 0xffff);
  return text;
}

// The Off cell for `frame` of a sample `frames` long: 0000..FFFF through the sample.
inline std::string sliceHex(int frame, int frames) {
  return hex4(static_cast<int>(std::lround(static_cast<double>(frame) / std::max(1, frames - 1) * 65535)));
}

// The absolute place: four digits while the sample fits in them, else "hh:hhhh".
inline std::string frameHex(int frame, int frames) {
  char text[24];
  if (frames > 65536) std::snprintf(text, sizeof text, "%02X:%04X", frame / 65536, frame % 65536);
  else std::snprintf(text, sizeof text, "%04X", frame);
  return text;
}

}  // namespace wax::app
