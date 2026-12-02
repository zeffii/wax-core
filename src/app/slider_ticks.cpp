#include "app/slider_ticks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include "app/units.h"

namespace wax::app {

TimeKind timeKind(const std::string& nodeType, const std::string& param) {
  const std::string unit = unitOf(nodeType, param);
  if (unit == "ms") return TimeKind::Ms;
  if (unit == "s") return TimeKind::S;
  const bool rate = param == "rate" || param == "lfoRate" || param == "vrate" || param == "pwmrate";
  if (unit == "Hz" && rate && nodeType != "crusher") return TimeKind::Hz;
  return TimeKind::None;
}

double toTicks(TimeKind kind, double value, double tickMs) {
  if (kind == TimeKind::Hz) return value > 0 ? 1000 / value / tickMs : std::numeric_limits<double>::infinity();
  return value * (kind == TimeKind::S ? 1000 : 1) / tickMs;
}

double fromTicks(TimeKind kind, double ticks, double tickMs) {
  if (kind == TimeKind::Hz) return 1000 / (ticks * tickMs);
  return ticks * tickMs / (kind == TimeKind::S ? 1000 : 1);
}

std::vector<TickMark> tickMarks(TimeKind kind, double min, double max, bool log, const std::function<double(double)>& toPos, double tickMs,
                                int perBeat, float width, float gap) {
  std::vector<TickMark> out;
  const auto add = [&](double ticks) {
    const double value = fromTicks(kind, ticks, tickMs);
    if (!(value >= min && value <= max)) return;
    const bool whole = ticks == std::floor(ticks);
    out.push_back({toPos(value), value, ticks, whole && perBeat > 0 && std::fmod(ticks, perBeat) == 0});
  };
  if (!log && kind != TimeKind::Hz) {
    const double hi = toTicks(kind, max, tickMs);
    for (int n = 1; n <= std::min(hi, 4096.0); n++) add(n);
  } else {
    for (const double f : {0.125, 0.25, 0.5}) add(f);
    for (int n = 1; n <= 4096; n *= 2) add(n);
    if (perBeat != 1 && perBeat != 2 && perBeat != 4 && perBeat != 8 && perBeat != 16)
      for (int n = perBeat; n > 0 && n <= 4096; n *= 2) add(n);
  }
  std::stable_sort(out.begin(), out.end(), [](const TickMark& a, const TickMark& b) { return a.pos < b.pos; });
  std::vector<TickMark> keep;
  double last = -std::numeric_limits<double>::infinity();
  for (const TickMark& m : out) if ((m.pos - last) * width >= gap - 1e-6) { keep.push_back(m); last = m.pos; }
  return keep;
}

std::optional<TickMark> snapTo(const std::vector<TickMark>& marks, double pos, float width, float px) {
  std::optional<TickMark> best;
  double d = px;
  for (const TickMark& m : marks) {
    const double e = std::fabs(m.pos - pos) * width;
    if (e < d) { d = e; best = m; }
  }
  return best;
}

std::string tickText(double ticks) {
  if (!std::isfinite(ticks)) return "";
  const double r = std::round(ticks * 100) / 100;
  char text[32];
  if (r == std::floor(r)) std::snprintf(text, sizeof text, "%.0ft", r);
  else {
    std::snprintf(text, sizeof text, ticks < 10 ? "%.2f" : "%.1f", r);
    std::string s = text;
    if (s.back() == '0') s.pop_back();   // as the web: one trailing zero goes
    return s + "t";
  }
  return text;
}

}  // namespace wax::app
