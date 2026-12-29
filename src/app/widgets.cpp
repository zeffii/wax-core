#include "app/widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app/config.h"
#include "app/theme.h"

namespace wax::app {
namespace {

double toUnit(double value, const SliderSpec& s) {
  if (s.max <= s.min) return 0;
  const double t = s.log && s.min > 0 && value > 0 ? std::log(value / s.min) / std::log(s.max / s.min) : (value - s.min) / (s.max - s.min);
  return std::clamp(t, 0.0, 1.0);
}

double fromUnit(double t, const SliderSpec& s) {
  t = std::clamp(t, 0.0, 1.0);
  const double v = s.log && s.min > 0 ? s.min * std::pow(s.max / s.min, t) : s.min + t * (s.max - s.min);
  return s.isInt ? std::round(v) : v;
}

}  // namespace

std::string valueText(double value, bool isInt) {
  char text[32];
  if (isInt) std::snprintf(text, sizeof text, "%d", static_cast<int>(std::lround(value)));
  else if (std::fabs(value) >= 1000) std::snprintf(text, sizeof text, "%.0f", value);
  else if (std::fabs(value) >= 100) std::snprintf(text, sizeof text, "%.1f", value);
  else if (std::fabs(value) >= 10) std::snprintf(text, sizeof text, "%.2f", value);
  else std::snprintf(text, sizeof text, "%.3f", value);
  return text;
}

SliderResult slider(const char* id, const char* label, double& value, const SliderSpec& spec) {
  SliderResult result;
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const bool oneLine = spec.labelWidth > 0;
  const float totalWidth = spec.width * scale;
  const float width = oneLine ? totalWidth - spec.labelWidth * scale - 26 * scale : totalWidth;   // the track's
  const float lineHeight = ImGui::GetTextLineHeight();
  const float trackHeight = oneLine ? lineHeight + 2 * scale : 16 * scale;
  const float labelWidth = spec.labelWidth * scale;

  ImGui::PushID(id);
  ImGui::BeginGroup();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  ImDrawList* draw = ImGui::GetWindowDrawList();

  // the track: one invisible button under the name line
  const ImVec2 track(origin.x + (oneLine ? labelWidth : 0), oneLine ? origin.y : origin.y + lineHeight + 2 * scale);
  ImGui::SetCursorScreenPos(track);
  ImGui::InvisibleButton("##slider", ImVec2(width, trackHeight));
  const bool hovered = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();
  result.active = active;

  if (active) {   // press jumps, drag moves: the value is where the pointer is
    const double wanted = fromUnit((ImGui::GetIO().MousePos.x - track.x) / width, spec);
    if (wanted != value) { value = wanted; result.changed = true; }
  }
  // (no wheel: scrolling a panel must never change a parameter it passes over)
  if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
    if (value != spec.def) { value = spec.def; result.changed = true; }
  }
  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("##type");
  if (ImGui::BeginPopup("##type")) {
    static char buffer[32];
    if (ImGui::IsWindowAppearing()) { std::snprintf(buffer, sizeof buffer, "%s", valueText(value, spec.isInt).c_str()); ImGui::SetKeyboardFocusHere(); }
    ImGui::SetNextItemWidth(90 * scale);
    if (ImGui::InputText("##value", buffer, sizeof buffer, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_AutoSelectAll)) {
      const double typed = std::clamp(std::atof(buffer), spec.min, spec.max);
      const double wanted = spec.isInt ? std::round(typed) : typed;
      if (wanted != value) { value = wanted; result.changed = true; }
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  // the drawing: a hairline, a faint fill up to the value, one thin bar at it
  const double unit = toUnit(value, spec);
  const float mid = track.y + trackHeight * 0.5f;
  const float x = track.x + width * static_cast<float>(unit);
  const ImU32 bar = active || hovered ? kWarm : kAccent;
  draw->AddRectFilled(ImVec2(track.x, mid - (oneLine ? 3 : 4) * scale), ImVec2(x, mid + (oneLine ? 3 : 4) * scale), accentAlpha(34));
  draw->AddLine(ImVec2(track.x, mid), ImVec2(track.x + width, mid), kLine, 1);
  draw->AddRectFilled(ImVec2(x - std::max(1.0f, scale), mid - (oneLine ? 5 : 7) * scale), ImVec2(x + std::max(1.0f, scale), mid + (oneLine ? 5 : 7) * scale), bar);

  // the name on the left, the value on the right
  draw->AddText(origin, kDimText, label);
  const std::string text = valueText(value, spec.isInt);
  draw->AddText(ImVec2(origin.x + totalWidth - ImGui::CalcTextSize(text.c_str()).x, origin.y), active ? kWarm : kDimText, text.c_str());

  ImGui::SetCursorScreenPos(ImVec2(origin.x, track.y + trackHeight));
  ImGui::Dummy(ImVec2(totalWidth, 1));
  ImGui::EndGroup();
  ImGui::PopID();
  return result;
}

void groupDivider(float height) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float scale = ImGui::GetStyle().FontScaleDpi;
  ImGui::GetWindowDrawList()->AddLine(ImVec2(at.x + 6 * scale, at.y), ImVec2(at.x + 6 * scale, at.y + height), kLine, 1);
  ImGui::Dummy(ImVec2(12 * scale, height));
}

bool textButton(const char* label, bool on, bool strongIdle) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const ImVec2 size = ImGui::CalcTextSize(label);
  ImGui::PushID(label);
  ImGui::InvisibleButton("##text", size);
  ImGui::PopID();
  const bool hovered = ImGui::IsItemHovered();
  if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  const ImU32 ink = on ? kAccent : hovered || strongIdle ? kText : kDimText;
  ImGui::GetWindowDrawList()->AddText(at, ink, label);
  if (strongIdle) ImGui::GetWindowDrawList()->AddText(ImVec2(at.x + 0.6f * ImGui::GetStyle().FontScaleDpi, at.y), ink, label);   // (a touch heavier: a thin face reads faint next to the filled transport icons)
  return ImGui::IsItemClicked();
}

bool flatButton(const char* label, bool enabled, ImU32 colour) {
  const float scale = ImGui::GetStyle().FontScaleDpi, padX = 9 * scale, height = 22 * scale;
  const ImVec2 at = ImGui::GetCursorScreenPos(), text = ImGui::CalcTextSize(label), size(text.x + 2 * padX, height);
  const bool pressed = ImGui::InvisibleButton(label, size) && enabled;
  const bool lit = enabled && ImGui::IsItemHovered();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const bool coloured = colour != 0 && enabled;
  const ImU32 fill = coloured ? withAlpha(colour, lit ? 255 : 205) : textAlpha(lit ? 34 : enabled ? 20 : 10);
  dl->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), fill, cornerRadius(3 * scale));
  raisedEdge(dl, at, ImVec2(at.x + size.x, at.y + size.y));
  dl->AddText(ImVec2(at.x + padX, at.y + (height - text.y) / 2), coloured ? IM_COL32_WHITE : enabled ? kText : textAlpha(80), label);
  return pressed;
}

bool menuRow(const char* label, const char* shortcut, float width, bool arrow) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float height = ImGui::GetTextLineHeight() + 2 * scale;
  ImGui::PushID(label);
  ImGui::InvisibleButton("##row", ImVec2(width, height));
  ImGui::PopID();
  const bool hovered = ImGui::IsItemHovered();
  if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddText(ImVec2(at.x, at.y + scale), hovered ? kAccent : kText, label);
  if (shortcut && *shortcut) dl->AddText(ImVec2(at.x + width - ImGui::CalcTextSize(shortcut).x, at.y + scale), kDimText, shortcut);
  if (arrow) dl->AddText(ImVec2(at.x + width - ImGui::CalcTextSize(">").x, at.y + scale), hovered ? kAccent : kText, ">");
  return ImGui::IsItemClicked();
}

float menuWidth(std::initializer_list<std::pair<const char*, const char*>> rows) {
  float widest = 0;
  for (const auto& [label, shortcut] : rows) widest = std::max(widest, ImGui::CalcTextSize(label).x + (shortcut && *shortcut ? 24 * ImGui::GetStyle().FontScaleDpi + ImGui::CalcTextSize(shortcut).x : 0.0f));
  return widest + 6 * ImGui::GetStyle().FontScaleDpi;
}

bool checkbox(const char* label, bool* value) {
  const ImGuiStyle& style = ImGui::GetStyle();
  const float full = ImGui::GetFrameHeight(), side = full * kTickScale, lift = (full - side) / 2;
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() + lift);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(style.FramePadding.x, std::max(0.0f, (side - ImGui::GetFontSize()) / 2)));
  const bool changed = ImGui::Checkbox(label, value);
  ImGui::PopStyleVar();
  return changed;   // (the row is a little shorter than a full-size tick box's; moving the cursor on instead would need an item to grow the window)
}

namespace {

constexpr float kHoldDelay = 0.7f;                         // seconds an arrow is held before it steps by itself
constexpr float kHoldFirstRate = 8, kHoldTopRate = 60;     // steps a second: at first (doubling every second), and at most
bool gSpinHeld = false;                                    // the last spinBox's step came from holding

// Whether the held arrow drawn last steps this frame. One mouse holds one arrow, so one count does for all of them.
bool holdSteps() {
  static float due = 1;   // the part of a step that has built up
  const float held = ImGui::GetIO().MouseDownDuration[ImGuiMouseButton_Left] - kHoldDelay;
  if (held < 0) { due = 1; return false; }   // (full, so the first step comes the moment the delay is over)
  due += std::min(kHoldTopRate, kHoldFirstRate * std::exp2(held)) * ImGui::GetIO().DeltaTime;
  if (due < 1) return false;
  due = std::min(due - 1, 1.0f);   // (after a slow frame it does not rush to catch up)
  return true;
}

}  // namespace

bool spinBoxHeld() { return gSpinHeld; }

int spinBox(const char* id, const char* text, float width) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const float h = ImGui::GetFrameHeight(), arrowW = 14 * scale;
  ImGui::PushID(id);
  const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + width, min.y + h);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 split(max.x - arrowW, (min.y + max.y) / 2);
  int step = 0;
  gSpinHeld = false;
  const auto arrow = [&](int direction) {   // the arrow just made: a click steps at once, holding it repeats
    if (ImGui::IsItemClicked()) step = direction;
    else if (ImGui::IsItemActive() && ImGui::IsItemHovered() && holdSteps()) { step = direction; gSpinHeld = true; }
  };
  ImGui::InvisibleButton("box", ImVec2(width - arrowW, h));
  if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0) step = ImGui::GetIO().MouseWheel > 0 ? 1 : -1;
  ImGui::SameLine(0, 0);
  ImGui::InvisibleButton("up", ImVec2(arrowW, h / 2));
  const bool upHot = ImGui::IsItemHovered(), upDown = ImGui::IsItemActive();
  arrow(1);
  ImGui::SetCursorScreenPos(ImVec2(split.x, split.y));
  ImGui::InvisibleButton("down", ImVec2(arrowW, h / 2));
  const bool downHot = ImGui::IsItemHovered(), downDown = ImGui::IsItemActive();
  arrow(-1);
  const float r = cornerRadius(3 * scale);
  dl->AddRectFilled(min, max, kField, r);
  if (themeIsSkin()) dl->AddRectFilled(min, ImVec2(split.x, max.y), kSheet);   // the value on a small screen of its own
  dl->AddRectFilled(ImVec2(split.x, min.y), ImVec2(max.x, split.y), upDown ? kSoft : upHot ? lineAlpha(120) : lineAlpha(60), r, ImDrawFlags_RoundCornersTopRight);
  dl->AddRectFilled(split, max, downDown ? kSoft : downHot ? lineAlpha(120) : lineAlpha(60), r, ImDrawFlags_RoundCornersBottomRight);
  const float cx = split.x + arrowW / 2, a = 2.6f * scale;
  const float uy = (min.y + split.y) / 2, dy = (split.y + max.y) / 2;
  dl->AddTriangleFilled(ImVec2(cx - a, uy + a * 0.6f), ImVec2(cx + a, uy + a * 0.6f), ImVec2(cx, uy - a * 0.8f), kText);
  dl->AddTriangleFilled(ImVec2(cx - a, dy - a * 0.6f), ImVec2(cx + a, dy - a * 0.6f), ImVec2(cx, dy + a * 0.8f), kText);
  sunkenEdge(dl, min, ImVec2(split.x, max.y));
  raisedEdge(dl, ImVec2(split.x, min.y), ImVec2(max.x, split.y));
  raisedEdge(dl, split, max);
  const ScreenInk ink;
  const ImVec2 size = ImGui::CalcTextSize(text);
  dl->AddText(ImVec2(max.x - arrowW - (themeIsSkin() ? 3 : 6) * scale - size.x, min.y + (h - size.y) / 2), kText, text);   // the value, right-aligned
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(max.x, min.y));
  ImGui::Dummy(ImVec2(0, h));
  return step;
}

void addAreaFilled(ImDrawList* dl, const ImVec2* points, int count, ImU32 colour) {
  const ImDrawListFlags flags = dl->Flags;
  dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
  dl->AddConcavePolyFilled(points, count, colour);
  dl->Flags = flags;
}

void helpMark(const char* text) {
  const float line = ImGui::GetTextLineHeight(), r = line * 0.42f;
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton("##help", ImVec2(line, line));
  const bool hover = ImGui::IsItemHovered();
  const ImU32 ink = hover ? kText : kDimText;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 centre(at.x + line / 2, at.y + line / 2);
  dl->AddCircle(centre, r, ink, 16, 1.0f);
  const ImVec2 q = ImGui::CalcTextSize("?");
  dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.8f, ImVec2(centre.x - q.x * 0.4f, centre.y - q.y * 0.4f), ink, "?");
  if (hover) { ImGui::SetTooltip("%s", text); }
}

void setCodeTextSize(float size) {
  size = std::clamp(size, 0.5f, 3.0f);
  if (size == settings().codeText) return;
  settings().codeText = size;
  saveSettings();
}

void pushLiftedGround() {
  const ImVec4 bg = ImGui::ColorConvertU32ToFloat4(kBg), accent = ImGui::ColorConvertU32ToFloat4(kAccent);
  const auto mix = [](float a, float b) { return a + (b - a) * 0.12f; };
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(mix(bg.x, accent.x), mix(bg.y, accent.y), mix(bg.z, accent.z), 1));
}
void popLiftedGround() { ImGui::PopStyleColor(); }

void drawHatchedShadow() {
  const float scale = ImGui::GetStyle().FontScaleDpi, drop = std::round(12 * scale), step = 4 * scale;
  const ImVec2 lo = ImGui::GetWindowPos(), size = ImGui::GetWindowSize(), hi(lo.x + size.x, lo.y + size.y);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  // an L beside the window: the strip under it, then the one at its right
  const ImVec2 strips[2][2] = {{ImVec2(lo.x + drop, hi.y), ImVec2(hi.x + drop, hi.y + drop)}, {ImVec2(hi.x, lo.y + drop), ImVec2(hi.x + drop, hi.y)}};
  dl->PushClipRectFullScreen();   // (it lies outside the window)
  for (const auto& [from, to] : strips) {
    dl->PushClipRect(from, to, true);
    dl->AddRectFilled(from, to, kBg);
    // lines that rise to the right, on one grid for both strips so they meet at the corner
    const float first = std::floor((from.x + from.y - lo.x - lo.y) / step) * step + lo.x + lo.y;
    for (float sum = first; sum < to.x + to.y; sum += step) dl->AddLine(ImVec2(sum - to.y, to.y), ImVec2(sum - from.y, from.y), textAlpha(150), std::max(1.0f, scale));
    dl->PopClipRect();
  }
  dl->PopClipRect();
}

void drawRaisedWindow() {
  const ImVec2 lo = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->PushClipRect(lo, ImVec2(lo.x + size.x, lo.y + size.y), false);
  raisedEdge(dl, lo, ImVec2(lo.x + size.x, lo.y + size.y));
  dl->PopClipRect();
}

void pushReadingText() {
  ImGuiIO& io = ImGui::GetIO();
  if (io.KeyCtrl && io.MouseWheel != 0 && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)) {
    settings().helpText = std::clamp(settings().helpText * (io.MouseWheel > 0 ? 1.1f : 1.0f / 1.1f), 0.7f, 3.0f);
    saveSettings();
    io.MouseWheel = 0;
  }
  ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * settings().helpText);
}
void popReadingText() { ImGui::PopFont(); }

void codeTextSizeKeys(bool hasKeyboard) {
  const ImGuiIO& io = ImGui::GetIO();
  if (!hasKeyboard || !io.KeyCtrl || io.KeyAlt) return;
  if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd)) setCodeTextSize(settings().codeText + 0.1f);
  if (ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract)) setCodeTextSize(settings().codeText - 0.1f);
  if (ImGui::IsKeyPressed(ImGuiKey_0, false) || ImGui::IsKeyPressed(ImGuiKey_Keypad0, false)) setCodeTextSize(1.0f);
}

}  // namespace wax::app
