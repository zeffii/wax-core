#include "app/dynamics_pictures.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "app/picture_canvas.h"
#include "app/theme.h"
#include "app/widgets.h"

namespace wax::app {
namespace {

// ---- the picture's layout, in web pixels ----
constexpr float kWidth = 600, kHeight = 284;
constexpr float kLeft = 16, kRight = 12;                     // margins of the band strip and the cells
constexpr float kStripTop = 22, kStripHeight = 44;           // the bands along the frequency axis
constexpr float kCellTop = 84, kCellGap = 10;                // the four cells, one a band
constexpr float kPlotTop = 104, kPlotHeight = 100;           // a cell's curve
constexpr float kTimeTop = 218, kTimeHeight = 36;            // a cell's attack and release
constexpr float kTrack = 20;                                 // the meter and the gain track, right of the curve

// ---- the scales ----
constexpr double kFLow = 20, kFHigh = 20000;
constexpr double kInLow = -60, kInHigh = 0;                  // the curve: level in across
constexpr double kOutLow = -60, kOutHigh = 12;               // and level out up
constexpr double kGainRange = 24;                            // the gain track: -24 to +24 dB
constexpr double kMeterRange = 24;                           // the meter: down to 24 dB of reduction
constexpr double kAttackLow = 0.1, kAttackHigh = 200, kReleaseLow = 5, kReleaseHigh = 2000;

const char* const kBandParams[4] = {"low", "lowmid", "highmid", "high"};
const char* const kBandNames[4] = {"low", "low mid", "high mid", "high"};

ImU32 bandColour(int band) {
  static const ImU32 colours[4] = {IM_COL32(235, 140, 40, 255), IM_COL32(38, 148, 217, 255), IM_COL32(49, 163, 100, 255), IM_COL32(198, 89, 198, 255)};
  return colours[band & 3];
}

double valueOf(const GraphNode& node, const NodeType& type, const std::string& name) {
  for (const ParamSpec& spec : type.params) if (spec.name == name) return node.param(name, spec.def);
  return 0;
}

double clampTo(const NodeType& type, const std::string& name, double v) {
  for (const ParamSpec& spec : type.params) if (spec.name == name) return std::min(spec.max, std::max(spec.min, v));
  return v;
}

std::string bandParam(int band, const char* what) { return std::string(kBandParams[band]) + what; }

// One band's settings.
struct BandSettings { double threshold, ratio, attack, release, gain; };

BandSettings settingsOf(const GraphNode& node, const NodeType& type, int band) {
  return {valueOf(node, type, bandParam(band, "Thresh")), std::max(1.0, valueOf(node, type, bandParam(band, "Ratio"))), valueOf(node, type, bandParam(band, "Attack")),
          valueOf(node, type, bandParam(band, "Release")), valueOf(node, type, bandParam(band, "Gain"))};
}

// The gain change (dB, zero or less) the compressor makes at a steady level `in`, with the knee `knee`: as the node works it out.
double reductionAt(double in, double threshold, double ratio, double knee) {
  const double over = in - threshold;
  if (2 * over < -knee) return 0;
  if (knee > 0 && 2 * std::fabs(over) <= knee) return (1 / ratio - 1) * (over + knee / 2) * (over + knee / 2) / (2 * knee);
  return over / ratio - over;
}

// The crossovers as the node keeps them: each at least a tenth above the one below.
void crossoversOf(const GraphNode& node, const NodeType& type, double f[3]) {
  f[0] = valueOf(node, type, "f1");
  f[1] = std::max(valueOf(node, type, "f2"), f[0] * 1.1);
  f[2] = std::max(valueOf(node, type, "f3"), f[1] * 1.1);
}

double fraction(double v, double low, double high) { return (v - low) / (high - low); }
double logFraction(double v, double low, double high) { return std::log(std::max(v, low) / low) / std::log(high / low); }

// ---- what is playing: the node's reports, held a moment so a meter falls back smoothly ----

struct Live {
  long report = -1;
  double reduction[4] = {0, 0, 0, 0}, level[4] = {-180, -180, -180, -180};
  std::chrono::steady_clock::time_point when{};
};

Live& liveOf(const GraphNode& node, const PictureTiming& timing) {
  static std::map<std::string, Live> all;
  Live& live = all[timing.instrument + "/" + node.id];
  const std::shared_ptr<SpectrumProbe> probe = timing.probeOf ? timing.probeOf(timing.instrument, node.id) : nullptr;
  const auto now = std::chrono::steady_clock::now();
  if (probe) {
    probe->watch();
    std::vector<float> values, unused;
    if (probe->read(values, unused) && values.size() >= 9 && static_cast<long>(values[0]) != live.report) {
      live.report = static_cast<long>(values[0]);
      for (int b = 0; b < 4; b++) {
        live.reduction[b] = std::min(static_cast<double>(values[static_cast<std::size_t>(1 + b)]), live.reduction[b] * 0.6);   // falls back over a few reports
        live.level[b] = values[static_cast<std::size_t>(5 + b)];
      }
      live.when = now;
    }
  }
  if (now - live.when > std::chrono::milliseconds(400)) {   // nothing new: the meters rest
    for (int b = 0; b < 4; b++) { live.reduction[b] = 0; live.level[b] = -180; }
  }
  return live;
}

// ---- the bands along the frequency axis ----

void drawBands(const Canvas& c, const GraphNode& node, const NodeType& type, ResponseHandles& handles) {
  const float x0 = kLeft + 18, x1 = kWidth - kRight, w = x1 - x0, y0 = kStripTop, y1 = kStripTop + kStripHeight;
  const auto X = [&](double hz) { return x0 + static_cast<float>(logFraction(hz, kFLow, kFHigh)) * w; };
  double f[3];
  crossoversOf(node, type, f);
  const int solo = static_cast<int>(std::lround(valueOf(node, type, "solo")));
  const float edges[5] = {x0, X(f[0]), X(f[1]), X(f[2]), x1};
  for (int b = 0; b < 4; b++) {
    const bool heard = solo == 0 || solo == b + 1;
    c.fill(edges[b], y0, edges[b + 1] - edges[b], kStripHeight, withAlphaF(bandColour(b), heard ? 0.28f : 0.07f));
    c.label(kBandNames[b], (edges[b] + edges[b + 1]) / 2, y0 + kStripHeight / 2 - 4, heard ? bandColour(b) : kText, heard ? 1.0f : 0.35f, 2);
    if (solo == b + 1) c.label("solo", (edges[b] + edges[b + 1]) / 2, y0 + kStripHeight - 12, bandColour(b), 0.9f, 2);
    // a click on the band solos it; on the soloed band, all are heard again
    const std::string action = "@set:solo=" + std::to_string(solo == b + 1 ? 0 : b + 1);
    for (float y = y0 + 10; y < y1 - 2; y += 12)
      for (float x = edges[b] + 10; x < edges[b + 1] - 8; x += 14) addHandle(handles, node, action, c.at(x, y), ImVec2(0, 0), ImVec2(1, 1), true);
  }
  for (const double hz : {100.0, 1000.0, 10000.0}) {
    c.line(X(hz), y1, X(hz), y1 + 3, textAlpha(90));
    c.label(hz >= 1000 ? std::to_string(static_cast<int>(hz / 1000)) + "k" : "100", X(hz), y1 + 4, kText, 0.45f, 2);
  }
  for (int k = 0; k < 3; k++) {   // the crossovers: a line to drag sideways, with its frequency
    const float x = edges[k + 1];
    c.line(x, y0 - 2, x, y1, textAlpha(220), 1.5f);
    c.dot(x, y0 - 2, 3.5f, kText);
    c.label(hertz(f[k]), x + 3, y0 + 2, kText, 0.8f);
    for (float y = y0 - 2; y <= y1; y += 8) addHandle(handles, node, "@mb.f" + std::to_string(k + 1), c.at(x, y), c.at(x0, y0), ImVec2(w * c.scale, kStripHeight * c.scale));
  }
  c.rect(x0, y0, w, kStripHeight, textAlpha(70));
}

// ---- one band's cell ----

void drawCell(const Canvas& c, const GraphNode& node, const NodeType& type, int band, float cx, float cw, const Live& live, ResponseHandles& handles) {
  const BandSettings s = settingsOf(node, type, band);
  const double knee = valueOf(node, type, "knee");
  const ImU32 colour = bandColour(band);
  const float pl = cx, pr = cx + cw - kTrack, pw = pr - pl, pt = kPlotTop, pb = kPlotTop + kPlotHeight;
  const auto X = [&](double in) { return pl + static_cast<float>(fraction(in, kInLow, kInHigh)) * pw; };
  const auto Y = [&](double out) { return pb - static_cast<float>(fraction(std::clamp(out, kOutLow, kOutHigh), kOutLow, kOutHigh)) * kPlotHeight; };
  const auto outAt = [&](double in) { return in + reductionAt(in, s.threshold, s.ratio, knee) + s.gain; };

  // the header: the band's name and its numbers
  c.label(kBandNames[band], cx, kCellTop, colour, 1.0f);

  // the curve: the grid, the 1:1 line, the band's curve
  c.rect(pl, pt, pw, kPlotHeight, textAlpha(60));
  for (const double db : {-48.0, -36.0, -24.0, -12.0}) c.line(X(db), pt, X(db), pb, textAlpha(22));
  for (const double db : {-48.0, -36.0, -24.0, -12.0, 0.0}) c.line(pl, Y(db), pr, Y(db), textAlpha(db == 0 ? 60 : 22));
  c.dashed(X(kInLow), Y(kInLow), X(kInHigh), Y(kInHigh), textAlpha(80), 1, 3, 3);
  c.label(number(s.threshold, 0) + " dB  " + number(s.ratio, s.ratio < 10 ? 1 : 0) + ":1", pl + 3, pt + 2, kText, 0.7f);
  std::vector<ImVec2> curve;
  for (int i = 0; i <= 60; i++) {
    const double in = kInLow + (kInHigh - kInLow) * i / 60;
    curve.push_back(c.at(X(in), Y(outAt(in))));
  }
  std::vector<ImVec2> area = curve;   // filled down to the bottom, faintly
  area.push_back(c.at(pr, pb)); area.push_back(c.at(pl, pb));
  addAreaFilled(c.dl, area.data(), static_cast<int>(area.size()), withAlphaF(colour, 0.12f));
  c.polyline(curve, colour, 2);
  if (knee > 0) c.fill(X(s.threshold - knee / 2), pb - 3, static_cast<float>(knee / (kInHigh - kInLow)) * pw, 3, withAlphaF(colour, 0.5f));   // the knee's width, at the foot

  // the threshold: a dot on the curve, dragged sideways
  const float tx = X(s.threshold), ty = Y(outAt(s.threshold));
  c.line(tx, ty, tx, pb, withAlphaF(colour, 0.4f));
  c.dot(tx, ty, 4, colour);
  addHandle(handles, node, "@mb.t" + std::to_string(band), c.at(tx, ty), c.at(pl, pt), ImVec2(pw * c.scale, kPlotHeight * c.scale));
  // the ratio: the curve's end, dragged up or down
  const float ex = X(kInHigh), ey = Y(outAt(kInHigh));
  c.circle(ex, ey, 4, colour, 1.5f);
  addHandle(handles, node, "@mb.r" + std::to_string(band), c.at(ex, ey), c.at(pl, pt), ImVec2(pw * c.scale, kPlotHeight * c.scale));

  // live: where the level sits on the curve
  if (live.level[band] > kInLow) {
    const double in = std::min(kInHigh, live.level[band]);
    c.dot(X(in), Y(in + live.reduction[band] + s.gain), 3, kText);
  }

  // the meter (how far the band is pulled down, now) and the make-up gain's track
  const float mx = pr + 5, gx = pr + 14;
  c.line(mx, pt, mx, pb, textAlpha(40), 3);
  const float drop = static_cast<float>(std::min(kMeterRange, -live.reduction[band]) / kMeterRange) * kPlotHeight;
  if (drop > 0.5f) c.line(mx, pt, mx, pt + drop, withAlphaF(inkOrange(), 0.9f), 3);
  c.line(gx, pt, gx, pb, textAlpha(60));
  c.line(gx - 3, (pt + pb) / 2, gx + 3, (pt + pb) / 2, textAlpha(90));
  const float gy = (pt + pb) / 2 - static_cast<float>(s.gain / kGainRange) * kPlotHeight / 2;
  c.dot(gx, gy, 3.5f, colour);
  addHandle(handles, node, "@mb.g" + std::to_string(band), c.at(gx, gy), c.at(gx, pt), ImVec2(1, kPlotHeight * c.scale));
  c.label((s.gain > 0 ? "+" : "") + number(s.gain, 1), gx, pb + 3, kText, 0.6f, 2);

  // attack and release: the dip in gain a hit makes, down over the attack, back up over the release (each on its own log scale)
  const float half = (cw - 8) / 2, top = kTimeTop + 6, bottom = kTimeTop + kTimeHeight - 6;
  const float ax = cx + 4 + 3 + static_cast<float>(logFraction(s.attack, kAttackLow, kAttackHigh)) * (half - 3);
  const float rx = ax + 3 + static_cast<float>(logFraction(s.release, kReleaseLow, kReleaseHigh)) * (half - 3);
  c.line(cx, top, cx + 4, top, textAlpha(90));
  std::vector<ImVec2> dip;
  for (int i = 0; i <= 16; i++) { const float t = i / 16.0f; dip.push_back(c.at(cx + 4 + (ax - cx - 4) * t, top + (bottom - top) * (1 - std::pow(1 - t, 3.0f)))); }
  for (int i = 1; i <= 24; i++) { const float t = i / 24.0f; dip.push_back(c.at(ax + (rx - ax) * t, bottom - (bottom - top) * (1 - std::pow(1 - t, 3.0f)))); }
  dip.push_back(c.at(cx + cw, top));
  c.polyline(dip, withAlphaF(colour, 0.9f), 1.5f);
  c.dot(ax, bottom, 3.5f, colour);
  c.dot(rx, top, 3.5f, colour);
  addHandle(handles, node, "@mb.a" + std::to_string(band), c.at(ax, bottom), c.at(cx + 4 + 3, 0), ImVec2((half - 3) * c.scale, 1));
  addHandle(handles, node, "@mb.l" + std::to_string(band), c.at(rx, top), c.at(ax + 3, 0), ImVec2((half - 3) * c.scale, 1));
  c.label(number(s.attack, s.attack < 10 ? 1 : 0) + " ms", cx, bottom + 6, kText, 0.6f);
  c.label(number(s.release, 0) + " ms", cx + cw, bottom + 6, kText, 0.6f, 1);
}

}  // namespace

PictureSize dynamicsPictureSize(const std::string& nodeType) { return nodeType == "mbcomp" ? PictureSize{kWidth, kHeight} : PictureSize{}; }

void drawDynamicsPicture(ImDrawList* dl, ImFont* font, const GraphNode& node, const NodeType& type, ImVec2 origin, float scale, const PictureTiming& timing, ResponseHandles& handles) {
  const Canvas c{dl, font, origin, scale};
  c.fill(0, 0, kWidth, kHeight, kBg);
  c.fill(0, 0, kWidth, kHeight, IM_COL32(128, 128, 128, 41));
  c.rect(0, 0, kWidth, kHeight, IM_COL32(128, 128, 128, 178));
  c.label(node.id + " bands", 8, 5, kText, 0.9f);
  c.label("knee " + number(valueOf(node, type, "knee"), 0) + " dB", kWidth - kRight, 5, kText, 0.6f, 1);
  drawBands(c, node, type, handles);
  const Live& live = liveOf(node, timing);
  const float cw = (kWidth - kLeft - kRight - 3 * kCellGap) / 4;
  for (int b = 0; b < 4; b++) drawCell(c, node, type, b, kLeft + b * (cw + kCellGap), cw, live, handles);
}

std::vector<std::pair<std::string, double>> dragDynamicsHandle(const ResponseHandles::Handle& handle, const GraphNode& node, const NodeType& type, ImVec2 at) {
  const std::string& what = handle.param;   // "@mb." then the letter, then the band (or the crossover's number)
  if (what.size() < 6) return {};
  const char kind = what[4];
  const int index = what[5] - '0';
  const double fx = std::clamp(static_cast<double>((at.x - handle.gx) / handle.gw), 0.0, 1.0), fy = std::clamp(static_cast<double>((at.y - handle.gy) / handle.gh), 0.0, 1.0);
  if (kind == 'f') {
    const std::string name = "f" + std::to_string(index);
    return {{name, clampTo(type, name, std::round(kFLow * std::pow(kFHigh / kFLow, fx)))}};
  }
  if (index < 0 || index > 3) return {};
  const BandSettings s = settingsOf(node, type, index);
  if (kind == 't') { const std::string name = bandParam(index, "Thresh"); return {{name, clampTo(type, name, std::round(kInLow + fx * (kInHigh - kInLow)))}}; }
  if (kind == 'r') {   // the curve's end at 0 dB in: out = threshold + (0 - threshold) / ratio + gain
    const double out = kOutHigh - fy * (kOutHigh - kOutLow), above = out - s.gain - s.threshold, reach = -s.threshold;
    const double ratio = above <= reach / 20 ? 20 : above >= reach ? 1 : reach / above;
    const std::string name = bandParam(index, "Ratio");
    return {{name, clampTo(type, name, std::round(ratio * 10) / 10)}};
  }
  if (kind == 'g') { const std::string name = bandParam(index, "Gain"); return {{name, clampTo(type, name, std::round((kGainRange - fy * 2 * kGainRange) * 2) / 2)}}; }
  if (kind == 'a') {
    const std::string name = bandParam(index, "Attack");
    const double ms = kAttackLow * std::pow(kAttackHigh / kAttackLow, fx);
    return {{name, clampTo(type, name, ms < 10 ? std::round(ms * 10) / 10 : std::round(ms))}};
  }
  if (kind == 'l') { const std::string name = bandParam(index, "Release"); return {{name, clampTo(type, name, std::round(kReleaseLow * std::pow(kReleaseHigh / kReleaseLow, fx)))}}; }
  return {};
}

}  // namespace wax::app
