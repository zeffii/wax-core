// The pattern rows behind the Instrument screen's graph: what the machine is playing, as a tracker would show it, kept faint
// so the graph stays the thing to look at.
#include "app/pattern_backdrop.h"

#include "app/config.h"
#include "app/theme.h"
#include "edit/sequence_ops.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace wax::app {

void drawPatternBackdrop(ImDrawList* dl, ImVec2 min, ImVec2 max, const Project& project, const std::string& instrument, int tick, bool playing) {
  std::vector<const Lane*> lanes;
  for (const Lane& lane : project.lanes) if (lane.instrument == instrument && lane.instrument != "master") lanes.push_back(&lane);
  if (lanes.empty() || tick < 0) return;
  ImFont* font = ImGui::GetFont();
  const float scale = ImGui::GetStyle().FontScaleDpi, size = 13 * scale, rowH = std::round(size * 1.3f), gap = 3 * size;
  const auto rowAt = [](const Lane& lane, int t) -> const std::string* {   // the row a lane plays at tick t, or nothing
    const Placement* p = seq::placementAt(lane, t);
    if (!p) return nullptr;
    const Pattern* pattern = seq::patternOf(lane, p->pattern);
    const std::size_t row = static_cast<std::size_t>(t - p->start);
    return pattern && row < pattern->rows.size() ? &pattern->rows[row] : nullptr;
  };
  // each lane's column is as wide as its widest row near the play position
  const int reach = static_cast<int>((max.y - min.y) / rowH / 2) + 1;
  std::vector<float> widths;
  float total = 0;
  for (const Lane* lane : lanes) {
    float w = 0;
    for (int t = std::max(0, tick - reach); t <= tick + reach; t++)
      if (const std::string* row = rowAt(*lane, t)) w = std::max(w, font->CalcTextSizeA(size, FLT_MAX, 0, row->c_str()).x);
    widths.push_back(w);
    total += w;
  }
  total += gap * static_cast<float>(lanes.size() - 1);
  const float midY = std::round((min.y + max.y) / 2 - rowH / 2);
  const float left = std::round((min.x + max.x - total) / 2);
  const float strength = (playing ? 1.0f : 0.55f) * settings().patternBackdrop * 2;   // (the setting's middle is the look it was made with)
  if (strength <= 0) return;
  dl->PushClipRect(min, max, true);
  // a thin band behind the row playing now
  dl->AddRectFilled(ImVec2(min.x, midY - 2 * scale), ImVec2(max.x, midY + rowH - 2 * scale), textAlpha(std::min(255, static_cast<int>(10 * strength))));
  for (int k = -reach; k <= reach; k++) {
    const float y = midY + static_cast<float>(k) * rowH;
    const float fade = 1.0f - std::min(1.0f, std::abs(static_cast<float>(k)) / static_cast<float>(reach));
    const int alpha = std::min(255, static_cast<int>((k == 0 ? 70.0f : 12.0f + 26.0f * fade * fade) * strength));
    float x = left;
    for (std::size_t i = 0; i < lanes.size(); i++) {
      if (const std::string* row = rowAt(*lanes[i], tick + k)) dl->AddText(font, size, ImVec2(x, y), textAlpha(alpha), row->c_str());
      x += widths[i] + gap;
    }
  }
  dl->PopClipRect();
}

}  // namespace wax::app
