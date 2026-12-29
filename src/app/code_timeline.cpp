#include "app/code_timeline.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "app/theme.h"

namespace wax::app {
namespace {

constexpr float kHead = 15, kPlainHead = 3, kLabel = 58, kGap = 4, kRowLine = 16;   // the bar numbers' line, the track names' column, the space between rows, a one-pitch row (before scaling)
constexpr float kNamesShare = 0.7f / 3.7f;                       // how much of a chord row its chords' names take, at the top

// #rrggbb
ImU32 colourOf(const std::string& hex) {
  const unsigned long v = hex.size() == 7 ? std::strtoul(hex.c_str() + 1, nullptr, 16) : 0x888888ul;
  return IM_COL32((v >> 16) & 255, (v >> 8) & 255, v & 255, 255);
}

// A one-pitch row is one line, a row with several three (and a bit more for the chords' names), a curve one and a half, all shrunk alike to fit `room`.
std::vector<float> rowHeights(const std::vector<TimelineRow>& rows, float room, float line) {
  std::vector<float> lines;
  float total = 0;
  for (const TimelineRow& r : rows) { lines.push_back(!r.line.empty() ? 1.5f : (r.lo == r.hi ? 1.0f : 3.0f) + (r.chords ? 0.7f : 0.0f)); total += lines.back(); }
  const float unit = std::min(line, room / std::max(1.0f, total));
  for (float& n : lines) n *= unit;
  return lines;
}

// A parameter's curve in its row, filled faintly down to the row's foot. `xOf` places a tick.
template <typename XOf>
void drawCurve(ImDrawList* dl, const TimelineRow& row, float y, float h, float scale, const XOf& xOf) {
  std::vector<ImVec2> line;
  for (const auto& [tick, height] : row.line) line.emplace_back(xOf(tick), y + 2 * scale + (1 - height) * (h - 4 * scale));
  for (std::size_t i = 1; i < line.size(); i++) {   // (in upright slices: the outline is no convex shape)
    if (line[i].x > line[i - 1].x) dl->AddQuadFilled(line[i - 1], line[i], ImVec2(line[i].x, y + h), ImVec2(line[i - 1].x, y + h), withAlpha(row.colour, 45));
  }
  dl->AddPolyline(line.data(), static_cast<int>(line.size()), withAlpha(row.colour, 240), 0, std::max(1.0f, 1.3f * scale));
}

struct Place { float y, h; };
// Where a note lies in its row of height `h`.
Place placeOf(const TimelineRow& row, int note, float h, float scale) {
  const float names = row.chords ? h * kNamesShare : 0;
  if (row.lo == row.hi) return {names, h - names};
  const float tall = std::max(4 * scale, (h - names) / static_cast<float>(row.hi - row.lo + 1));
  return {names + static_cast<float>(row.hi - note) / static_cast<float>(row.hi - row.lo) * (h - names - tall), tall};
}

}  // namespace

std::vector<TimelineRow> readTimeline(const Json& rows) {
  std::vector<TimelineRow> out;
  if (!rows.is_array()) return out;
  for (const Json& r : rows) {
    TimelineRow row;
    row.label = r.value("label", std::string());
    row.muted = r.value("muted", false);
    row.chords = r.value("chords", false);
    row.lo = r.value("lo", 0);
    row.hi = r.value("hi", 0);
    row.range = r.value("range", std::string());
    row.colour = colourOf(r.value("colour", std::string()));
    row.line = r.value("line", std::vector<std::pair<double, float>>());
    row.values = r.value("points", std::vector<std::pair<double, std::string>>());
    for (const Json& b : r.value("blocks", Json::array())) {
      row.blocks.push_back({b.value("at", 0.0), b.value("end", 0.0), b.value("notes", std::vector<int>()), b.value("vel", 1.0f), colourOf(b.value("colour", std::string())),
                            b.value("chord", std::string()), b.value("say", std::string()), b.value("locs", std::vector<std::pair<int, int>>())});
    }
    out.push_back(std::move(row));
  }
  return out;
}

float timelineHeight(const std::vector<TimelineRow>& rows, float room, const TimelineLook& look) {
  if (rows.empty()) return 0;
  const float scale = ImGui::GetStyle().FontScaleDpi * look.zoom;
  float height = (look.plain ? kPlainHead : kHead) * scale;
  for (const float h : rowHeights(rows, room, kRowLine * scale)) height += h + kGap * scale;
  return std::ceil(height);
}

void drawTimeline(const std::vector<TimelineRow>& rows, int ticks, int barTicks, int beatTicks, float room, double playhead, int caret, const TimelineLook& look) {
  if (rows.empty() || ticks <= 0 || barTicks <= 0 || beatTicks <= 0) return;
  const float scale = ImGui::GetStyle().FontScaleDpi * look.zoom, head = (look.plain ? kPlainHead : kHead) * scale, label = look.plain && rows.size() < 2 ? 0 : kLabel * scale, gap = kGap * scale;
  const std::vector<float> heights = rowHeights(rows, room, kRowLine * scale);
  const ImVec2 at = ImGui::GetCursorScreenPos(), size(std::max(label + 40 * scale, ImGui::GetContentRegionAvail().x), timelineHeight(rows, room, look));
  ImGui::InvisibleButton("##codetimeline", size);
  const bool hovered = ImGui::IsItemHovered();
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  ImFont* font = ImGui::GetFont();
  const float textSize = 10 * scale, left = at.x + label, right = at.x + size.x - 2 * scale, bottom = at.y + size.y - gap;
  const auto xOf = [&](double tick) { return left + static_cast<float>(tick / ticks) * (right - left); };
  const ScreenInk ink;
  if (themeIsSkin()) dl->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), kSheet);
  dl->PushClipRect(at, ImVec2(at.x + size.x, at.y + size.y), true);

  // the rows' beds and names
  float y = at.y + head;
  for (std::size_t i = 0; i < rows.size(); i++) {
    dl->AddRectFilled(ImVec2(left, y), ImVec2(right, y + heights[i]), textAlpha(15));
    dl->PushClipRect(ImVec2(at.x, y), ImVec2(left - 4 * scale, y + heights[i]), true);
    const bool ranged = !rows[i].line.empty() && heights[i] >= 19 * scale;   // room for the values a curve moves between, under its name
    dl->AddText(font, textSize, ImVec2(at.x + 2 * scale, ranged ? y : y + std::min(heights[i] / 2, 9 * scale) - textSize / 2), textAlpha(rows[i].muted ? 90 : 190), rows[i].label.c_str());
    if (ranged) dl->AddText(font, 9 * scale, ImVec2(at.x + 2 * scale, y + 11 * scale), textAlpha(130), rows[i].range.c_str());
    dl->PopClipRect();
    y += heights[i] + gap;
  }
  // the beats and the bars, the bars numbered from 0 (as the code counts them)
  const float beatWidth = xOf(beatTicks) - left, barWidth = xOf(barTicks) - left;
  if (beatWidth > 7 * scale) for (int t = 0; t < ticks; t += beatTicks) dl->AddRectFilled(ImVec2(std::round(xOf(t)), at.y + head), ImVec2(std::round(xOf(t)) + 1, bottom), textAlpha(23));
  const int every = std::max(1, static_cast<int>(std::ceil(18 * scale / barWidth)));   // (numbers no closer than they can be read)
  for (int b = 0; b * barTicks <= ticks; b++) {
    const float x = std::round(xOf(b * barTicks));
    dl->AddRectFilled(ImVec2(x, std::max(at.y, at.y + head - 4 * scale)), ImVec2(x + 1, bottom), textAlpha(76));
    if (!look.plain && b % every == 0 && b * barTicks < ticks) dl->AddText(font, textSize, ImVec2(x + 3 * scale, at.y), textAlpha(153), std::to_string(b).c_str());
  }
  // the notes
  const TimelineBlock* under = nullptr;
  const TimelineRow* curve = nullptr;   // or the curve
  bool exact = false;   // the pointer is on one of the block's notes, not only in its time
  y = at.y + head;
  for (std::size_t i = 0; i < rows.size(); i++) {
    const TimelineRow& row = rows[i];
    const float h = heights[i];
    const std::string* last = nullptr;
    if (!row.line.empty()) {
      drawCurve(dl, row, y, h, scale, xOf);
      if (hovered && mouse.x >= left && mouse.x < right && mouse.y >= y && mouse.y < y + h) curve = &row;
    }
    for (const TimelineBlock& b : row.blocks) {
      const float x = xOf(b.at), x1 = x + std::max(2.0f, xOf(b.end) - x - 1);
      const bool on = playhead >= 0 && b.at <= playhead && playhead < b.end;
      const bool inTime = hovered && mouse.x >= x && mouse.x < x1 && mouse.y >= y && mouse.y < y + h;
      if (inTime && !under) under = &b;
      if (row.chords && !b.chord.empty()) dl->AddRectFilled(ImVec2(x, y), ImVec2(x1, y + h), withAlpha(b.colour, on ? 102 : 51));   // the whole chord as one block, its notes over it
      for (const int n : b.notes) {
        const Place p = placeOf(row, n, h, scale);
        dl->AddRectFilled(ImVec2(x, y + p.y), ImVec2(x1, y + p.y + std::max(2.0f, p.h - 1)), withAlpha(b.colour, on ? 255 : static_cast<int>(255 * (0.35f + 0.4f * b.vel))));
        if (look.edges && x1 - x > 5 * scale) dl->AddRectFilled(ImVec2(x, y + p.y), ImVec2(x + 2.5f * scale, y + p.y + std::max(2.0f, p.h - 1)), withAlpha(b.colour, static_cast<int>(255 * (0.35f + 0.65f * b.vel))));
        if (inTime && !exact && mouse.y >= y + p.y - 1 && mouse.y <= y + p.y + p.h + 1) { under = &b; exact = true; }
      }
      if (row.chords && x1 - x > 12 * scale && !(last && *last == b.chord)) {   // a chord's name, where it changes
        dl->PushClipRect(ImVec2(x, y), ImVec2(x1, y + h), true);
        dl->AddText(font, textSize, ImVec2(x + 2 * scale, y + h * kNamesShare / 2 - textSize / 2), textAlpha(230), b.chord.c_str());
        dl->PopClipRect();
      }
      last = &b.chord;
    }
    if (caret >= 0) {   // what the step under the text caret plays
      for (const TimelineBlock& b : row.blocks) {
        if (std::none_of(b.locs.begin(), b.locs.end(), [&](const std::pair<int, int>& loc) { return caret >= loc.first && caret <= loc.second; })) continue;
        const float x = xOf(b.at), x1 = x + std::max(2.0f, xOf(b.end) - x - 1);
        for (const int n : b.notes) {
          const Place p = placeOf(row, n, h, scale);
          const ImVec2 lo(x, y + p.y), hi(x1, y + p.y + std::max(2.0f, p.h - 1));
          dl->AddRectFilled(lo, hi, b.colour);
          dl->AddRect(ImVec2(lo.x - 1, lo.y - 1), ImVec2(hi.x + 1, hi.y + 1), kText);
        }
      }
    }
    y += h + gap;
  }
  if (playhead >= 0) dl->AddRectFilled(ImVec2(xOf(playhead), at.y + head - 4 * scale), ImVec2(xOf(playhead) + std::max(1.0f, scale), bottom), kRec);
  dl->PopClipRect();
  if (under) ImGui::SetTooltip("%s", under->say.c_str());
  else if (curve) {
    const double tick = (mouse.x - left) / (right - left) * ticks;
    const std::string* value = nullptr;
    for (const auto& [from, text] : curve->values) if (from <= tick) value = &text;
    const int inBar = static_cast<int>(tick) % barTicks;
    ImGui::SetTooltip("%s  %s   bar %d, beat %d", curve->label.c_str(), value ? value->c_str() : "", static_cast<int>(tick) / barTicks, inBar / beatTicks + 1);
  }
}

}  // namespace wax::app
