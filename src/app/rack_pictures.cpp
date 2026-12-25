#include "app/rack_pictures.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

#include "app/theme.h"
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

using Draw = void (*)(const Plot&);
struct Picture { float width; Draw draw; };
const std::map<std::string, Picture>& pictures() {
  static const std::map<std::string, Picture> table = {
      {"saturator", {110, drawSaturator}}, {"compressor", {130, drawCompressor}}, {"delay", {130, drawDelay}}, {"hall", {140, drawHall}}, {"chorus", {110, drawChorus}}};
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
