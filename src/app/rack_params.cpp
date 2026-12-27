#include "app/rack_params.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "app/config.h"
#include "app/param_panel.h"
#include "app/rack_controls.h"
#include "app/slider_ticks.h"
#include "app/theme.h"
#include "app/units.h"

namespace wax::app {
namespace {

constexpr float kDragLength = 160;    // points of mouse travel for a dial's whole range
constexpr float kSmallestCell = 50;
constexpr float kControlY = 26, kValueY = 40;   // from the cell's top: the control's middle, and the value's top

void textCentred(ImDrawList* dl, float x, float y, const std::string& text, ImU32 ink) {
  dl->AddText(ImVec2(std::floor(x - ImGui::CalcTextSize(text.c_str()).x / 2), std::floor(y)), ink, text.c_str());
}

// Where a dial being dragged has got to, as a value.
double draggedValue(RackDrag& drag, const Document& doc, const GraphNode& node, const ParamSpec& spec, float scale) {
  const ImGuiIO& io = ImGui::GetIO();
  drag.position = std::clamp(drag.position - io.MouseDelta.y / (kDragLength * scale) * (io.KeyShift ? 0.2 : 1.0), 0.0, 1.0);
  double position = drag.position;
  const TimeKind kind = spec.isInt ? TimeKind::None : timeKind(node.type, spec.name);
  if (kind != TimeKind::None && settings().tickSnap && !io.KeyAlt && !io.KeyShift) {   // a time lands on a song tick when it is close, as on the sliders
    const Song& song = doc.project().song;
    const double tickMs = 60000 / (std::max(1.0, song.bpm) * std::max(1, song.ticksPerBeat));
    const auto marks = tickMarks(kind, spec.min, spec.max, isLogParam(spec), [&](double v) { return paramToUnit(spec, v); }, tickMs, song.ticksPerBeat, kDragLength);
    if (const auto mark = snapTo(marks, position, kDragLength)) position = mark->pos;
  }
  return paramFromUnit(spec, position);
}

}  // namespace

DialMove dragDial(RackDrag& drag, const Document& doc, const GraphNode& node, const ParamSpec& spec, double value) {
  DialMove move;
  move.value = value;
  if (ImGui::IsItemActivated()) drag = {paramToUnit(spec, value), false};
  if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
    move.value = spec.def;
    drag = {paramToUnit(spec, spec.def), false};
  } else if (ImGui::IsItemActive() && ImGui::GetIO().MouseDelta.y != 0) {
    move.value = draggedValue(drag, doc, node, spec, ImGui::GetStyle().FontScaleDpi);
    move.fold = drag.changed;
  }
  move.moved = move.value != value;
  return move;
}

float rackCellWidth(const RackSection& section, float scale) {
  float width = kSmallestCell * scale;
  for (const RackCell& cell : section.cells) width = std::max(width, (ImGui::CalcTextSize(cell.label.c_str()).x + 6 * scale) / static_cast<float>(cell.span));
  return std::ceil(width);
}

bool drawRackParam(RackDrag& drag, Document& doc, const Engine& engine, const std::string& instrumentId, const GraphNode& node, const RackCell& cell,
                   ImVec2 at, float width, bool unitOff) {
  const bool off = unitOff || isIdleParam(engine, instrumentId, node, *cell.spec);
  const Instrument* instrument = doc.project().findInstrument(instrumentId);
  if (!instrument) return false;
  const ParamSpec& spec = *cell.spec;
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const ParamLinks links = paramLinks(*instrument, node, spec.name);
  const double value = liveParam(engine, instrumentId, node, spec);
  const std::vector<std::string>& names = choicesOf(node.type, spec.name);
  const int chosen = static_cast<int>(std::lround(value - spec.min)), choices = static_cast<int>(names.size());
  const float middle = at.x + width / 2, controlY = at.y + kControlY * scale;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  double next = value;
  bool changed = false, fold = false;

  ImGui::PushID(spec.name.c_str());
  ImGui::SetCursorScreenPos(at);
  ImGui::InvisibleButton("control", ImVec2(width, (kRackRow - 4) * scale));
  const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive(), pressed = ImGui::IsItemClicked();
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const RackLook look{scale, off, links.exposed != nullptr};

  // ---- the control ----
  if (cell.control == RackControl::Dial) {
    const DialMove move = dragDial(drag, doc, node, spec, value);
    next = move.value;
    fold = move.fold;
    drawRackDial(dl, ImVec2(middle, controlY), static_cast<float>(paramToUnit(spec, next)), isBipolar(spec), look);
  } else if (cell.control == RackControl::Toggle) {
    const bool on = value - spec.min >= 0.5;
    if (pressed) next = on ? spec.min : spec.max;
    drawRackToggle(dl, ImVec2(middle, controlY), next - spec.min >= 0.5, look);
  } else if (cell.control == RackControl::Waves) {
    const float cellW = kWaveCell * scale, left = std::floor(middle - cellW * static_cast<float>(choices) / 2);
    const ImVec2 min(left - scale, controlY - 9 * scale), max(left + cellW * static_cast<float>(choices) + scale, controlY + 9 * scale);
    if (pressed && mouse.x >= min.x && mouse.x < max.x && mouse.y >= min.y && mouse.y < max.y) next = spec.min + std::clamp(static_cast<int>((mouse.x - left) / cellW), 0, choices - 1);
    dl->AddRectFilled(min, max, rackColours().well, 3 * scale);
    for (int i = 0; i < choices; i++) {
      const bool lit = i == static_cast<int>(std::lround(next - spec.min));
      const float x = left + cellW * static_cast<float>(i);
      if (lit) dl->AddRectFilled(ImVec2(x, min.y + scale), ImVec2(x + cellW, max.y - scale), rackInk(look), 2 * scale);
      drawWaveShape(dl, ImVec2(x + cellW / 2, controlY), names[static_cast<std::size_t>(i)], lit ? kHiFg : off ? kDimText : kSoft, scale);
    }
  } else {   // a list: its box, and a dot for each choice under it
    const float boxW = width - 8 * scale;
    const ImVec2 min(std::floor(middle - boxW / 2), std::floor(controlY - 9 * scale)), max(min.x + boxW, min.y + 17 * scale);
    const float dotsY = at.y + (kValueY + 6) * scale, gap = std::min(6 * scale, boxW / static_cast<float>(std::max(1, choices)));
    const float firstDot = middle - gap * static_cast<float>(choices - 1) / 2;
    if (pressed && mouse.y > max.y + 2 * scale) next = spec.min + std::clamp(static_cast<int>(std::lround((mouse.x - firstDot) / gap)), 0, choices - 1);
    else if (pressed && mouse.y >= min.y) ImGui::OpenPopup("names");
    ImGui::SetNextWindowPos(ImVec2(min.x, max.y + 2 * scale));   // (under the box; ImGui moves it up when the window ends there)
    if (ImGui::BeginPopup("names")) {
      for (int i = 0; i < choices; i++) if (ImGui::Selectable(names[static_cast<std::size_t>(i)].c_str(), i == chosen)) next = spec.min + i;
      ImGui::EndPopup();
    }
    const int now = std::clamp(static_cast<int>(std::lround(next - spec.min)), 0, choices - 1);
    drawRackList(dl, min, max, names[static_cast<std::size_t>(now)], look);
    for (int i = 0; i < choices; i++) dl->AddCircleFilled(ImVec2(firstDot + gap * static_cast<float>(i), dotsY), 1.5f * scale, i == now ? rackInk(look) : rackColours().track);
  }

  if (next != value) {
    doc.apply(std::make_unique<SetParam>(instrumentId, node.id, spec.name, next), fold);
    drag.changed = active && cell.control == RackControl::Dial;
    changed = true;
  }

  // ---- its name, and its value under it ----
  textCentred(dl, middle, at.y, cell.label, off ? kDimText : look.column ? kWarm : kSoft);
  const float nameW = ImGui::CalcTextSize(cell.label.c_str()).x;
  float mark = middle - nameW / 2 - 4 * scale;   // a small dot before the name: blue, a pattern command writes it; accent, it has a port
  for (const auto& [shown, colour] : {std::pair<bool, ImU32>{links.command != nullptr, kInfo}, {links.port, kAccent}}) {
    if (!shown) continue;
    dl->AddCircleFilled(ImVec2(mark, at.y + ImGui::GetTextLineHeight() / 2), 1.8f * scale, colour);
    mark -= 5 * scale;
  }
  const std::string valueText = displayValue(node.type, spec, next);
  if (cell.control != RackControl::List) textCentred(dl, middle, at.y + kValueY * scale, valueText, off ? kDimText : kText);

  if (hovered && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && mouse.y < at.y + ImGui::GetTextLineHeight()) paramTooltip(node.type, spec);
  if (paramMenu(doc, instrumentId, node, spec, links, valueText)) changed = true;
  ImGui::PopID();
  return changed;
}

}  // namespace wax::app
