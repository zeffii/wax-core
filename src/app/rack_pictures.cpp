#include "app/rack_pictures.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

#include "app/theme.h"
#include "app/widgets.h"
#include "nodes/padcore.h"
#include "nodes/saturation.h"

namespace wax::app {
namespace {

constexpr float kMargin = 6;
constexpr double kTwoPiD = 6.283185307179586;

// The room inside a picture (0 to 1 across, 0 to 1 up) and the node's settings by name.
struct Plot {
  ImDrawList* dl;
  const GraphNode& node;
  const NodeType& type;
  ImVec2 min, max;
  float scale;
  ImU32 ink;

  double value(const char* name) const {
    for (const ParamSpec& spec : type.params) if (spec.name == name) return node.param(name, spec.def);
    return 0;
  }
  ImVec2 at(double x, double y) const { return ImVec2(min.x + static_cast<float>(x) * (max.x - min.x), max.y - static_cast<float>(y) * (max.y - min.y)); }
  void line(ImVec2 a, ImVec2 b, ImU32 colour, float width) const { dl->AddLine(a, b, colour, std::max(1.0f, width * scale)); }
  // y as a function of x
  template <typename Curve>
  void curve(Curve&& yAt, ImU32 colour, float width) const {
    std::vector<ImVec2> points;
    const int steps = std::max(8, static_cast<int>((max.x - min.x) / 2));
    for (int i = 0; i <= steps; i++) { const double x = i / static_cast<double>(steps); points.push_back(at(x, std::clamp(yAt(x), 0.0, 1.0))); }
    dl->AddPolyline(points.data(), static_cast<int>(points.size()), colour, 0, std::max(1.0f, width * scale));
  }
  void stem(double x, double height, ImU32 colour, float width) const { line(at(x, 0), at(x, std::clamp(height, 0.0, 1.0)), colour, width); }
};

void drawSaturator(const Plot& p) {
  p.line(p.at(0.5, 0), p.at(0.5, 1), lineAlpha(140), 1);
  p.line(p.at(0, 0.5), p.at(1, 0.5), lineAlpha(140), 1);
  p.line(p.at(0, 0), p.at(1, 1), lineAlpha(200), 1);
  const saturation::Settings s = saturation::settings(p.value("type"), p.value("drive"), p.value("bias"));
  const double top = std::max(std::fabs(s.curve(1)), std::fabs(s.curve(-1)));   // (scaled to fill the picture: the shape is what counts)
  p.curve([&](double x) { return 0.5 + 0.5 * s.curve(2 * x - 1) / std::max(1e-6, top); }, p.ink, 1.7f);
}

void drawCompressor(const Plot& p) {
  constexpr double kFloor = -60;
  const double threshold = p.value("threshold"), ratio = std::max(1.0, p.value("ratio")), knee = p.value("knee"), makeup = p.value("makeup");
  p.line(p.at(0, 0), p.at(1, 1), lineAlpha(200), 1);
  const double t = 1 - threshold / kFloor;
  p.line(p.at(t, 0), p.at(t, 1), withAlpha(kWarm, 120), 1);
  p.curve([&](double x) {
    const double in = kFloor * (1 - x), over = in - threshold, slope = 1 / ratio - 1;
    const double cut = knee > 0 && std::fabs(over) <= knee / 2 ? slope * (over + knee / 2) * (over + knee / 2) / (2 * knee) : over > 0 ? slope * over : 0;
    return 1 - (in + cut + makeup) / kFloor;
  }, p.ink, 1.7f);
}

void drawDelay(const Plot& p) {
  constexpr double kSpan = 2000;   // ms across
  const double time = std::max(1.0, p.value("time")), feedback = p.value("feedback"), mix = p.value("mix");
  p.stem(0.01, 1 - 0.5 * mix, kText, 2.4f);
  double level = 0.35 + 0.6 * mix;
  double last = -1;
  for (double at = time; at <= kSpan && level > 0.02; at += time, level *= feedback) {
    const double x = 0.01 + 0.98 * at / kSpan;
    if (x - last < 0.015) continue;   // (very short echoes run together)
    p.stem(x, level, p.ink, 2.4f);
    last = x;
  }
}

void drawHall(const Plot& p) {
  const double decay = std::max(0.05, p.value("decay")), start = p.value("predelay") / 1000, damp = p.value("damp"), span = std::max(1.0, decay * 0.8 + start);
  p.stem(0.01, 1, kText, 2);
  const int stems = std::max(4, static_cast<int>((p.max.x - p.min.x) / (3 * p.scale)));
  for (int i = 1; i < stems; i++) {
    const double seconds = i / static_cast<double>(stems) * span;
    if (seconds < start) continue;
    const double since = seconds - start, rough = 0.62 + 0.38 * std::fabs(std::sin(i * 12.9898) * std::cos(i * 4.1414));   // (uneven, but the same every frame)
    p.stem(0.01 + 0.98 * seconds / span, 0.85 * rough * std::pow(10.0, -3 * since / decay * (0.45 + 0.3 * damp)), p.ink, 1.4f);
  }
}

void drawChorus(const Plot& p) {
  constexpr double kSeconds = 2;
  const int voices = std::max(1, static_cast<int>(std::lround(p.value("voices"))));
  const double rate = p.value("rate"), depth = p.value("depth"), delay = p.value("delay");
  for (int voice = 0; voice < voices; voice++)
    p.curve([&](double x) { return (delay + depth * std::sin(kTwoPiD * (rate * x * kSeconds + voice / static_cast<double>(voices)))) / 50; }, withAlpha(p.ink, voice == 0 ? 255 : 140), 1.4f);
}

// ---- the pad synth ----

// The part of a plot from x0 to x1 across and y0 to y1 down (0 to 1), named in small dim text at its top.
Plot panel(const Plot& p, double x0, double x1, double y0, double y1, const char* name) {
  const float size = ImGui::GetFontSize() * 0.85f;
  Plot part = p;
  part.min.x = p.at(x0, 0).x;
  part.max.x = p.at(x1, 0).x;
  part.min.y = p.at(0, 1 - y0).y;
  part.max.y = p.at(0, 1 - y1).y;
  p.dl->AddText(ImGui::GetFont(), size, part.min, kDimText, name);
  part.min.y += size * 1.25f;
  return part;
}

// The harmonics against frequency (in octaves) and level (dB), smeared as nodes/padcore.cpp smears them; the line over their tops is the
// slope the tilt gives them.
void drawPadHarmonics(const Plot& p) {
  constexpr double kFloor = -54, kLeft = -0.7, kRight = 6.5;   // dB; octaves above the note
  struct Harmonic { double freq, width, amp; };
  const int count = static_cast<int>(std::lround(p.value("harmonics")));
  const double tilt = p.value("tilt"), evenOdd = p.value("evenodd"), spread = p.value("spread"), stretch = p.value("stretch") * p.value("stretch") * 0.004;
  const double smear = std::max(0.004, (std::pow(2, p.value("bandwidth") / 1200) - 1) / 2);   // of the first harmonic, as a part of its frequency
  const auto slope = [&](double h) { return std::pow(h, tilt * kSpreadTiltPower - 1) / std::sqrt(std::pow(h, spread)); };
  std::vector<Harmonic> harmonics;
  for (int h = 1; h <= count; h++) harmonics.push_back({h * std::sqrt(1 + stretch * h * h), smear * std::pow(h, spread), slope(h) * std::min(1.0, h % 2 ? 1 - evenOdd : 1 + evenOdd)});

  const int steps = std::max(16, static_cast<int>(p.max.x - p.min.x));
  std::vector<double> power(static_cast<std::size_t>(steps) + 1, 0.0);
  for (int i = 0; i <= steps; i++) {
    const double freq = std::pow(2, kLeft + (kRight - kLeft) * i / steps), pixel = freq * (std::pow(2, (kRight - kLeft) / steps) - 1);
    for (const Harmonic& h : harmonics) {
      const double width = std::max(h.width, pixel), x = (freq - h.freq) / width;   // (never narrower than a pixel, so no line falls between two)
      if (std::fabs(x) < 5) power[static_cast<std::size_t>(i)] += h.amp * h.amp * std::exp(-2 * x * x);
    }
  }
  const double top = std::max(1e-12, *std::max_element(power.begin(), power.end()));
  const auto height = [&](double value) { return std::clamp(1 - 10 * std::log10(std::max(1e-12, value / top)) / kFloor, 0.0, 1.0) * 0.94; };
  std::vector<ImVec2> outline;
  for (int i = 0; i <= steps; i++) outline.push_back(p.at(i / static_cast<double>(steps), height(power[static_cast<std::size_t>(i)])));
  std::vector<ImVec2> area = outline;
  area.push_back(p.at(1, 0));
  area.push_back(p.at(0, 0));
  addAreaFilled(p.dl, area.data(), static_cast<int>(area.size()), withAlpha(p.ink, 60));
  p.dl->PushClipRect(p.min, ImVec2(p.max.x, p.max.y + p.scale), true);   // (the corners of steep lines stick out)
  p.dl->AddPolyline(outline.data(), static_cast<int>(outline.size()), p.ink, 0, std::max(1.0f, 1.2f * p.scale));

  std::vector<ImVec2> tops;
  for (double octave = 0; octave <= std::log2(std::max(1, count)) + 1e-9; octave += 0.25) tops.push_back(p.at((octave - kLeft) / (kRight - kLeft), height(std::pow(slope(std::pow(2, octave)), 2))));
  if (tops.size() > 1) p.dl->AddPolyline(tops.data(), static_cast<int>(tops.size()), withAlpha(kWarm, 200), 0, std::max(1.0f, 1.2f * p.scale));
  p.dl->PopClipRect();
}

// Where it sits between left and right, as a fan that opens from the listener.
void drawPadWidth(const Plot& p) {
  constexpr float kWidest = 1.15f;   // radians to each side
  const float radius = std::min((p.max.x - p.min.x) / 2 / std::sin(kWidest), p.max.y - p.min.y - 2 * p.scale), up = -static_cast<float>(kTwoPiD) / 4;
  const ImVec2 ear((p.min.x + p.max.x) / 2, (p.min.y + p.max.y + radius) / 2);
  const float open = std::max(0.02f, static_cast<float>(p.value("width")) * kWidest);
  p.dl->PathArcTo(ear, radius, up - kWidest, up + kWidest, 24);
  p.dl->PathStroke(lineAlpha(200), 0, std::max(1.0f, p.scale));
  p.dl->PathLineTo(ear);
  p.dl->PathArcTo(ear, radius, up - open, up + open, 24);
  p.dl->PathFillConvex(withAlpha(p.ink, 60));
  p.dl->PathArcTo(ear, radius, up - open, up + open, 24);
  p.dl->PathStroke(p.ink, 0, std::max(1.0f, 1.7f * p.scale));
  for (const float side : {-1.0f, 1.0f}) p.line(ear, ImVec2(ear.x + radius * std::sin(side * open), ear.y - radius * std::cos(open)), p.ink, 1.2f);
}

// The pitch of the left and the right over ten seconds, each on its own slow wave (up to 12 cents each way).
void drawPadMotion(const Plot& p) {
  constexpr double kSeconds = 10;
  const double motion = p.value("motion");
  p.line(p.at(0, 0.5), p.at(1, 0.5), lineAlpha(140), 1);
  p.curve([&](double x) { return 0.5 + 0.45 * motion * std::sin(kTwoPiD * 0.17 * x * kSeconds); }, withAlpha(p.ink, 130), 1.4f);
  p.curve([&](double x) { return 0.5 + 0.45 * motion * std::sin(kTwoPiD * 0.11 * x * kSeconds); }, p.ink, 1.4f);
}

void drawPad(const Plot& p) {
  const bool tall = p.max.y - p.min.y > 110 * p.scale;   // room for the two small ones over each other
  drawPadHarmonics(panel(p, 0, tall ? 0.63 : 0.54, 0, 1, "harmonics, tilt"));
  drawPadWidth(tall ? panel(p, 0.69, 1, 0, 0.52, "width") : panel(p, 0.58, 0.78, 0, 1, "width"));
  drawPadMotion(tall ? panel(p, 0.69, 1, 0.6, 1, "motion") : panel(p, 0.82, 1, 0, 1, "motion"));
}

using Draw = void (*)(const Plot&);
struct Picture { float width; Draw draw; };
const std::map<std::string, Picture>& pictures() {
  static const std::map<std::string, Picture> table = {
      {"saturator", {110, drawSaturator}}, {"compressor", {130, drawCompressor}}, {"delay", {130, drawDelay}}, {"hall", {140, drawHall}}, {"chorus", {110, drawChorus}},
      {"padsynth", {320, drawPad}}, {"spreadosc", {320, drawPad}}};
  return table;
}

}  // namespace

float rackPictureWidth(const std::string& nodeType) {
  const auto found = pictures().find(nodeType);
  return found == pictures().end() ? 0 : found->second.width;
}

void drawRackPicture(ImDrawList* dl, const GraphNode& node, const NodeType& type, ImVec2 min, ImVec2 max, float scale) {
  const auto found = pictures().find(node.type);
  if (found == pictures().end()) return;
  const float margin = kMargin * scale;
  const bool off = node.param("bypass", 0) >= 0.5;
  found->second.draw(Plot{dl, node, type, ImVec2(min.x + margin, min.y + margin), ImVec2(max.x - margin, max.y - margin), scale, off ? kDimText : kAccent});
}

}  // namespace wax::app
