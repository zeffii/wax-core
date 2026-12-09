// The shape of an interpolation (Ctrl+I in the pattern editor), as the web's src/seq/curve.js: a curve from 0 (the first value) to 1 (the
// last), kept as a table of kCurveN + 1 samples, so a preset, a bend, a hand drawing and a bezier are all the same thing to the code
// that writes the cells. A wave can be laid on top (cycles across, depth as a part of the range).
#pragma once

#include <array>
#include <string>
#include <vector>

namespace wax::seq {

constexpr int kCurveN = 64;
using CurveTable = std::array<double, kCurveN + 1>;

// The preset shapes, in the order the popup shows them.
const std::vector<std::string>& curveShapes();

// A bezier anchor: hl and hr are the handle offsets from the anchor (x, y in 0..1).
struct BezierPoint {
  double x = 0, y = 0;
  double hlx = 0, hly = 0, hrx = 0, hry = 0;
  bool smooth = true;
};

struct InterpCurve {
  std::string shape = "linear";
  double bend = 0;                    // -1..1: below zero the curve sags, above it bulges
  CurveTable table{};
  bool custom = false;                // drawn by hand
  std::vector<BezierPoint> bezier;    // empty: not in bezier mode
  double cycles = 0, depth = 0;       // the wave laid on top
  bool empties = false;               // write the empty cells between the ends too
};

CurveTable shapeTable(const std::string& shape = "linear", double bend = 0);
double sampleTable(const CurveTable& table, double x);
InterpCurve newCurve();
// The curve's value at x (0..1): the table plus the wave.
double curveAt(const InterpCurve& curve, double x);
// Drawing by hand: sets the samples between two pointer positions (x, y in 0..1). The ends stay 0 and 1.
void paintTable(CurveTable& table, double x0, double y0, double x1, double y1);

// Bezier mode: anchors in time order, handles never past a neighbour (so the curve is a function of time), values inside 0..1.
std::vector<BezierPoint> bezierFrom(const std::string& shape);
void bezierFix(std::vector<BezierPoint>& points);
double bezierValue(const std::vector<BezierPoint>& points, double x);
CurveTable bezierTable(const std::vector<BezierPoint>& points);

}  // namespace wax::seq
