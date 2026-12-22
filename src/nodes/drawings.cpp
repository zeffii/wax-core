#include "nodes/drawings.h"

#include <map>

namespace wax {

const std::vector<DrawingInfo>& drawingsOf(const std::string& nodeType) {
  static const std::map<std::string, std::vector<DrawingInfo>> table = {
      {"env2", {{"main", "envelope", "time", true}}},
      {"drumsynth2", {{"pitch", "pitch", "", false}, {"amp", "volume", "", false}, {"noise", "noise", "", false}}},
      {"hat2", {{"closed", "closed hat", "", false}, {"open", "open hat", "", false}}},
      {"compass", {{"amp", "volume", "atime", true}, {"filter", "filter", "", false}}},
      {"khufu", {{"amp", "volume", "atime", true}}},
      {"orrery", {{"amp", "volume", "atime", true}, {"mod", "envelope", "modtime", true}}},
      {"pulsar", {{"sweep", "sweep", "sweepms", false}}},
      {"piano2", {{"curve", "curve", "", false, true}, {"fade", "fade", "shapems", false, false}}},
      {"djembe", {{"pitch", "pitch", "drawms", false, false}}},
      {"twin", {{"a", "envelope 1", "time1", true}, {"b", "envelope 2", "time2", true}}},
  };
  static const std::vector<DrawingInfo> none;
  const auto found = table.find(nodeType);
  return found == table.end() ? none : found->second;
}

bezier::Spline defaultDrawing(const std::string& nodeType, const std::string& name) {
  using bezier::makeAnchor;
  if (nodeType == "drumsynth2") {
    static const double pitchR[] = {0.015, -0.7}, pitchL[] = {-0.6, 0};
    static const double ampR[] = {0.06, 0}, ampL[] = {-0.55, 0};
    static const double noiseR[] = {0.02, -0.55}, noiseL[] = {-0.4, 0};
    if (name == "pitch") return {makeAnchor(0, 1, nullptr, pitchR), makeAnchor(1, 0, pitchL, nullptr)};
    if (name == "amp") return {makeAnchor(0, 1, nullptr, ampR), makeAnchor(1, 0, ampL, nullptr)};
    if (name == "noise") return {makeAnchor(0, 1, nullptr, noiseR), makeAnchor(1, 0, noiseL, nullptr)};
  } else if (nodeType == "hat2") {
    static const double closedR[] = {0.02, -0.3}, closedL[] = {-0.45, 0};
    static const double openR[] = {0.04, -0.15}, openL[] = {-0.5, 0};
    if (name == "closed") return {makeAnchor(0, 1, nullptr, closedR), makeAnchor(1, 0, closedL, nullptr)};
    if (name == "open") return {makeAnchor(0, 1, nullptr, openR), makeAnchor(1, 0, openL, nullptr)};
  } else if (nodeType == "khufu" && name == "amp") {   // a slow rise, held, and a long fall when the note ends
    const double r0[2] = {0.08, 0.5}, l1[2] = {-0.1, 0}, r1[2] = {0.1, 0}, l2[2] = {-0.5, 0};
    bezier::Spline s = {makeAnchor(0, 0, nullptr, r0), makeAnchor(0.25, 1, l1, r1), makeAnchor(1, 0, l2, nullptr)};
    s[1].sustain = true;
    return s;
  } else if (nodeType == "orrery" && name == "amp") {   // a quick rise, held, and a fall when the note ends
    const double zero[2] = {0, 0}, r1[2] = {0.1, 0}, l2[2] = {-0.5, 0};
    bezier::Spline s = {makeAnchor(0, 0, nullptr, zero), makeAnchor(0.01, 1, zero, r1), makeAnchor(1, 0, l2, nullptr)};
    s[1].sustain = true;
    return s;
  } else if (nodeType == "orrery" && name == "mod") {   // up at once and down in a curve, for the matrix to send where it likes
    const double zero[2] = {0, 0}, r1[2] = {0.05, -0.6}, l2[2] = {-0.5, 0};
    return {makeAnchor(0, 0, nullptr, zero), makeAnchor(0.004, 1, zero, r1), makeAnchor(1, 0, l2, nullptr)};
  } else if (nodeType == "piano2") {
    if (name == "curve") {   // a gentle bend towards a ceiling
      const double r0[2] = {0.28, 0.28}, l1[2] = {-0.4, 0};
      return {makeAnchor(0, 0, nullptr, r0), makeAnchor(1, 0.76, l1, nullptr)};
    }
    const double zero[2] = {0, 0};   // fade: full from the first sample
    return {makeAnchor(0, 1, nullptr, zero), makeAnchor(1, 1, zero, nullptr)};
  } else if (nodeType == "djembe") {   // flat in the middle: no change to the pitch
    const double zero[2] = {0, 0};
    return {makeAnchor(0, 0.5, nullptr, zero), makeAnchor(1, 0.5, zero, nullptr)};
  } else if (nodeType == "compass") {
    if (name == "amp") {
      const double r0[2] = {0, 0}, l1[2] = {0, 0}, r1[2] = {0.1, 0}, l2[2] = {-0.5, 0};
      bezier::Spline s = {makeAnchor(0, 0, nullptr, r0), makeAnchor(0.02, 1, l1, r1), makeAnchor(1, 0, l2, nullptr)};
      s[1].sustain = true;
      return s;
    }
    if (name == "filter") {
      const double r0[2] = {0.05, -0.5}, l1[2] = {-0.55, 0};
      return {makeAnchor(0, 1, nullptr, r0), makeAnchor(1, 0, l1, nullptr)};
    }
  }
  return bezier::shapeOf(bezier::Shape::Fall);
}

namespace {

// The starting shapes of the djembe's pitch drawing, as webtracker's djembe.js PITCH_PRESETS
std::vector<DrawingPreset> djembePresets() {
  using bezier::makeAnchor;
  const double dropR[2] = {0.08, -0.25}, dropL[2] = {-0.5, 0};
  const double riseR[2] = {0.4, 0}, riseL[2] = {-0.3, 0};
  const double w0[2] = {0.08, 0.15}, wl[2] = {-0.06, 0}, wr[2] = {0.06, 0}, wEnd[2] = {-0.08, 0};
  return {{"flat", defaultDrawing("djembe", "pitch")},
          {"drop", {makeAnchor(0, 0.8, nullptr, dropR), makeAnchor(1, 0.5, dropL, nullptr)}},
          {"rise", {makeAnchor(0, 0.5, nullptr, riseR), makeAnchor(1, 0.62, riseL, nullptr)}},
          {"wobble", {makeAnchor(0, 0.5, nullptr, w0), makeAnchor(0.25, 0.6, wl, wr), makeAnchor(0.5, 0.42, wl, wr),
                      makeAnchor(0.75, 0.55, wl, wr), makeAnchor(1, 0.5, wEnd, nullptr)}}};
}

}  // namespace

std::vector<DrawingPreset> presetsOf(const std::string& nodeType, const std::string& name) {
  using bezier::makeAnchor;
  const double zero[2] = {0, 0};
  if (nodeType == "djembe") return djembePresets();
  if (nodeType != "piano2") return {};
  if (name == "curve") {
    const double lineR[2] = {0.3, 0.3}, lineL[2] = {-0.3, -0.3};
    const double h1[2] = {0.03, 0.2}, hl[2] = {-0.02, -0.04}, hr[2] = {0.2, 0}, he[2] = {-0.2, 0};
    return {{"line", {makeAnchor(0, 0, nullptr, lineR), makeAnchor(1, 1, lineL, nullptr)}},
            {"soft", defaultDrawing("piano2", "curve")},
            {"hard", {makeAnchor(0, 0, nullptr, zero), makeAnchor(0.45, 0.45, zero, h1), makeAnchor(0.62, 0.72, hl, hr), makeAnchor(1, 0.72, he, nullptr)}}};
  }
  const double riseR[2] = {0.3, 0}, riseL[2] = {-0.3, 0};
  return {{"full", defaultDrawing("piano2", "fade")},
          {"rise", {makeAnchor(0, 0, nullptr, riseR), makeAnchor(1, 1, riseL, nullptr)}},
          {"fall", bezier::shapeOf(bezier::Shape::Fall)}};
}

}  // namespace wax
