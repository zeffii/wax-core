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

float drawPatternBackdrop(ImDrawList* dl, ImVec2 min, ImVec2 max, const Project& project, const std::string& instrument, int tick, bool playing, float* rowTop) {
  static std::vector<const Lane*> lanes;   // (kept: no allocation per frame)
  lanes.clear();
  for (const Lane& lane : project.lanes) if (lane.instrument == instrument && lane.instrument != "master") lanes.push_back(&lane);
  if (lanes.empty() || tick < 0) return min.x;
  ImFont* font = ImGui::GetFont();
  const float scale = ImGui::GetStyle().FontScaleDpi, size = 13 * scale, rowH = std::round(size * 1.3f), gap = 3 * size;
  const auto rowAt = [](const Lane& lane, int t) -> const std::string* {   // the row a lane plays at tick t, or nothing
    const Placement* p = seq::placementAt(lane, t);
    if (!p) return nullptr;
    const Pattern* pattern = seq::patternOf(lane, p->pattern);
    const std::size_t row = static_cast<std::size_t>(t - p->start);
    return pattern && row < pattern->rows.size() ? &pattern->rows[row] : nullptr;
  };
  // the rows near the play position, looked up once (each lane's column is as wide as its widest of them; the font is monospaced)
  const int reach = static_cast<int>((max.y - min.y) / rowH / 2) + 1, span = 2 * reach + 1;
  const float advance = font->CalcTextSizeA(size, FLT_MAX, 0, "0").x;
  static std::vector<const std::string*> rows;   // lane by lane, `span` rows each (one buffer: no allocation per frame)
  static std::vector<float> widths;
  rows.assign(lanes.size() * static_cast<std::size_t>(span), nullptr);
  widths.assign(lanes.size(), 0.0f);
  float total = 0;
  for (std::size_t i = 0; i < lanes.size(); i++) {
    for (int k = -reach; k <= reach; k++) {
      const std::string* row = rowAt(*lanes[i], tick + k);
      rows[i * static_cast<std::size_t>(span) + static_cast<std::size_t>(k + reach)] = row;
      if (row) widths[i] = std::max(widths[i], advance * static_cast<float>(row->size()));
    }
    total += widths[i];
  }
  total += gap * static_cast<float>(lanes.size() - 1);
  const float midY = std::round((min.y + max.y) / 2 - rowH / 2);
  const float left = std::round((min.x + max.x - total) / 2);
  const float strength = (playing ? 1.0f : 0.55f) * settings().patternBackdrop * 2;   // (the setting's middle is the look it was made with)
  if (rowTop) *rowTop = midY;
  if (strength <= 0) return left + total;
  dl->PushClipRect(min, max, true);
  // a thin band behind the row playing now
  dl->AddRectFilled(ImVec2(min.x, midY - 2 * scale), ImVec2(max.x, midY + rowH - 2 * scale), textAlpha(std::min(255, static_cast<int>(5 * strength))));   // (fainter than the node tiles, so they stay apart)
  for (int k = -reach; k <= reach; k++) {
    const float y = midY + static_cast<float>(k) * rowH;
    const float fade = 1.0f - std::min(1.0f, std::abs(static_cast<float>(k)) / static_cast<float>(reach));
    const int alpha = std::min(255, static_cast<int>((k == 0 ? 70.0f : 12.0f + 26.0f * fade * fade) * strength));
    float x = left;
    for (std::size_t i = 0; i < lanes.size(); i++) {
      if (const std::string* row = rows[i * static_cast<std::size_t>(span) + static_cast<std::size_t>(k + reach)]) dl->AddText(font, size, ImVec2(x, y), textAlpha(alpha), row->c_str());
      x += widths[i] + gap;
    }
  }
  dl->PopClipRect();
  return left + total;
}

}  // namespace wax::app
