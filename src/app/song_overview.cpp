#include "app/song_overview.h"

#include <algorithm>

#include "app/pattern_colour.h"
#include "app/theme.h"
#include "seq/loop.h"

namespace wax::app {

namespace {

float inner(float scale) { return 2 * scale; }

const Pattern* patternNamed(const Lane& lane, const std::string& id) {
  for (const Pattern& p : lane.patterns) if (p.id == id) return &p;
  return nullptr;
}

}  // namespace

float songOverviewWidth(const Project& project, float scale) {
  const auto lanes = std::count_if(project.lanes.begin(), project.lanes.end(), [](const Lane& l) { return !l.placements.empty(); });
  return static_cast<float>(lanes) * 8 * scale + 8 * scale;
}

void drawSongOverview(ImDrawList* draw, ImVec2 from, ImVec2 to, const Project& project, const OverviewMarks& marks, float scale) {
  const LoopRange loop = loopOf(project.song);
  const int len = std::max(1, project.song.length);
  const float pad = inner(scale), height = std::max(1.0f, to.y - from.y - 2 * pad);
  const auto yOf = [&](int tick) { return from.y + pad + static_cast<float>(std::clamp(tick, 0, len)) / static_cast<float>(len) * height; };
  draw->AddRectFilled(from, to, lineAlpha(40));
  if (loop.start < loop.end && loop.on) {   // the loop: a solid edge down the box and a bright line at each end
    draw->AddRectFilled(ImVec2(from.x, yOf(loop.start)), ImVec2(from.x + 2 * scale, yOf(loop.end)), kWarm);
    draw->AddRectFilled(ImVec2(from.x, yOf(loop.start) - scale), ImVec2(to.x, yOf(loop.start) + scale), kWarm);
    draw->AddRectFilled(ImVec2(from.x, yOf(loop.end) - scale), ImVec2(to.x, yOf(loop.end) + scale), kWarm);
  }
  float x = from.x + 4 * scale;
  for (const Lane& lane : project.lanes) {
    if (lane.placements.empty()) continue;
    for (const Placement& placement : lane.placements) {
      const Pattern* pattern = patternNamed(lane, placement.pattern);
      if (!pattern) continue;
      const int end = placement.start + std::min(placement.length, static_cast<int>(pattern->rows.size()));
      draw->AddRectFilled(ImVec2(x, yOf(placement.start)), ImVec2(x + 6 * scale, std::max(yOf(placement.start) + 1.5f, yOf(end) - 1)), patternColour(*pattern, lane.id == marks.selectedLane ? 230 : 150));
    }
    x += 8 * scale;
  }
  if (marks.viewFrom >= 0 && marks.viewTo >= marks.viewFrom)   // the part on show
    draw->AddRectFilled(ImVec2(from.x, yOf(marks.viewFrom)), ImVec2(to.x, std::max(yOf(marks.viewFrom) + 3, yOf(marks.viewTo))), IM_COL32(255, 255, 255, 36));
  if (marks.cursorTick >= 0) draw->AddRectFilled(ImVec2(from.x, yOf(marks.cursorTick)), ImVec2(to.x, yOf(marks.cursorTick) + 2), kAccent);
  if (marks.playTick >= 0) draw->AddLine(ImVec2(from.x, yOf(marks.playTick)), ImVec2(to.x, yOf(marks.playTick)), kText);
}

int songOverviewTickAt(ImVec2 from, ImVec2 to, const Project& project, float y, float scale) {
  const int len = std::max(1, project.song.length);
  const float pad = inner(scale), height = std::max(1.0f, to.y - from.y - 2 * pad);
  const float share = std::clamp((y - from.y - pad) / height, 0.0f, 1.0f);
  return std::clamp(static_cast<int>(share * static_cast<float>(len)), 0, len - 1);
}

}  // namespace wax::app
