#include "app/node_trail.h"
#include "app/param_panel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <set>
#include <vector>

#include "app/config.h"
#include "app/fonts.h"
#include "app/gate_window.h"
#include "app/matrix_window.h"
#include "app/vector_window.h"
#include "app/shape_window.h"
#include "app/slider_ticks.h"
#include "app/node_help.h"
#include "app/theme.h"
#include "app/units.h"
#include "app/widgets.h"
#include "core/node_registry.h"
#include "edit/document.h"
#include "graph/compile.h"
#include "project/samples.h"
#include "nodes/drawings.h"

namespace wax::app {

namespace {

constexpr float kGrip = 6;       // points
constexpr float kNormalWidth = 210, kMinWidth = 90, kMaxWidth = 520;

const Instrument* findInstrument(const Project& project, const std::string& id) {
  for (const Instrument& instrument : project.instruments) if (instrument.id == id) return &instrument;
  return nullptr;
}

ImVec4 colour(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

bool isLog(const ParamSpec& spec) { return isLogParam(spec); }

double toPos(const ParamSpec& spec, double value) { return paramToUnit(spec, value); }
double fromPos(const ParamSpec& spec, double p) { return paramFromUnit(spec, p); }

}  // namespace

bool isLogParam(const ParamSpec& spec) { return spec.min > 0 && spec.max / spec.min >= 50; }

double paramToUnit(const ParamSpec& spec, double value) {
  if (spec.max <= spec.min) return 0;
  const double p = isLogParam(spec) ? (std::log(std::max(value, spec.min)) - std::log(spec.min)) / (std::log(spec.max) - std::log(spec.min))
                                    : (value - spec.min) / (spec.max - spec.min);
  return std::clamp(p, 0.0, 1.0);
}

double paramFromUnit(const ParamSpec& spec, double p) {
  p = std::clamp(p, 0.0, 1.0);
  const double v = isLogParam(spec) ? std::exp(std::log(spec.min) + p * (std::log(spec.max) - std::log(spec.min))) : spec.min + p * (spec.max - spec.min);
  return spec.isInt ? std::round(v) : v;
}

// The hex a parameter's pattern cell holds for a value, `digits` wide.
std::string cellHex(const ParamSpec& spec, bool log, double value, int digits) {
  const double denom = digits == 1 ? 15 : digits == 4 ? 65535 : 255;
  double x;
  if (spec.isInt) x = value - spec.min;
  else if (log && spec.min > 0) x = (std::log(std::max(value, spec.min)) - std::log(spec.min)) / (std::log(spec.max) - std::log(spec.min)) * denom;
  else x = spec.max > spec.min ? (value - spec.min) / (spec.max - spec.min) * denom : 0;
  char text[16];
  std::snprintf(text, sizeof text, "%0*X", digits, static_cast<unsigned>(std::clamp(std::round(x), 0.0, denom)));
  return text;
}

// A floating panel's height follows its rows: what the last frame's content needed (an estimate on the first), at most two thirds of the
// graph area, and past that the window scrolls. The callback pins the height while the user can still drag the width.
void pinHeight(ImGuiSizeCallbackData* data) { data->DesiredSize.y = *static_cast<float*>(data->UserData); }

float wantedHeight(float contentHeight, int rows, float areaHeight, float scale) {
  const float content = contentHeight > 0 ? contentHeight : (rows + 2) * 20 * scale;
  return std::min(content, areaHeight * 2.0f / 3.0f);
}

// The window's content height, for the next frame (call just before End).
float measuredContent() { return ImGui::GetCursorPosY() + ImGui::GetStyle().WindowPadding.y; }

// The keys of a panel, while the mouse is over it and no text box has the keyboard (the piano keys still play): Up/Down choose a row, Home/End
// the first and last, PageUp/PageDown jump eight, Left/Right change the chosen row (Shift: more, Ctrl: less), Enter opens its menu. Alt is the
// graph's (Alt+arrows pick a node).
struct RowKeys {
  int dir = 0;          // Left/Right: -1, +1
  float amount = 1;     // how many steps (5 with Shift, 0.2 with Ctrl)
  bool toEnd = false, toStart = false, menu = false;
};

RowKeys panelKeys(int& cursor, int rows) {
  RowKeys keys;
  const ImGuiIO& io = ImGui::GetIO();
  const bool active = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows) && !io.WantTextInput && !io.KeyAlt && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
  cursor = std::clamp(cursor, 0, std::max(0, rows - 1));
  if (!active) return keys;
  const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, true); };
  if (pressed(ImGuiKey_DownArrow)) cursor = std::min(rows - 1, cursor + 1);
  if (pressed(ImGuiKey_UpArrow)) cursor = std::max(0, cursor - 1);
  if (pressed(ImGuiKey_PageDown)) cursor = std::min(rows - 1, cursor + 8);
  if (pressed(ImGuiKey_PageUp)) cursor = std::max(0, cursor - 8);
  if (pressed(ImGuiKey_LeftArrow)) keys.dir = -1;
  if (pressed(ImGuiKey_RightArrow)) keys.dir = 1;
  keys.amount = io.KeyShift ? 5.0f : io.KeyCtrl ? 0.2f : 1.0f;
  keys.toStart = ImGui::IsKeyPressed(ImGuiKey_Home, false);
  keys.toEnd = ImGui::IsKeyPressed(ImGuiKey_End, false);
  keys.menu = ImGui::IsKeyPressed(ImGuiKey_Enter, false);
  return keys;
}

// One row of a panel at the cursor: the parameter's name (or `label`), then its bar. `wired`: a wire drives it. Returns true when the value changed.
// A parameter's address in the engine. A bild patch's block ("lead/gen", "osc1") is "lead.gen/osc1.freq" there.
std::string engineAddress(const std::string& graphId, const std::string& node, const std::string& param) {
  const std::size_t slash = graphId.find('/');
  if (slash == std::string::npos) return graphId + "." + node + "." + param;
  return graphId.substr(0, slash) + "." + graphId.substr(slash + 1) + "/" + node + "." + param;
}

double liveParam(const Engine& engine, const std::string& graphId, const GraphNode& node, const ParamSpec& spec) {
  const std::string address = engineAddress(graphId, node.id, spec.name);
  return engine.registry().slotOf(address) >= 0 ? engine.registry().get(address) : node.param(spec.name, spec.def);
}

bool isIdleParam(const Engine& engine, const std::string& graphId, const GraphNode& node, const ParamSpec& spec) {
  if (spec.needs.empty()) return false;
  const NodeType* type = builtinNodes().find(node.type);
  if (type) for (const ParamSpec& other : type->params) if (other.name == spec.needs) return liveParam(engine, graphId, node, other) <= 0;
  return false;
}

ParamLinks paramLinks(const Instrument& instrument, const GraphNode& node, const std::string& param) {
  ParamLinks links;
  for (const Exposed& e : instrument.exposed) if (e.node == node.id && e.param == param) links.exposed = &e;
  links.port = std::find(node.ports.begin(), node.ports.end(), param) != node.ports.end();
  for (const Command& c : instrument.commands) if (c.node == node.id && c.param == param) { links.command = &c; break; }
  return links;
}

void paramTooltip(const std::string& nodeType, const ParamSpec& spec, const PortTarget* unitsFrom) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const std::string hint = paramHint(nodeType, spec.name);
  char facts[96];
  std::snprintf(facts, sizeof facts, "range %g to %g, default %g%s", spec.min, spec.max, spec.def, spec.isInt ? ", whole numbers" : "");
  ImGui::BeginTooltip();
  ImGui::PushTextWrapPos(300 * scale);
  ImGui::TextUnformatted(spec.name.c_str());
  if (!hint.empty()) ImGui::TextUnformatted(hint.c_str());
  if (unitsFrom) ImGui::Text("Now in the units of %s.%s.", unitsFrom->node.c_str(), unitsFrom->param.c_str());
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "%s", facts);
  ImGui::PopTextWrapPos();
  ImGui::EndTooltip();
}

bool paramMenu(Document& doc, const std::string& graphId, const GraphNode& node, const ParamSpec& spec, const ParamLinks& links,
               const std::string& shownText, const PortTarget* unitsFrom) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  bool changed = false;
  const auto readTyped = [&](const char* typedText, double& out) {
    if (!unitsFrom) return parseValue(node.type, spec, typedText, out);
    ParamSpec as = spec;
    as.name = unitsFrom->param;
    return parseValue(unitsFrom->type, as, typedText, out);
  };
  if (ImGui::BeginPopupContextItem("rowmenu")) {
    static char text[64];
    if (ImGui::IsWindowAppearing()) {
      std::snprintf(text, sizeof text, "%s", shownText.c_str());
      ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(120 * scale);
    const bool entered = ImGui::InputText("##type", text, sizeof text, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    if (entered) {
      double typed = 0;
      if (readTyped(text, typed)) { doc.apply(std::make_unique<SetParam>(graphId, node.id, spec.name, typed)); changed = true; }
      ImGui::CloseCurrentPopup();
    }
    if (textButton("reset")) { doc.apply(std::make_unique<SetParam>(graphId, node.id, spec.name, spec.def)); changed = true; ImGui::CloseCurrentPopup(); }
    ImGui::Separator();
    if (textButton(links.exposed ? "Remove pattern column" : "Expose as pattern column")) {
      doc.apply(std::make_unique<SetExposed>(graphId, node.id, spec.name, links.exposed == nullptr)); changed = true; ImGui::CloseCurrentPopup();
    } else if (links.exposed) {   // the column's width: one, two or four hex digits
      for (const auto& [widthName, bits] : {std::pair<const char*, int>{"1hex", 4}, {"2hex", 8}, {"4hex", 16}}) {
        const std::string widthText = std::string(links.exposed->bits == bits ? "\xe2\x97\x8f " : "\xe2\x97\x8b ") + "width " + widthName;
        if (textButton(widthText.c_str())) { doc.apply(std::make_unique<SetExposedBits>(graphId, node.id, spec.name, bits)); changed = true; ImGui::CloseCurrentPopup(); break; }
      }
    }
    if (textButton(links.port ? "Remove the port" : "Add a port (wire a node in)")) {
      doc.apply(std::make_unique<SetPort>(graphId, node.id, spec.name, !links.port)); changed = true; ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
  return changed;
}

bool drawRow(ParamPanelState& state, Document& doc, const Engine& engine, const Instrument* instrument, const std::string& instrumentId,
             const GraphNode* picked, const ParamSpec& spec, const std::string& label, bool dim, float total, float nameW, const RowKeys* keys = nullptr, bool marked = false,
             const PortTarget* unitsFrom = nullptr) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const float rowH = ImGui::GetTextLineHeight() + 3 * scale;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  bool changed = false;
  // a range node's (or wired lfo's) lo and hi are written and typed in the units of the port it feeds
  const auto valueText = [&](double v) {
    if (!unitsFrom) return displayValue(picked->type, spec, v);
    ParamSpec as = spec;
    as.name = unitsFrom->param;
    return displayValue(unitsFrom->type, as, v);
  };
  {
    const double value = liveParam(engine, instrumentId, *picked, spec);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    // a wide panel also has the row's buttons at its right: e (a pattern column or not), p (a port or not) and the column's width (1h, 2h, 4h)
    const float buttonW = 16 * scale;
    const bool buttons = total >= 330 * scale;
    const float buttonsW = buttons ? 3 * buttonW : 0;
    const ImVec2 barMin(p.x + nameW, p.y + 1), barMax(p.x + total - buttonsW, p.y + rowH - 1);

    // the name, as many characters as fit
    std::string name = label;
    const float gap = ImGui::CalcTextSize("M").x * 0.5f;   // the marker of the row the keys act on stands half a character clear of the name
    while (name.size() > 1 && ImGui::CalcTextSize(name.c_str()).x > nameW - 6 * scale - gap) name.pop_back();
    const ParamLinks links = paramLinks(*instrument, *picked, spec.name);
    const Exposed* shownAs = links.exposed;     // the pattern column this parameter is, if any
    const Command* writtenBy = links.command;   // the Cmd column command that writes it from a pattern, if any
    const bool hasPort = links.port;
    if (writtenBy) {   // as the web: a blue stripe and tint on the name
      dl->AddRectFilled(ImVec2(p.x, p.y + 1), ImVec2(p.x + nameW - 2 * scale, p.y + rowH - 1), withAlpha(kInfo, 41));
      dl->AddRectFilled(ImVec2(p.x, p.y + 1), ImVec2(p.x + 5 * scale, p.y + rowH - 1), kInfo);
    }
    // small dots before the name: red, it is a pattern column; accent, it has a port
    float nameX = p.x + 2 * scale + gap + (writtenBy ? 3 * scale : 0);
    if (shownAs) { dl->AddCircleFilled(ImVec2(nameX + 2 * scale, p.y + rowH * 0.5f), 2 * scale, kRec); nameX += 6 * scale; }
    if (hasPort) { dl->AddCircleFilled(ImVec2(nameX + 2 * scale, p.y + rowH * 0.5f), 2.5f * scale, kAccent); nameX += 7 * scale; }
    while (name.size() > 1 && nameX + ImGui::CalcTextSize(name.c_str()).x > p.x + nameW - 4 * scale) name.pop_back();   // the dots took room
    dl->AddText(ImVec2(nameX, p.y + 1.5f * scale), kDimText, name.c_str());

    if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(p, ImVec2(p.x + nameW, p.y + rowH)) && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {   // the web's "?" hint: on the name
      paramTooltip(picked->type, spec, unitsFrom);
    }
    ImGui::PushID(picked->id.c_str());
    ImGui::PushID(spec.name.c_str());
    ImGui::SetCursorScreenPos(barMin);
    ImGui::InvisibleButton("bar", ImVec2(barMax.x - barMin.x, barMax.y - barMin.y));
    const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    // a time or rate slider: the song's ticks, as lines on the bar and the value in ticks (the web's ticks.js)
    const TimeKind kind = spec.isInt ? TimeKind::None : timeKind(picked->type, spec.name);
    const Song& song = doc.project().song;
    const double tickMs = 60000 / (std::max(1.0, song.bpm) * std::max(1, song.ticksPerBeat));
    const float barW = std::max(1.0f, barMax.x - barMin.x);
    std::vector<TickMark> marks;
    if (kind != TimeKind::None && settings().tickLines)
      marks = tickMarks(kind, spec.min, spec.max, isLog(spec), [&](double v) { return toPos(spec, v); }, tickMs, song.ticksPerBeat, std::round(barW));
    double next = value;
    bool set = false;
    if (active) {
      double x = (ImGui::GetIO().MousePos.x - barMin.x) / barW;
      if (settings().tickSnap && !marks.empty() && !ImGui::GetIO().KeyAlt) {   // a drag lands on a tick line when it is close; Alt drags freely
        if (const auto mark = snapTo(marks, x, std::round(barW))) x = mark->pos;
      }
      next = fromPos(spec, x);
      set = std::fabs(next - value) > 1e-12;
    } else if (keys && (keys->dir != 0 || keys->toStart || keys->toEnd)) {   // the keys on the chosen row (the wheel only scrolls: a parameter never changes under it)
      const int way = keys->dir;
      const double step = 0.01 * keys->amount;
      if (keys->toStart) next = spec.min;
      else if (keys->toEnd) next = spec.max;
      else {
        next = fromPos(spec, toPos(spec, value) + way * step);
        if (spec.isInt && next == std::round(value)) next = value + way;
      }
      next = std::clamp(next, spec.min, spec.max);
      set = next != value;
    }
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { next = spec.def; set = next != value; }
    if (set) {
      doc.apply(std::make_unique<SetParam>(instrumentId, picked->id, spec.name, next), state.dragging && active);
      state.dragging = active;
      changed = true;
    } else if (!active) {
      state.dragging = false;
    }
    const double shown = set ? next : value;

    // the bar: a faint fill to the value, one thin accent mark, the value written inside
    dl->AddRectFilled(barMin, barMax, textAlpha(hovered ? 14 : 8));
    const float x = barMin.x + static_cast<float>(toPos(spec, shown)) * (barMax.x - barMin.x);
    dl->AddRectFilled(barMin, ImVec2(x, barMax.y), accentAlpha(dim ? 20 : 48));
    // the tick lines: faint, the beat stronger, the one the value sits on lit
    const double at = toPos(spec, shown);
    for (const TickMark& m : marks) {
      const float lx = std::round(barMin.x + static_cast<float>(m.pos) * barW);
      const bool near = std::fabs(m.pos - at) * barW < 3;
      dl->AddRectFilled(ImVec2(lx - (near ? 0.5f * scale : 0), barMin.y), ImVec2(lx + (near ? 1.5f : 1.0f) * scale, barMax.y),
                        withAlpha(kTickLine, dim ? 40 : near ? 255 : m.beat ? 179 : 89));
    }
    dl->AddRectFilled(ImVec2(std::min(x, barMax.x - 2 * scale), barMin.y), ImVec2(std::min(x, barMax.x - 2 * scale) + 2 * scale, barMax.y), dim ? kDimText : kAccent);
    dl->AddText(ImVec2(barMin.x + 4 * scale, p.y + 1.5f * scale), dim ? kDimText : kText, valueText(shown).c_str());
    // at the bar's right end, as the web: the command's id (blue), the value in ticks and the pattern cell's hex (red); the ticks go on
    // a narrow panel, the hex on a narrower one
    {
      struct Tail { std::string text; ImU32 colour; };
      std::vector<Tail> tail;
      if (writtenBy) { char id[8]; std::snprintf(id, sizeof id, "%02X", writtenBy->id & 0xFF); tail.push_back({id, writingInk(kInfo)}); }
      if (kind != TimeKind::None && total >= 190 * scale) tail.push_back({tickText(toTicks(kind, shown, tickMs)), withAlpha(writingInk(kRec), 217)});
      if (shownAs && total >= 160 * scale) tail.push_back({cellHex(spec, shownAs->log, shown, shownAs->bits == 16 ? 4 : shownAs->bits == 4 ? 1 : 2), writingInk(kRec)});
      const float space = ImGui::CalcTextSize("0").x * 0.8f;
      float right = barMax.x - 4 * scale;
      for (auto it = tail.rbegin(); it != tail.rend(); ++it) {
        if (it->text.empty()) continue;
        const float w = ImGui::CalcTextSize(it->text.c_str()).x;
        dl->AddRectFilled(ImVec2(right - w - 2, barMin.y + 1), ImVec2(right + 2, barMax.y - 1), withAlpha(kBg, 215));   // readable over the lines
        dl->AddText(ImVec2(right - w, p.y + 1.5f * scale), dim ? withAlpha(it->colour, 115) : it->colour, it->text.c_str());
        right -= w + space;
      }
    }
    if (keys && keys->menu) ImGui::OpenPopup("rowmenu");   // Enter on the chosen row
    if (marked) dl->AddRectFilled(ImVec2(p.x, p.y + 1), ImVec2(p.x + 2 * scale, p.y + rowH - 1), kAccent);   // the row the keys act on
    if (paramMenu(doc, instrumentId, *picked, spec, links, valueText(shown), unitsFrom)) changed = true;
    if (buttons) {
      const bool column = shownAs != nullptr;
      const int bits = column ? shownAs->bits : 0;
      const bool wasPort = hasPort;
      struct Button { const char* text; bool lit; };
      const Button faces[3] = {{"e", column}, {"p", wasPort}, {!column ? "--" : bits == 16 ? "4h" : bits == 4 ? "1h" : "2h", column}};
      for (int k = 0; k < 3; k++) {
        const ImVec2 lo(barMax.x + k * buttonW + 1, p.y + 1), hi(barMax.x + (k + 1) * buttonW - 1, p.y + rowH - 1);
        ImGui::SetCursorScreenPos(lo);
        ImGui::PushID(k);
        ImGui::InvisibleButton("b", ImVec2(hi.x - lo.x, hi.y - lo.y));
        const bool over = ImGui::IsItemHovered();
        const bool clicked = ImGui::IsItemClicked();
        ImGui::PopID();
        dl->AddRectFilled(lo, hi, faces[k].lit ? withAlpha(kWarm, 50) : textAlpha(over ? 24 : 10));
        const ImVec2 size = ImGui::CalcTextSize(faces[k].text);
        dl->AddText(ImVec2((lo.x + hi.x - size.x) / 2, p.y + 1.5f * scale), faces[k].lit ? kWarm : kDimText, faces[k].text);
        if (!clicked) continue;
        if (k == 0) doc.apply(std::make_unique<SetExposed>(instrumentId, picked->id, spec.name, !column));
        else if (k == 1) doc.apply(std::make_unique<SetPort>(instrumentId, picked->id, spec.name, !wasPort));
        else if (column) doc.apply(std::make_unique<SetExposedBits>(instrumentId, picked->id, spec.name, bits == 4 ? 8 : bits == 8 ? 16 : 4));
        else continue;
        changed = true;
      }
    }
    ImGui::PopID();
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + rowH));
    ImGui::Dummy(ImVec2(1, 0));
  }
  return changed;
}

bool hasEditorWindow(const std::string& nodeType) {
  return !drawingsOf(nodeType).empty() || nodeType == "dvii" || hasGate(nodeType) || hasMatrix(nodeType) || hasVectorWindow(nodeType) || nodeType == "genexpr" || nodeType == "genline" || nodeType == "chord" || nodeType == "wavetable" || hasShape(nodeType);
}

void drawEditorButtons(ParamPanelState& state, const GraphNode& picked) {
  if (picked.type == "bild" && textButton("edit patch")) state.bildNode = picked.id;
  if (!drawingsOf(picked.type).empty() && textButton("draw envelopes")) state.drawNode = picked.id;
  if (picked.type == "dvii" && textButton("edit voice")) state.dxNode = picked.id;
  if (hasMatrix(picked.type) && textButton("edit matrix")) state.matrixNode = picked.id;
  if (hasGate(picked.type) && textButton("edit steps")) state.gateNode = picked.id;
  if (hasVectorWindow(picked.type) && textButton(picked.type == "waveseq" ? "edit waves" : picked.type == "compass" ? "edit pad and waves" : "edit pad")) state.vectorNode = picked.id;
  if ((picked.type == "genexpr" || picked.type == "genline") && textButton("edit code")) state.genexprNode = picked.id;
  if (picked.type == "chord" && textButton("edit chords")) state.chordNode = picked.id;
  if (picked.type == "itchan" && textButton("edit samples")) state.itNode = picked.id;
  if (picked.type == "wavetable" && textButton("edit table")) state.tableNode = picked.id;
  if (hasShape(picked.type) && textButton(picked.type == "osc" || picked.type == "westcoast" || picked.type == "fmsynth" ? "draw wave" : picked.type == "addsynth" ? "draw spectrum" : picked.type == "shiva" ? "edit taps" : "draw curve")) state.shapeNode = picked.id;
}

bool drawParamBar(ParamPanelState& state, Document& doc, const Engine& engine, const std::string& instrumentId, const GraphNode& node, const ParamSpec& spec, float total, float nameW) {
  const Instrument* instrument = findInstrument(doc.project(), instrumentId);
  return instrument && drawRow(state, doc, engine, instrument, instrumentId, &node, spec, spec.name, false, total, nameW);
}

namespace {
// The samples a node plays, as rows: "sample 00" and a chooser, a cross to take one out (when there are several), and Add sample. Returns the new
// list when one of them was changed (the web's panel does the same), else nothing.
std::vector<std::string> drawSampleList(const Project& project, const Instrument& instrument, const GraphNode& node) {
  std::vector<std::string> ids;
  if (project.samples.is_object()) for (const auto& [id, sample] : project.samples.items()) if (!isPoolSample(id)) ids.push_back(id);
  std::vector<std::string> list;
  if (instrument.raw.is_object() && instrument.raw.contains("samples") && instrument.raw["samples"].is_object() && instrument.raw["samples"].contains(node.id)) {
    const Json& now = instrument.raw["samples"][node.id];
    if (now.is_string()) list.push_back(now.get<std::string>());
    else if (now.is_array()) for (const Json& entry : now) if (entry.is_string()) list.push_back(entry.get<std::string>());
  }
  std::vector<std::string> changed;
  if (ids.empty()) { ImGui::TextColored(colour(kDimText), "no samples in the song: load one in the Samples tab"); return changed; }
  int removeAt = -1;
  for (size_t i = 0; i < list.size(); i++) {
    ImGui::PushID(static_cast<int>(i));
    char label[16];
    std::snprintf(label, sizeof label, "sample %02X", static_cast<unsigned>(i));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(colour(kDimText), "%s", label);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - (list.size() > 1 ? 26 : 0) * ImGui::GetStyle().FontScaleDpi);
    if (ImGui::BeginCombo("##pick", list[i].c_str())) {
      for (const std::string& id : ids)
        if (ImGui::Selectable(id.c_str(), id == list[i]) && id != list[i]) { changed = list; changed[i] = id; }
      ImGui::EndCombo();
    }
    if (list.size() > 1) { ImGui::SameLine(); if (textButton("x")) removeAt = static_cast<int>(i); }
    ImGui::PopID();
  }
  if (removeAt >= 0) { changed = list; changed.erase(changed.begin() + removeAt); }
  if (textButton("Add sample")) { changed = list; changed.push_back(ids.front()); }
  return changed;
}
}  // namespace

// Under a range node's rows (and a wired lfo's): the port it feeds and that port's whole span, with the stretch lo..hi lit up on it
// and, for the lfo, a mark where the wave has the port now. Unwired, a range node says so (the web's rangeview.js).
void drawPortStrip(const Engine& engine, const std::string& instrumentId, const GraphNode& node, const std::optional<PortTarget>& target, float total) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const auto paramNow = [&](const std::string& nodeId, const std::string& name, double fallback) {
    const std::string address = engineAddress(instrumentId, nodeId, name);
    return engine.registry().slotOf(address) >= 0 ? engine.registry().get(address) : fallback;
  };
  ImGui::Dummy(ImVec2(1, 4 * scale));
  if (!target) {
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + total);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "Not wired to a port: outputs the plain number between lo and hi.");
    ImGui::PopTextWrapPos();
    return;
  }
  const RangeTarget& t = target->limits;
  const auto position = [&](double v) {
    const double x = t.log ? (v > 0 ? std::log(v / t.min) / std::log(t.max / t.min) : 0) : (v - t.min) / (t.max - t.min);
    return std::clamp(std::isfinite(x) ? x : 0.0, 0.0, 1.0);
  };
  const double lo = paramNow(node.id, "lo", node.param("lo", t.min)), hi = paramNow(node.id, "hi", node.param("hi", t.max));
  ParamSpec as = target->spec;
  const auto shownValue = [&](double v) { return displayValue(target->type, as, v); };

  ImGui::Text("\xe2\x86\x92 %s.%s", target->node.c_str(), target->param.c_str());
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float barH = 7 * scale, barW = std::max(20.0f, total - 4 * scale);
  const ImVec2 barMin(at.x, at.y + 3 * scale), barMax(at.x + barW, at.y + 3 * scale + barH);
  dl->AddRectFilled(barMin, barMax, textAlpha(28), 2 * scale);
  const float a = barMin.x + static_cast<float>(position(std::min(lo, hi))) * barW, b = barMin.x + static_cast<float>(position(std::max(lo, hi))) * barW;
  dl->AddRectFilled(ImVec2(a, barMin.y), ImVec2(std::max(b, a + 1 * scale), barMax.y), accentAlpha(170), 2 * scale);
  if (node.type == "lfo") {   // where the wave has the port now
    const double now = paramNow(target->node, target->param, target->spec.def);
    const float x = barMin.x + static_cast<float>(position(now)) * barW;
    dl->AddRectFilled(ImVec2(x - 1 * scale, barMin.y - 2 * scale), ImVec2(x + 1 * scale, barMax.y + 2 * scale), kWarm);
  }
  ImGui::Dummy(ImVec2(barW, barH + 6 * scale));
  const std::string ends = shownValue(t.min) + "  ...  " + shownValue(t.max) + (t.log ? "  (log)" : "");
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "%s", ends.c_str());
  std::string stretch = shownValue(lo) + " ... " + shownValue(hi);
  if (lo > hi) stretch += "  (reversed)";
  if (lo < t.min || hi > t.max) stretch += "  beyond the port: it stops at the end";
  ImGui::TextUnformatted(stretch.c_str());
}

bool drawParamPanel(ParamPanelState& state, Document& doc, const Engine& engine, const std::string& instrumentId, ImVec2 areaMin, ImVec2 areaMax) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  // a bild patch ("lead/gen") is shown like an instrument's graph, its blocks having no exposed columns, commands or song presets of their own
  const bool inPatch = instrumentId.find('/') != std::string::npos;
  Instrument patchOwner;
  const Instrument* owner = findInstrument(doc.project(), instrumentId.substr(0, instrumentId.find('/')));
  const Graph* graph = graphNamed(doc.project(), instrumentId);
  if (inPatch && owner && graph) { patchOwner.id = owner->id; patchOwner.graph = *graph; }
  const Instrument* instrument = !graph ? nullptr : inPatch ? &patchOwner : owner;
  if (state.instrument != instrumentId) { state.instrument = instrumentId; state.node.clear(); state.dragging = false; }
  const NodeRegistry& types = builtinNodes();
  if (!state.open) return false;

  const GraphNode* picked = nullptr;
  const NodeType* type = nullptr;
  if (instrument) {
    for (const GraphNode& node : instrument->graph.nodes) {
      const NodeType* t = types.find(node.type);
      if (!t || t->params.empty()) continue;
      if (!picked) { picked = &node; type = t; }
      if (node.id == state.node) { picked = &node; type = t; }
    }
  }
  if (picked) state.node = picked->id;

  // the window: first at the top right of the graph, then wherever the user puts it
  const float width = kNormalWidth * 1.25f * scale;
  if (!state.placed) {
    ImGui::SetNextWindowPos(ImVec2(std::max(areaMin.x, areaMax.x - width - 12 * scale - kTrailWidth * scale), areaMin.y + 12 * scale), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, 0), ImGuiCond_Always);
  }
  float height = wantedHeight(state.paramContent, picked ? static_cast<int>(type->params.size()) : 1, areaMax.y - areaMin.y, scale);
  ImGui::SetNextWindowSizeConstraints(ImVec2(kMinWidth * scale, 0), ImVec2(kMaxWidth * 3 * scale, FLT_MAX), pinHeight, &height);
  const std::string title = (picked ? picked->id + "  " + picked->type : std::string("no parameters")) + "###" + state.windowId;
  ImGui::PushStyleColor(ImGuiCol_TitleBg, colour(kAccent));
  ImGui::PushStyleColor(ImGuiCol_TitleBgActive, colour(kAccent));
  ImGui::PushStyleColor(ImGuiCol_Text, colour(kHiFg));
  ImGui::PushStyleColor(ImGuiCol_Border, textAlpha(26));   // a hairline round the panel, barely there
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, settings().panelBorders ? 1.0f : 0.0f);
  const bool visible = ImGui::Begin(title.c_str(), &state.open, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(4);
  drawRaisedWindow();
  if (state.placed && state.areaRight > 0 && areaMax.x != state.areaRight) ImGui::SetWindowPos(ImVec2(ImGui::GetWindowPos().x + (areaMax.x - state.areaRight), ImGui::GetWindowPos().y));
  state.areaRight = areaMax.x;
  state.placed = true;
  bool changed = false;
  if (!visible || !picked || !instrument) {
    if (visible && !picked) ImGui::TextColored(colour(kDimText), "no parameters");
    ImGui::End();
    return false;
  }
  ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * smallTextShare());   // a small face: more rows fit

  if (!inPatch) drawEditorButtons(state, *picked);   // (the drawing windows edit an instrument's own nodes)
  // the node's song presets (on by default for the big generators; the tick at the bottom shows or hides the row)
  if (!inPatch && presetRowShown(*picked) && drawSongPresetRow(state.presets, doc, engine, *instrument, *picked, ImGui::GetContentRegionAvail().x)) changed = true;
  std::vector<std::string> sampleEdit;   // the new list of samples, when one was changed (applied after the rows are drawn)
  if (nodePlaysSamples(picked->type)) sampleEdit = drawSampleList(doc.project(), *instrument, *picked);
  std::optional<std::string> sourceEdit;
  if (picked->type == "listen" || picked->type == "sidechain") {   // which instrument it listens to; the ones that would make a loop are not offered
    const std::vector<std::string> options = eligibleSources(doc.project(), instrumentId);
    const std::string now = std::find(options.begin(), options.end(), picked->source) != options.end() ? picked->source : std::string();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("listens to");
    ImGui::SameLine(0, 8 * ImGui::GetStyle().FontScaleDpi);
    ImGui::SetNextItemWidth(160 * ImGui::GetStyle().FontScaleDpi);
    if (ImGui::BeginCombo("##source", now.empty() ? "(none)" : now.c_str())) {
      if (ImGui::Selectable("(none)", now.empty()) && !now.empty()) sourceEdit = std::string();
      for (const std::string& id : options) if (ImGui::Selectable(id.c_str(), id == now) && id != now) sourceEdit = id;
      ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Instruments that already listen to this one are not offered: an instrument cannot hear itself, not even by way of others.");
  }

  std::set<std::string> wired;   // parameters a wire drives
  for (const Connection& c : instrument->graph.connections) {
    const std::string prefix = picked->id + ".@";
    if (c.to.rfind(prefix, 0) == 0) wired.insert(c.to.substr(prefix.size()));
  }

  // A range node, or an lfo wired to a parameter port, speaks in the units of the port it feeds: its lo and hi rows take that
  // port's limits. A wired lfo's swing settings are put away, an unwired one's lo and hi.
  const std::optional<PortTarget> target = speaksPortUnits(picked->type) ? portTargetOf(instrument->graph, types, picked->id) : std::nullopt;
  const auto putAway = [&](const std::string& name) {
    if (picked->type != "lfo") return false;
    if (target) return name == "amount" || name == "range" || name == "min" || name == "max";
    return name == "lo" || name == "hi";
  };
  const auto rowSpec = [&](const ParamSpec& spec) {
    if (!target || (spec.name != "lo" && spec.name != "hi")) return spec;
    ParamSpec ruled = spec;
    ruled.min = target->limits.min;
    ruled.max = target->limits.max;
    ruled.isInt = target->limits.isInt;
    ruled.def = portUnitDefault(picked->type, spec.name, target->limits).value_or(spec.def);
    return ruled;
  };

  // a row shows unless it is the bypass switch, put away (above), or Hide command parameters is on and a command writes it from a pattern
  const auto shown = [&](const ParamSpec& spec) {
    if (spec.name == "bypass" || putAway(spec.name)) return false;
    if (!settings().pvHideCc) return true;
    for (const Command& c : instrument->commands) if (c.node == picked->id && c.param == spec.name) return false;
    return true;
  };
  const float total = ImGui::GetContentRegionAvail().x;
  float nameW = 0;   // as wide as the longest name (and its port dot), not a share of the panel
  for (const ParamSpec& spec : type->params) if (shown(spec)) nameW = std::max(nameW, ImGui::CalcTextSize(spec.name.c_str()).x);
  nameW = std::min(nameW + 14 * scale, total * 0.5f);
  int shownRows = 0;
  for (const ParamSpec& spec : type->params) if (shown(spec)) shownRows++;
  const RowKeys keys = panelKeys(state.paramCursor, shownRows);
  int index = 0;
  for (const ParamSpec& spec : type->params) {
    if (!shown(spec)) continue;
    const bool chosen = index++ == state.paramCursor;
    const bool inPortUnits = target && (spec.name == "lo" || spec.name == "hi");
    if (drawRow(state, doc, engine, instrument, instrumentId, picked, rowSpec(spec), spec.name, wired.count(spec.name) > 0 || isIdleParam(engine, instrumentId, *picked, spec), total, nameW, chosen ? &keys : nullptr, chosen,
                inPortUnits ? &*target : nullptr)) changed = true;
  }
  if (picked->type == "range" || target) drawPortStrip(engine, instrumentId, *picked, target, total);
  std::optional<int> presetRowEdit;   // the song preset row switched on or off (applied after the rows are drawn)
  if (!inPatch) {   // (a block of a bild patch has no song presets of its own: the bild node's are the instrument's)
    bool rowOn = presetRowShown(*picked);
    ImGui::Spacing();
    if (checkbox("song presets", &rowOn)) presetRowEdit = rowOn == presetRowDefault(picked->type) ? -1 : (rowOn ? 1 : 0);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Show this node's song presets: kept in the song, recalled from a pattern with 00 and the number (20xx)");
  }
  ImGui::PopFont();
  state.paramContent = measuredContent();
  const std::string pickedId = picked->id;
  ImGui::End();
  if (!sampleEdit.empty()) { doc.apply(std::make_unique<SetNodeSamples>(instrumentId, pickedId, sampleEdit)); changed = true; }
  if (sourceEdit) { doc.apply(std::make_unique<SetNodeSource>(instrumentId, pickedId, *sourceEdit)); changed = true; }
  if (presetRowEdit) doc.apply(std::make_unique<SetPresetRow>(instrumentId, pickedId, *presetRowEdit));
  return changed;
}

}  // namespace wax::app

namespace wax::app {
namespace {

// A window of the exposed sliders of `instrumentId` (nothing is drawn when it exposes nothing). `closed` is set when its X was pressed; `pinState`:
// 0 no pin button, 1 "pin", 2 "unpin" (`pinPressed` is set when pressed).
bool drawExposedWindow(ParamPanelState& state, ExposedWindow& win, const char* windowId, const std::string& title, Document& doc, const Engine& engine,
                       const std::string& instrumentId, ImVec2 areaMin, ImVec2 areaMax, ImVec2 firstAt, bool* open, int pinState, bool* pinPressed) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const Instrument* instrument = findInstrument(doc.project(), instrumentId);
  win.min = win.max = ImVec2(0, 0);
  if (!instrument || instrument->exposed.empty()) return false;
  const NodeRegistry& types = builtinNodes();

  const float width = kNormalWidth * 1.1f * scale;
  // dragged about by its title, and wider or narrower by its edge; its height is its rows' (see pinHeight)
  if (!win.placed) {
    ImGui::SetNextWindowPos(firstAt, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, 0), ImGuiCond_Always);
  }
  float height = wantedHeight(win.content, static_cast<int>(instrument->exposed.size()) + (pinState ? 1 : 0), areaMax.y - areaMin.y, scale);
  ImGui::SetNextWindowSizeConstraints(ImVec2(kMinWidth * scale, 0), ImVec2(kMaxWidth * 3 * scale, FLT_MAX), pinHeight, &height);
  ImGui::PushStyleColor(ImGuiCol_TitleBg, colour(kAccent));
  ImGui::PushStyleColor(ImGuiCol_TitleBgActive, colour(kAccent));
  ImGui::PushStyleColor(ImGuiCol_Text, colour(kHiFg));
  ImGui::PushStyleColor(ImGuiCol_Border, textAlpha(26));   // a hairline round the panel, barely there
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, settings().panelBorders ? 1.0f : 0.0f);
  const bool visible = ImGui::Begin((title + "###" + windowId).c_str(), open, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(4);
  drawRaisedWindow();
  win.placed = true;
  win.min = ImGui::GetWindowPos();
  win.max = ImVec2(win.min.x + ImGui::GetWindowWidth(), win.min.y + ImGui::GetWindowHeight());
  bool changed = false;
  if (visible) {
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * smallTextShare());
    if (pinState && textButton(pinState == 2 ? "unpin" : "pin")) *pinPressed = true;
    const float total = ImGui::GetContentRegionAvail().x;
    float nameW = 0;   // as wide as the longest label (and its port dot), not a share of the panel
    for (const Exposed& e : instrument->exposed) nameW = std::max(nameW, ImGui::CalcTextSize((e.label.empty() ? e.param : e.label).c_str()).x);
    nameW = std::min(nameW + 14 * scale, total * 0.5f);
    const RowKeys keys = panelKeys(win.cursor, static_cast<int>(instrument->exposed.size()));
    int index = -1;
    for (const Exposed& e : instrument->exposed) {   // a row for each column the machine's patterns have
      index++;
      const GraphNode* node = nullptr;
      for (const GraphNode& n : instrument->graph.nodes) if (n.id == e.node) node = &n;
      const NodeType* type = node ? types.find(node->type) : nullptr;
      if (!type) continue;
      for (const ParamSpec& spec : type->params) {
        if (spec.name != e.param) continue;
        const std::string wiredTo = node->id + ".@" + spec.name;
        bool wired = false;
        for (const Connection& c : instrument->graph.connections) if (c.to == wiredTo) wired = true;
        if (drawRow(state, doc, engine, instrument, instrumentId, node, spec, e.label.empty() ? spec.name : e.label, wired, total, nameW, index == win.cursor ? &keys : nullptr, index == win.cursor)) changed = true;
      }
    }
    ImGui::PopFont();
    win.content = measuredContent();
  }
  ImGui::End();
  return changed;
}

}  // namespace

bool drawExposedDock(ParamPanelState& state, Document& doc, const Engine& engine, const std::string& instrumentId, ImVec2 areaMin, ImVec2 areaMax) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  return drawExposedWindow(state, state.dock, "exposed", "exposed", doc, engine, instrumentId, areaMin, areaMax, ImVec2(areaMin.x + 12 * scale, areaMin.y + 12 * scale), nullptr, 0, nullptr);
}

void keepPins(ParamPanelState& state, const Project& project) {
  std::vector<std::string>& wanted = settings().pinnedMachines;
  const auto has = [&](const std::string& id) { for (const Instrument& i : project.instruments) if (i.id == id) return true; return false; };
  bool changed = false;
  for (const auto& entry : state.pinned) {   // pinned by the user
    if (state.pinsSeen.count(entry.first) || std::find(wanted.begin(), wanted.end(), entry.first) != wanted.end()) continue;
    wanted.push_back(entry.first);
    changed = true;
  }
  for (const std::string& id : state.pinsSeen) {   // unpinned by the user (a machine the song lost was taken out below, not by the user)
    if (state.pinned.count(id) || !has(id)) continue;
    wanted.erase(std::remove(wanted.begin(), wanted.end(), id), wanted.end());
    changed = true;
  }
  if (changed) saveSettings();
  for (const std::string& id : wanted) if (has(id)) state.pinned.emplace(id, ExposedWindow());
  for (auto it = state.pinned.begin(); it != state.pinned.end();) it = has(it->first) ? std::next(it) : state.pinned.erase(it);
  state.pinsSeen.clear();
  for (const auto& entry : state.pinned) state.pinsSeen.insert(entry.first);
}

bool drawFloatPanels(ParamPanelState& state, Document& doc, const Engine& engine, const std::string& followInstrument, ImVec2 areaMin, ImVec2 areaMax) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  bool changed = false;
  int count = 0;
  std::string unpin;
  for (auto& [id, win] : state.pinned) {   // a window for each pinned machine
    bool open = true, pressed = false;
    const ImVec2 at(areaMin.x + (28 + 28 * count) * scale, areaMin.y + (28 + 28 * count) * scale);
    count++;
    if (drawExposedWindow(state, win, ("pin." + id).c_str(), id + " \xc2\xb7 parameters", doc, engine, id, areaMin, areaMax, at, &open, 2, &pressed)) changed = true;
    if (!open || pressed) unpin = id;
  }
  if (!unpin.empty()) state.pinned.erase(unpin);
  if (state.followOpen && !followInstrument.empty()) {   // the cursor lane's machine, with a pin
    bool open = true, pressed = false;
    const bool alreadyPinned = state.pinned.count(followInstrument) > 0;
    const ImVec2 at(areaMax.x - (kNormalWidth * 1.1f + 24) * scale, areaMin.y + 12 * scale);
    if (drawExposedWindow(state, state.follow, "follow", followInstrument + " \xc2\xb7 parameters", doc, engine, followInstrument, areaMin, areaMax, at, &open, alreadyPinned ? 2 : 1, &pressed)) changed = true;
    if (!open) state.followOpen = false;
    if (pressed) { if (alreadyPinned) state.pinned.erase(followInstrument); else state.pinned[followInstrument] = ExposedWindow(); }
  }
  return changed;
}

}  // namespace wax::app
