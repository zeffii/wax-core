// Lane curves: a drawn line over time that moves one parameter of a lane's machine (its volume, a filter cutoff, any
// parameter column). It is not pattern data: it belongs to the lane and runs across patterns.
//
// curve = { target: "node.param", on, pts: [{ t, v, pin }], kinds: ["c" | "l" | "g", ...], rest }
//   t: tick (may fall between rows), v: 0..1 along the parameter's own scale. kinds[i] is the segment from pts[i] to
//   pts[i + 1]: 'c' a bezier with vertical handles, 'l' a straight line, 'g' a gap (the curve is not there).
//   rest: where the parameter goes back to when a section ends; absent, it stays where the curve left it.
// Port of the playing side of webtracker src/seq/automation.js.
#pragma once

#include <string>
#include <vector>

#include "core/node.h"   // Json
#include "core/params.h"
#include "seq/columns.h"

namespace wax {

inline constexpr int kAutoRes = 8;   // baked samples per tick

struct AutoCurve {
  int slot = -1;
  double min = 0, max = 1;
  bool log = false;
  double taper = 1;
  bool amp = false;                  // the machine's Volume (its channel stage)
  bool hasRest = false;
  double rest = 0;
  double own = 0;                    // the parameter's own value: where it goes when no curve moves it any more
  std::vector<float> table;          // the value (0..1) at kAutoRes samples a tick; NaN where there is none
};

// A parameter a lane's curve can move: the lane's parameter columns, and the machine's Volume (its channel stage, "out.gain").
struct CurveTarget {
  std::string id;      // "node.param"
  std::string label;
  int slot = -1;
  double min = 0, max = 1;
  bool log = false;
  double taper = 1;
  bool amp = false;
  double dflt = 0;     // the parameter's own value: a new curve rests there outside its anchors
};
std::vector<CurveTarget> curveTargets(const std::vector<Column>& columns, const std::string& instrument, const ParamRegistry& registry);

// The value on the parameter's own scale for a position x (0..1) along it, and back.
double curveScaled(const CurveTarget& target, double x);
double curveNormalise(const CurveTarget& target, double value);

// The curve with another destination: its line stays as drawn (0..1, now along the new parameter's own scale), and outside its anchors it rests
// at the new parameter's own value. `curve` is one entry of the lane's `curves` list as written.
Json retargetCurve(const Json& curve, const CurveTarget& target);

// Every working curve of a lane. `curves` is the lane's `curves` list as written.
std::vector<AutoCurve> buildAutomation(const Json& curves, const std::vector<Column>& columns, const std::string& instrument,
                                       const ParamRegistry& registry, int songLength);

// The value (0..1) of one segment from (aT, aV) to (bT, bV) at tick t: a bezier with vertical handles ('c'), a straight line ('l') or nothing ('g': NaN).
double curveSegmentValue(double aT, double aV, double bT, double bV, char kind, double t);

// A curve as it is drawn: its value (0..1) at `count` evenly spaced ticks from `from` to `to`, NaN where the curve is not (before its first
// anchor, in a gap, after its last, or when it is switched off). `curve` is one entry of the lane's `curves` list as written.
std::vector<double> sampleCurve(const Json& curve, double from, double to, int count);

}  // namespace wax
