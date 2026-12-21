#include "app/bild_popup.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <utility>

#include "imgui_internal.h"
#include "app/theme.h"
#include "app/widgets.h"
#include "core/node.h"
#include "nodes/all_nodes.h"

namespace wax::app {

namespace {
constexpr int kMacros = 8;   // the bild node's knobs m1..m8

const GraphNode* bildNode(const Project& project, const std::string& instrument, const std::string& bild) {
  const Instrument* owner = project.findInstrument(instrument);
  if (!owner) return nullptr;
  for (const GraphNode& n : owner->graph.nodes) if (n.id == bild && n.type == "bild") return &n;
  return nullptr;
}

// A free id for a new block of `type`: type1, type2...
std::string freeBlockId(const Graph& graph, const std::string& type) {
  for (int k = 1;; k++) {
    const std::string id = type + std::to_string(k);
    if (std::none_of(graph.nodes.begin(), graph.nodes.end(), [&](const GraphNode& n) { return n.id == id; })) return id;
  }
}
// Places for the blocks a file gave none, by how far down the signal they sit (as the web's autoLayout): a column per step from
// the sources, a row per block in the column. Empty when every block has its place.
std::vector<MoveNodes::Place> layoutOf(const Graph& graph) {
  std::vector<MoveNodes::Place> places;
  if (std::all_of(graph.nodes.begin(), graph.nodes.end(), [](const GraphNode& n) { return n.placed; })) return places;
  std::map<std::string, int> depth;
  std::function<int(const std::string&)> visit = [&](const std::string& id) {
    if (const auto found = depth.find(id); found != depth.end()) return found->second;
    depth[id] = 0;   // (guards against loops)
    int d = 0;
    for (const Connection& c : graph.connections)
      if (c.to.substr(0, c.to.find('.')) == id) d = std::max(d, 1 + visit(c.from.substr(0, c.from.find('.'))));
    return depth[id] = d;
  };
  std::map<int, int> rows;
  for (const GraphNode& n : graph.nodes) {
    const int d = visit(n.id), row = rows[d]++;
    if (!n.placed) places.push_back({n.id, 20.0 + d * 150, 30.0 + row * 80});
  }
  return places;
}

}  // namespace

const std::vector<std::pair<std::string, std::vector<std::string>>>& bildBlocks() {
  static const std::vector<std::pair<std::string, std::vector<std::string>>> blocks = {
      {"Ports", {"bildout"}},
      {"Sources", {"osc", "noise", "pulsetrain", "spreadosc"}},
      {"Shapes", {"env", "env2", "lfo", "random"}},
      {"Filters", {"filter", "ladder", "twin", "sweep", "comb", "eq", "dcblock"}},
      {"Level & wave", {"gain", "mix", "pan", "vecmix", "distortion", "saturator", "waveshaper", "wavefolder", "crusher", "ringmod"}},
      {"Math", {"range", "add", "times", "int", "float", "ctrl", "follower"}},
  };
  return blocks;
}

bool isBildBlock(const std::string& type) {
  for (const auto& [group, types] : bildBlocks()) if (std::find(types.begin(), types.end(), type) != types.end()) return true;
  return false;
}

void openBildPopup(BildPopupState& state, const std::string& instrument, const std::string& bild) {
  if (state.instrument != instrument || state.bild != bild) {   // another patch: its own view
    state.view = GraphViewState();
    state.panel = ParamPanelState();
    state.picked.clear();
  }
  state.open = true;
  state.raise = true;
  state.instrument = instrument;
  state.bild = bild;
}

namespace {

// The macros: a short name for each, and its targets (a block parameter and the range the knob sweeps it over). Every change is one
// SetBildMacros edit.
void drawMacros(BildPopupState& state, Document& doc, const GraphNode& node, float scale) {
  const Json macros = node.patch && node.patch->macros.is_array() ? node.patch->macros : Json::array();
  const Graph empty;
  const Graph& graph = node.patch ? node.patch->graph : empty;
  const NodeRegistry& types = builtinNodes();
  Json next = macros;
  std::string label;   // set when `next` is to be applied
  for (std::size_t k = 0; k < macros.size() && label.empty(); k++) {
    ImGui::PushID(static_cast<int>(k));
    Json& m = next[k];
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccent), "m%d", static_cast<int>(k) + 1);
    ImGui::SameLine(0, 6 * scale);
    char name[8];
    std::snprintf(name, sizeof name, "%s", m.value("label", std::string()).c_str());
    ImGui::SetNextItemWidth(ImGui::CalcTextSize("MMMM").x + 8 * scale);
    ImGui::InputTextWithHint("##label", ("m" + std::to_string(k + 1)).c_str(), name, 5);
    if (ImGui::IsItemDeactivatedAfterEdit()) { m["label"] = std::string(name); label = "Macro name"; }
    ImGui::SameLine(0, 6 * scale);
    // + target: a parameter of the picked block (else of any block)
    std::vector<std::pair<std::string, const ParamSpec*>> options;
    for (const GraphNode& b : graph.nodes) {
      if (b.type == "bildout" || (!state.picked.empty() && b.id != state.picked)) continue;
      if (const NodeType* t = types.find(b.type)) for (const ParamSpec& p : t->params) options.push_back({b.id, &p});
    }
    ImGui::SetNextItemWidth(120 * scale);
    if (ImGui::BeginCombo("##target", "+ target")) {
      for (const auto& [block, spec] : options) {
        if (!ImGui::Selectable((block + "." + spec->name).c_str())) continue;
        double now = spec->def;
        for (const GraphNode& b : graph.nodes) if (b.id == block && b.params.is_object() && b.params.contains(spec->name) && b.params[spec->name].is_number()) now = b.params[spec->name].get<double>();
        if (!m.contains("targets") || !m["targets"].is_array()) m["targets"] = Json::array();
        m["targets"].push_back({{"node", block}, {"param", spec->name}, {"lo", spec->min}, {"hi", now > spec->min ? now : spec->max}});
        label = "Macro target";
      }
      ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Drive a parameter of the picked block (pick one on the patch first to shorten the list)");
    ImGui::SameLine(0, 6 * scale);
    if (textButton("x")) { next.erase(k); label = "Remove macro"; ImGui::PopID(); break; }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove the macro (the ones after it move up a knob)");
    const Json targets = m.value("targets", Json::array());
    for (std::size_t i = 0; i < targets.size() && label.empty(); i++) {
      ImGui::PushID(static_cast<int>(i));
      const Json& t = targets[i];
      ImGui::Indent(24 * scale);
      ImGui::TextUnformatted((t.value("node", std::string()) + "." + t.value("param", std::string())).c_str());
      for (const char* end : {"lo", "hi"}) {
        ImGui::SameLine(0, 6 * scale);
        double v = t.value(end, 0.0);
        ImGui::SetNextItemWidth(56 * scale);
        ImGui::InputDouble((std::string("##") + end).c_str(), &v, 0, 0, "%g");
        if (ImGui::IsItemDeactivatedAfterEdit()) { m["targets"][i][end] = v; label = "Macro range"; }
      }
      ImGui::SameLine(0, 6 * scale);
      if (textButton("x")) { m["targets"].erase(i); label = "Remove macro target"; }
      ImGui::Unindent(24 * scale);
      ImGui::PopID();
    }
    ImGui::PopID();
  }
  ImGui::BeginDisabled(macros.size() >= kMacros);
  if (label.empty() && textButton("+ macro")) { next.push_back({{"label", ""}, {"targets", Json::array()}}); label = "Add macro"; }
  ImGui::EndDisabled();
  if (!label.empty()) doc.apply(std::make_unique<SetBildMacros>(state.instrument, state.bild, next, label));
}

}  // namespace

bool drawBildPopup(BildPopupState& state, Document& doc, const Engine& engine) {
  if (!state.open) return false;
  const GraphNode* node = bildNode(doc.project(), state.instrument, state.bild);
  if (!node) { state.open = false; return false; }
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const std::string graphId = state.instrument + "/" + state.bild;
  if (node->patch) {   // a patch written by hand: laid out left to right, once
    const std::vector<MoveNodes::Place> places = layoutOf(node->patch->graph);
    if (!places.empty()) { doc.apply(std::make_unique<MoveNodes>(graphId, places)); node = bildNode(doc.project(), state.instrument, state.bild); }
  }
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  if (!state.placed) {
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.05f, vp->WorkPos.y + vp->WorkSize.y * 0.06f));
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.9f, vp->WorkSize.y * 0.86f));
    state.placed = true;
  }
  const std::string title = "bild  " + state.instrument + " / " + state.bild + "###bildpopup";
  ImGui::PushStyleColor(ImGuiCol_WindowBg, kBg | IM_COL32(0, 0, 0, 255));   // (opaque: the screen under it does not show through)
  if (!ImGui::Begin(title.c_str(), &state.open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar)) {
    ImGui::End();
    ImGui::PopStyleColor();
    return false;
  }
  ImGui::PopStyleColor();
  if (std::exchange(state.raise, false)) ImGui::FocusWindow(ImGui::GetCurrentWindow());   // just opened: it takes the keys
  ImGuiWindow* popupWindow = ImGui::GetCurrentWindow();
  if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) state.open = false;
  checkbox("names", &state.names);
  ImGui::SameLine();
  helpMark("The patch of this bild node, made of building blocks. Every change is heard at once. A wire that would make a loop is refused. "
           "Click a block for its parameters; the macros on the right are the node's knobs m1..m8.");
  const float sideW = 300 * scale, paletteW = 150 * scale;
  const float height = ImGui::GetContentRegionAvail().y;

  // ---- the palette
  ImGui::BeginChild("bildpalette", ImVec2(paletteW, height), false);
  const Graph* patch = graphNamed(doc.project(), graphId);
  for (const auto& [group, types] : bildBlocks()) {
    if (group == "Ports") continue;   // (the patch's out is there already)
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "%s", group.c_str());
    for (const std::string& type : types) {
      if (!builtinNodes().find(type)) continue;
      if (textButton(type.c_str()) && patch) {
        const int count = static_cast<int>(patch->nodes.size());
        const std::string id = freeBlockId(*patch, type);
        doc.apply(std::make_unique<AddNode>(graphId, type, id, 20 + (count % 5) * 120, 30 + (count / 5) * 90));
        state.picked = id;
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add %s", type.c_str());
    }
    ImGui::Spacing();
  }
  ImGui::EndChild();

  // ---- the patch
  ImGui::SameLine(0, 8 * scale);
  ImGui::BeginChild("bildpatch", ImVec2(ImGui::GetContentRegionAvail().x - sideW - 8 * scale, height), false, ImGuiWindowFlags_NoScrollbar);
  state.view.circuit = true;
  state.view.names = state.names;
  state.view.allowType = [](const std::string& type) { return isBildBlock(type) && type != "bildout"; };
  drawGraphView(state.view, doc, graphId, state.picked, 0);
  const ImVec2 graphMin = ImGui::GetWindowPos(), graphMax(graphMin.x + ImGui::GetWindowWidth(), graphMin.y + ImGui::GetWindowHeight());
  ImGui::EndChild();
  if (state.view.tileClicked) state.panel.open = true;   // a block picked shows its parameters

  // ---- the macros
  ImGui::SameLine(0, 8 * scale);
  ImGui::BeginChild("bildside", ImVec2(0, height), false);
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "MACROS");
  ImGui::SameLine();
  helpMark("The node's knobs m1..m8. Each drives the parameters you give it, from lo (knob at 0) to hi (knob at 1). "
           "Like any parameter, a knob can be a pattern column, be modulated and be kept by song presets.");
  if (const GraphNode* again = bildNode(doc.project(), state.instrument, state.bild)) drawMacros(state, doc, *again, scale);
  ImGui::EndChild();
  ImGui::End();

  // the picked block's parameters, over the patch
  state.panel.windowId = "bildparams";
  state.panel.node = state.picked;
  const bool changed = state.open && drawParamPanel(state.panel, doc, engine, graphId, graphMin, graphMax);
  // the parameter panel stays over the popup (a click on the popup brings the popup forward), unless a menu of the popup is open
  if (ImGuiWindow* panelWindow = ImGui::FindWindowByName("###bildparams"); panelWindow && state.open && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) &&
      ImGui::FindWindowDisplayIndex(panelWindow) < ImGui::FindWindowDisplayIndex(popupWindow))
    ImGui::BringWindowToDisplayFront(panelWindow);
  if (state.panel.node != state.picked && !state.panel.node.empty()) state.picked = state.panel.node;
  return changed;
}

}  // namespace wax::app
