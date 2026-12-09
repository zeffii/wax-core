#include "seq/interp_curve.h"

#include <algorithm>
#include <cmath>

namespace wax::seq {

namespace {

double baseShape(const std::string& shape, double x) {
  if (shape == "ease in") return x * x;
  if (shape == "ease out") return 1 - (1 - x) * (1 - x);
  if (shape == "s-curve") return x * x * (3 - 2 * x);
  if (shape == "exponential") return (std::pow(2.0, 4 * x) - 1) / 15;
  if (shape == "steps") return std::min(3.0, std::floor(x * 4)) / 3;
  return x;
}

BezierPoint anchor(double x, double y, double leftReach, double rightReach, double leftRise = 0, double rightRise = 0) {
  BezierPoint p;
  p.x = x; p.y = y;
  p.hlx = -leftReach; p.hly = leftRise;
  p.hrx = rightReach; p.hry = rightRise;
  return p;
}

constexpr double kMinGap = 0.004, kPi = 3.14159265358979323846;

}  // namespace

const std::vector<std::string>& curveShapes() {
  static const std::vector<std::string> shapes = {"linear", "ease in", "ease out", "s-curve", "exponential", "steps"};
  return shapes;
}

CurveTable shapeTable(const std::string& shape, double bend) {
  const double power = std::pow(2.0, -2 * bend);
  CurveTable table{};
  for (int i = 0; i <= kCurveN; i++) {
    const double x = static_cast<double>(i) / kCurveN, y = baseShape(shape, x);
    table[static_cast<std::size_t>(i)] = shape == "steps" ? y : std::pow(y, power);
  }
  table[kCurveN] = 1;
  return table;
}

double sampleTable(const CurveTable& table, double x) {
  const double position = std::clamp(x, 0.0, 1.0) * kCurveN;
  const int i = std::min(kCurveN - 1, static_cast<int>(std::floor(position)));
  const double f = position - i;
  return table[static_cast<std::size_t>(i)] * (1 - f) + table[static_cast<std::size_t>(i + 1)] * f;
}

InterpCurve newCurve() {
  InterpCurve curve;
  curve.table = shapeTable();
  return curve;
}

double curveAt(const InterpCurve& curve, double x) {
  const double wave = curve.cycles > 0 && curve.depth > 0 ? curve.depth * std::sin(2 * kPi * curve.cycles * x) : 0;
  return sampleTable(curve.table, x) + wave;
}

void paintTable(CurveTable& table, double x0, double y0, double x1, double y1) {
  const int a = static_cast<int>(std::lround(std::clamp(x0, 0.0, 1.0) * kCurveN)), b = static_cast<int>(std::lround(std::clamp(x1, 0.0, 1.0) * kCurveN));
  const int lo = std::min(a, b), hi = std::max(a, b);
  for (int i = lo; i <= hi; i++) {
    const double f = hi == lo ? 1 : static_cast<double>(i - a) / (b - a);
    table[static_cast<std::size_t>(i)] = std::clamp(y0 + (y1 - y0) * f, -0.25, 1.25);
  }
  table[0] = 0;
  table[kCurveN] = 1;   // the ends are the cells' own values
}

std::vector<BezierPoint> bezierFrom(const std::string& shape) {
  if (shape == "linear") return {anchor(0, 0, 0, 0.33, 0, 0.33), anchor(1, 1, 0.33, 0, -0.33, 0)};
  if (shape == "ease in") return {anchor(0, 0, 0, 0.55), anchor(1, 1, 0.3, 0, -0.05, 0)};
  if (shape == "ease out") return {anchor(0, 0, 0, 0.3, 0, 0.05), anchor(1, 1, 0.55, 0)};
  return {anchor(0, 0, 0, 0.5), anchor(1, 1, 0.5, 0)};   // s-curve, and every other shape
}

void bezierFix(std::vector<BezierPoint>& points) {
  std::sort(points.begin(), points.end(), [](const BezierPoint& a, const BezierPoint& b) { return a.x < b.x; });
  const std::size_t last = points.size() - 1;
  for (std::size_t i = 0; i < points.size(); i++) {
    BezierPoint& p = points[i];
    p.x = i == 0 ? 0 : i == last ? 1 : std::clamp(p.x, points[i - 1].x + kMinGap, points[i + 1].x - kMinGap);
    p.y = i == 0 ? 0 : i == last ? 1 : std::clamp(p.y, 0.0, 1.0);
    const double room = i ? p.x - points[i - 1].x : 0, roomAhead = i < last ? points[i + 1].x - p.x : 0;
    p.hlx = -std::min(-p.hlx, room);
    p.hrx = std::min(p.hrx, roomAhead);
    p.hly = std::clamp(p.hly, -p.y, 1 - p.y);
    p.hry = std::clamp(p.hry, -p.y, 1 - p.y);
  }
}

// y at time x: the segment, x(t) = x solved by halving, then y(t)
double bezierValue(const std::vector<BezierPoint>& points, double x) {
  if (x <= 0) return points.front().y;
  if (x >= 1) return points.back().y;
  std::size_t i = 0;
  while (i < points.size() - 2 && x > points[i + 1].x) i++;
  const BezierPoint& a = points[i];
  const BezierPoint& b = points[i + 1];
  const double x1 = a.x + a.hrx, x2 = b.x + b.hlx, y1 = a.y + a.hry, y2 = b.y + b.hly;
  double lo = 0, hi = 1;
  for (int k = 0; k < 28; k++) {
    const double t = (lo + hi) / 2, u = 1 - t;
    if (u * u * u * a.x + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * b.x < x) lo = t; else hi = t;
  }
  const double t = (lo + hi) / 2, u = 1 - t;
  return std::clamp(u * u * u * a.y + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * b.y, 0.0, 1.0);
}

CurveTable bezierTable(const std::vector<BezierPoint>& points) {
  CurveTable table{};
  for (int i = 0; i <= kCurveN; i++) table[static_cast<std::size_t>(i)] = bezierValue(points, static_cast<double>(i) / kCurveN);
  return table;
}

}  // namespace wax::seq
