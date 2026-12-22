#include "app/matrix_window.h"

#include <cmath>
#include <cstdio>

#include "app/node_help.h"
#include "app/theme.h"
#include "app/units.h"
#include "app/widgets.h"
#include "core/node_registry.h"
#include "nodes/orrery_matrix.h"

namespace wax::app {
namespace {

using namespace orrery;

const char* const kNothing = "-";

const char* const kAbout =
    "Each row moves one parameter by one source. An amount of 100% covers the parameter's whole range; the text beside it says how far that is.\n\n"
    "orbit1-4: the orbiters. volume, envelope: the two drawings. pickup1, pickup2: how the ring itself is bent, so the sound can steer itself. "
    "in1-4: whatever is wired to the node. x: a second source that scales the first, such as velocity.";

// The parameters a route can go to, in groups, in the order of the node's own list: a group starts at the parameter named here.
struct Group { const char* title; const char* first; };
constexpr Group kGroups[] = {{"pitch", "tune"}, {"ring", "tilt"}, {"strike", "strike"}, {"orbiter 1", "rate1"}, {"orbiter 2", "rate2"}, {"orbiter 3", "rate3"},
                             {"orbiter 4", "rate4"}, {"space", "phaseall"}, {"output", "atime"}, {"filter 1", "filter1"}, {"filter 2", "filter2"}, {"matrix", "modtime"}};

const GraphNode* findNode(const Project& project, const std::string& instrumentId, const std::string& nodeId) {
  for (const Instrument& instrument : project.instruments) {
    if (instrument.id != instrumentId) continue;
    for (const GraphNode& node : instrument.graph.nodes) if (node.id == nodeId) return &node;
  }
  return nullptr;
}

const ParamSpec* findSpec(const NodeType& type, const std::string& name) {
  const int at = type.paramIndex(name);
  return at < 0 ? nullptr : &type.params[static_cast<std::size_t>(at)];
}

// A chooser of sources; `source` is -1 for none. True when another was picked.
bool sourceChooser(const char* id, int& source, float width) {
  bool picked = false;
  ImGui::SetNextItemWidth(width);
  if (!ImGui::BeginCombo(id, source < 0 ? kNothing : kSourceNames[static_cast<std::size_t>(source)], ImGuiComboFlags_HeightLargest | ImGuiComboFlags_NoArrowButton)) return false;
  ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f);   // a row that is off is greyed, but not the list it opens
  for (int s = -1; s < kSources; s++) {
    if (ImGui::Selectable(s < 0 ? kNothing : kSourceNames[static_cast<std::size_t>(s)], s == source) && s != source) { source = s; picked = true; }
  }
  ImGui::PopStyleVar();
  ImGui::EndCombo();
  return picked;
}

// A chooser of parameters: the groups, each opening into its own list.
bool targetChooser(const NodeType& type, std::string& target, float width) {
  bool picked = false;
  ImGui::SetNextItemWidth(width);
  if (!ImGui::BeginCombo("##to", target.empty() ? kNothing : target.c_str(), ImGuiComboFlags_HeightLargest | ImGuiComboFlags_NoArrowButton)) return false;
  ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f);   // (as above)
  if (ImGui::Selectable(kNothing, target.empty()) && !target.empty()) { target.clear(); picked = true; }
  constexpr std::size_t groups = std::size(kGroups);
  for (std::size_t g = 0; g < groups; g++) {
    if (!ImGui::BeginMenu(kGroups[g].title)) continue;
    const std::size_t from = static_cast<std::size_t>(type.paramIndex(kGroups[g].first));
    const std::size_t to = g + 1 < groups ? static_cast<std::size_t>(type.paramIndex(kGroups[g + 1].first)) : type.params.size();
    for (std::size_t p = from; p < to; p++) {
      const ParamSpec& spec = type.params[p];
      if (!canModulate(spec)) continue;
      if (ImGui::MenuItem(spec.name.c_str(), nullptr, spec.name == target)) { target = spec.name; picked = true; }
      if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(300 * ImGui::GetStyle().FontScaleDpi);
        ImGui::TextUnformatted(paramHint(type.type, spec.name).c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
      }
    }
    ImGui::EndMenu();
  }
  ImGui::PopStyleVar();
  ImGui::EndCombo();
  return picked;
}

// How far an amount moves a parameter, in words: "+2.5 oct", "-6 st", "+30%".
std::string reachText(const std::string& nodeType, const ParamSpec& spec, double amount) {
  const double reach = amount * fullReach(spec);
  const std::string unit = movesInOctaves(spec) ? "oct" : unitOf(nodeType, spec.name);
  char text[48];
  if (unit == "%") std::snprintf(text, sizeof text, "%+.0f%%", reach * 100);
  else std::snprintf(text, sizeof text, "%+.3g%s%s", reach, unit.empty() ? "" : " ", unit.c_str());
  return text;
}

}  // namespace

bool hasMatrix(const std::string& nodeType) { return nodeType == "orrery"; }

void showMatrix(MatrixWindow& window, const std::string& instrument, const std::string& node) {
  window.open = true;
  window.instrument = instrument;
  window.node = node;
  window.bars.dragging = false;
}

bool drawMatrixWindow(MatrixWindow& window, Document& doc, const Engine& engine) {
  if (!window.open) return false;
  const GraphNode* node = findNode(doc.project(), window.instrument, window.node);
  const NodeType* type = node ? builtinNodes().find(node->type) : nullptr;
  if (!type || !hasMatrix(node->type)) { window.open = false; return false; }

  const float scale = ImGui::GetStyle().FontScaleDpi, letter = ImGui::CalcTextSize("0").x;
  const float gap = 6 * scale, sourceW = 11 * letter, targetW = 12 * letter, barW = 200 * scale, nameW = 7 * letter, reachW = 13 * letter;
  ImGui::SetNextWindowPos(ImVec2(240 * scale, 100 * scale), ImGuiCond_FirstUseEver);
  const std::string title = "Matrix  " + window.instrument + "." + window.node + "###matrix";
  bool changed = false;
  if (ImGui::Begin(title.c_str(), &window.open, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, 2 * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4 * scale, 1 * scale));
    const float left = ImGui::GetCursorPosX(), tickW = ImGui::GetFrameHeight() + gap;
    const float fromX = left + tickW, byX = fromX + sourceW + gap + 2 * letter, toX = byX + sourceW + gap + 3 * letter, amountX = toX + targetW + gap;
    const float reachX = amountX + nameW + barW + gap;
    const ImVec4 dim = ImGui::ColorConvertU32ToFloat4(kDimText);
    const auto heading = [&](float x, const char* text) { ImGui::SameLine(x); ImGui::TextColored(dim, "%s", text); };
    ImGui::Dummy(ImVec2(0, 0));
    heading(fromX, "source"); heading(byX, "scaled by"); heading(toX, "moves"); heading(amountX, "amount");
    ImGui::SameLine(reachX);
    helpMark(kAbout);

    Routes routes = readRoutes(node->data);
    const Routes before = routes;
    for (int i = 0; i < kRoutes; i++) {
      Route& route = routes[static_cast<std::size_t>(i)];
      const ParamSpec* target = findSpec(*type, route.to);
      const bool live = route.on && route.complete();
      ImGui::PushID(i);
      ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (live ? 1.0f : 0.45f));   // switched off or not filled in: greyed, still editable
      const float rowY = ImGui::GetCursorPosY();
      ImGui::SetCursorPos(ImVec2(left, rowY + 2 * scale));
      checkbox("##on", &route.on);
      const auto cell = [&](float x) { ImGui::SameLine(x); ImGui::SetCursorPosY(rowY); };   // (the tick sits a little lower than the rest of its row)
      cell(fromX);
      sourceChooser("##from", route.from, sourceW);
      cell(byX - 2 * letter + gap / 2);
      ImGui::TextColored(dim, "x");
      cell(byX);
      sourceChooser("##by", route.by, sourceW);
      cell(toX - 2 * letter);
      ImGui::TextColored(dim, ">");
      cell(toX);
      targetChooser(*type, route.to, targetW);
      cell(amountX);
      const ParamSpec& amount = *findSpec(*type, "mod" + std::to_string(i + 1));
      ImGui::BeginGroup();
      if (drawParamBar(window.bars, doc, engine, window.instrument, *node, amount, nameW + barW, nameW)) changed = true;
      ImGui::EndGroup();
      if (!live) ImGui::GetWindowDrawList()->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), withAlpha(ImGui::GetColorU32(ImGuiCol_WindowBg), 140));
      cell(reachX);
      if (target && live) ImGui::TextColored(dim, "%s", reachText(type->type, *target, node->param(amount.name, amount.def)).c_str());
      else ImGui::Dummy(ImVec2(reachW, ImGui::GetTextLineHeight()));
      ImGui::PopStyleVar();
      ImGui::PopID();
    }
    if (routes != before) {
      doc.apply(std::make_unique<SetNodeData>(window.instrument, window.node, "matrix", writeRoutes(routes), "matrix"));
      changed = true;
    }
    ImGui::PopStyleVar(2);
  }
  ImGui::End();
  return changed;
}

}  // namespace wax::app
