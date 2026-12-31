#include "app/rack_controls.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "app/theme.h"

namespace wax::app {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kDialFrom = 0.75f * kPi, kDialSweep = 1.5f * kPi;   // from lower left round to lower right

// The tint of a helper's plate: the orange the node bank gives the control nodes, or blue on a theme whose own ground is warm (red, amber).
ImU32 helperTint() {
  const int r = kBg & 0xFF, b = (kBg >> 16) & 0xFF;
  return 2 * r > 3 * b ? kInfo : IM_COL32(239, 159, 39, 255);
}

ImU32 mixed(ImU32 a, ImU32 b, float t) {
  const ImVec4 x = ImGui::ColorConvertU32ToFloat4(a), y = ImGui::ColorConvertU32ToFloat4(b);
  return ImGui::ColorConvertFloat4ToU32(ImVec4(x.x + (y.x - x.x) * t, x.y + (y.y - x.y) * t, x.z + (y.z - x.z) * t, 1));
}

void strokeArc(ImDrawList* dl, ImVec2 centre, float radius, float from, float to, ImU32 colour, float width) {
  if (to < from) std::swap(from, to);
  if (to - from < 0.004f) return;
  dl->PathArcTo(centre, radius, kDialFrom + kDialSweep * from, kDialFrom + kDialSweep * to, 32);
  dl->PathStroke(colour, 0, width);
}

}  // namespace

RackColours rackColours() {
  const ImU32 white = IM_COL32(255, 255, 255, 255), black = IM_COL32(0, 0, 0, 255);
  if (themeIsSkin() && themeIsLight())   // the skin's panels: plates in the panels' colour, pale caps
    return {kPanel, mixed(kPanel, white, 0.22f), kField, mixed(kBg, black, 0.42f), mixed(kPanel, white, 0.45f), mixed(kPanel, white, 0.4f), mixed(kBg, black, 0.25f)};
  if (themeIsLight())
    return {mixed(kBg, white, 0.38f), mixed(kBg, white, 0.6f), mixed(kBg, white, 0.72f), mixed(kBg, black, 0.3f), mixed(kBg, white, 0.85f), mixed(kBg, white, 0.75f), mixed(kBg, black, 0.18f)};
  return {mixed(kBg, kText, 0.085f), mixed(kBg, kText, 0.155f), mixed(kBg, black, 0.32f), mixed(kBg, black, 0.55f), mixed(kBg, kText, 0.25f), mixed(kBg, kText, 0.24f), mixed(kBg, kText, 0.3f)};
}

ImU32 rackInk(const RackLook& look) { return look.off ? kDimText : look.column ? kWarm : kAccent; }

void drawRackDial(ImDrawList* dl, ImVec2 centre, float unit, bool bipolar, const RackLook& look) {
  const RackColours colours = rackColours();
  const float s = look.scale, ring = 12.5f * s, cap = 8.8f * s;
  strokeArc(dl, centre, ring, 0, 1, colours.track, 2.4f * s);
  strokeArc(dl, centre, ring, bipolar ? 0.5f : 0, unit, rackInk(look), 2.4f * s);
  dl->AddCircleFilled(ImVec2(centre.x, centre.y + 0.9f * s), cap, colours.edge);
  dl->AddCircleFilled(centre, cap, colours.cap);
  const float angle = kDialFrom + kDialSweep * unit;
  const ImVec2 way(std::cos(angle), std::sin(angle));
  dl->AddLine(ImVec2(centre.x + way.x * 2.5f * s, centre.y + way.y * 2.5f * s), ImVec2(centre.x + way.x * 7.4f * s, centre.y + way.y * 7.4f * s), look.off ? kDimText : kText, 1.7f * s);
}

void drawRackToggle(ImDrawList* dl, ImVec2 centre, bool on, const RackLook& look) {
  const RackColours colours = rackColours();
  const float s = look.scale;
  const ImVec2 min(centre.x - 12 * s, centre.y - 6.5f * s), max(centre.x + 12 * s, centre.y + 6.5f * s);
  dl->AddRectFilled(min, max, on ? rackInk(look) : colours.well, 3 * s);
  if (!on) dl->AddRect(min, max, colours.track, 3 * s);
  const float x = on ? centre.x + 1 * s : centre.x - 10.5f * s;
  dl->AddRectFilled(ImVec2(x, centre.y - 5 * s), ImVec2(x + 9.5f * s, centre.y + 5 * s), !on ? kSoft : themeIsLight() ? colours.well : kText, 2 * s);
}

void drawWaveShape(ImDrawList* dl, ImVec2 centre, const std::string& name, ImU32 ink, float scale) {
  std::vector<ImVec2> points;   // -6..6 across, up is minus, 4 high each way
  if (name == "triangle") points = {{-6, 4}, {-3, -4}, {3, 4}, {6, -4}};
  else if (name == "saw" || name == "ramp") points = {{-6, 4}, {0, -4}, {0, 4}, {6, -4}, {6, 4}};
  else if (name == "saw down") points = {{-6, 4}, {-6, -4}, {0, 4}, {0, -4}, {6, 4}};
  else if (name == "square") points = {{-6, 4}, {-6, -4}, {0, -4}, {0, 4}, {6, 4}, {6, -4}};
  else if (name == "pulse") points = {{-6, 4}, {-6, -4}, {-3, -4}, {-3, 4}, {3, 4}, {3, -4}, {6, -4}, {6, 4}};
  else if (name == "noise") points = {{-6, 0}, {-4, -3}, {-2.5f, 3}, {-1, -4}, {1, 2}, {2.5f, -2}, {4, 4}, {6, -1}};
  else if (name == "random") points = {{-6, 2}, {-3, 2}, {-3, -4}, {0, -4}, {0, 0}, {3, 0}, {3, -2}, {6, -2}};
  else {   // sine, half sine
    const bool half = name == "half sine";
    for (int i = 0; i <= 16; i++) {
      const float wave = std::sin(static_cast<float>(i) / 16 * 2 * kPi);
      points.push_back(ImVec2(-6 + 12 * static_cast<float>(i) / 16, half ? 3 - 7 * std::max(0.0f, wave) : -4 * wave));
    }
  }
  for (ImVec2& p : points) p = ImVec2(centre.x + p.x * scale, centre.y + p.y * scale);
  dl->AddPolyline(points.data(), static_cast<int>(points.size()), ink, 0, std::max(1.0f, 1.3f * scale));
}

void drawRackList(ImDrawList* dl, ImVec2 min, ImVec2 max, const std::string& name, const RackLook& look) {
  const float s = look.scale;
  dl->AddRectFilled(min, max, rackColours().well, cornerRadius(3 * s));
  sunkenEdge(dl, min, max);
  const float y = std::floor((min.y + max.y - ImGui::GetTextLineHeight()) / 2);
  dl->PushClipRect(min, ImVec2(max.x - 13 * s, max.y), true);
  dl->AddText(ImVec2(min.x + 5 * s, y), look.off ? kDimText : look.column ? kWarm : kText, name.c_str());
  dl->PopClipRect();
  const ImVec2 arrow[3] = {{max.x - 11 * s, min.y + 7 * s}, {max.x - 8 * s, min.y + 10 * s}, {max.x - 5 * s, min.y + 7 * s}};
  dl->AddPolyline(arrow, 3, kSoft, 0, std::max(1.0f, 1.3f * s));
}

void drawRackPlate(ImDrawList* dl, ImVec2 min, ImVec2 max, float headerHeight, float scale, bool helper) {
  RackColours colours = rackColours();
  if (helper) {
    colours.face = mixed(colours.face, helperTint(), 0.08f);
    colours.header = mixed(colours.header, helperTint(), 0.18f);
  }
  const float round = cornerRadius(5 * scale);
  dl->AddRectFilled(ImVec2(min.x, min.y + 1.5f * scale), ImVec2(max.x, max.y + 1.5f * scale), colours.edge, round);
  dl->AddRectFilled(min, max, colours.face, round);
  if (headerHeight > 0) {
    dl->AddRectFilled(min, ImVec2(max.x, min.y + headerHeight), colours.header, round, ImDrawFlags_RoundCornersTop);
    dl->AddRectFilled(ImVec2(min.x, min.y + headerHeight), ImVec2(max.x, min.y + headerHeight + 1), withAlpha(colours.edge, 150));
  }
  dl->AddRectFilled(ImVec2(min.x + round, min.y), ImVec2(max.x - round, min.y + 1), colours.highlight);
  raisedEdge(dl, min, max);
}

void drawRackVeil(ImDrawList* dl, ImVec2 min, ImVec2 max, float scale) { dl->AddRectFilled(min, max, withAlpha(rackColours().face, 90), cornerRadius(5 * scale)); }

void drawRackLight(ImDrawList* dl, ImVec2 centre, bool on, float scale) {
  const RackColours colours = rackColours();
  dl->AddCircleFilled(centre, 4 * scale, on ? kAccent : colours.well);
  dl->AddCircle(centre, 4 * scale, on ? colours.edge : colours.track, 0, std::max(1.0f, scale));
}

float drawTextUpwards(ImDrawList* dl, ImVec2 bottom, const std::string& text, ImU32 ink) {
  const ImVec2 size = ImGui::CalcTextSize(text.c_str());
  // written flat with its left end at `bottom`, then turned a quarter round that point (whole pixels, so the glyphs stay crisp)
  const ImVec2 pivot(std::floor(bottom.x), std::floor(bottom.y));
  const int first = dl->VtxBuffer.Size;
  dl->PushClipRectFullScreen();   // (it is clipped as it is turned out, not as it is first written)
  dl->AddText(ImVec2(pivot.x, pivot.y - std::floor(size.y / 2)), ink, text.c_str());
  dl->PopClipRect();
  for (int i = first; i < dl->VtxBuffer.Size; i++) {
    ImVec2& p = dl->VtxBuffer[i].pos;
    p = ImVec2(pivot.x + (p.y - pivot.y), pivot.y - (p.x - pivot.x));
  }
  return size.x;
}

}  // namespace wax::app
