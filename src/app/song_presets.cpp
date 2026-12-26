#include "app/song_presets.h"

#include <algorithm>
#include <optional>

#include "app/insert_menu.h"
#include "app/theme.h"
#include "app/widgets.h"
#include "core/node_registry.h"
#include "edit/presets.h"
#include "imgui.h"

namespace wax::app {

bool presetRowDefault(const std::string& nodeType) {
  const NodeType* type = builtinNodes().find(nodeType);
  return type && menuCategoryOf(nodeType) == "Sources" && type->params.size() >= 20;
}

bool presetRowShown(const GraphNode& node) { return node.presetRow >= 0 ? node.presetRow == 1 : presetRowDefault(node.type); }

std::vector<std::string> presetScopes(const Instrument& instrument) {
  std::vector<std::string> scopes{std::string()};
  for (const GraphNode& node : instrument.graph.nodes) {
    const NodeType* type = builtinNodes().find(node.type);
    if (type && !type->master && presetRowShown(node)) scopes.push_back(node.id);
  }
  return scopes;
}

namespace {

// The running value of a parameter, or nothing (the graph's then).
std::optional<double> liveValue(const Engine& engine, const std::string& address) {
  const ParamRegistry& registry = engine.registry();
  return registry.slotOf(address) >= 0 ? std::optional<double>(registry.get(address)) : std::nullopt;
}

// The presets of one node, in the order they were made.
Json presetsOfNode(const Instrument& instrument, const std::string& node) {
  Json mine = Json::array();
  for (const Json& p : presetList(instrument)) if (presetScope(p) == node) mine.push_back(p);
  return mine;
}

// The preset last chosen for the node ("instrument/node"), or -1 when there is none, or no more.
int chosenPreset(SongPresetRow& row, const std::string& key, const Json& mine) {
  const auto found = row.chosen.find(key);
  if (found == row.chosen.end()) return -1;
  for (const Json& p : mine) if (p.value("id", -1) == found->second) return found->second;
  row.chosen.erase(found);
  return -1;
}

}  // namespace

int saveSongPreset(Document& doc, const Engine& engine, const std::string& instrumentId, const std::string& node, const std::string& name) {
  const Instrument* instrument = doc.project().findInstrument(instrumentId);
  if (!instrument) throw std::runtime_error("No instrument " + instrumentId + ".");
  const auto live = [&](const std::string& address) { return liveValue(engine, address); };
  int id = 0;
  Json list = presetsWithAdded(*instrument, name, capturePreset(*instrument, live, node), id, capturePresetData(*instrument, node), node);
  doc.apply(std::make_unique<SetPresets>(instrumentId, std::move(list), "Save preset"));
  return id;
}

bool drawSongPresetRow(SongPresetRow& row, Document& doc, const Engine& engine, const Instrument& instrument, const GraphNode& node, float width) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const std::string key = instrument.id + "/" + node.id;
  bool changed = false;
  const Json mine = presetsOfNode(instrument, node.id);
  const int chosen = chosenPreset(row, key, mine);
  if (row.nameFor != key) {   // another node's row: its own name box
    row.nameFor = key;
    row.name[0] = 0;
    row.armed = false;
  }

  ImGui::PushID("songpresets");
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "%s presets", node.id.c_str());
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Song presets of this node: kept in the song, recalled from a pattern with 00 and the number (20xx). Ctrl+P in a Cmd cell lists them.");
  float lineX = ImGui::GetCursorPosX();
  bool first = true;
  const auto beside = [&](const char* text) {   // the next button on this line when it fits, else on the next
    const float w = ImGui::CalcTextSize(text).x + 10 * scale;
    if (!first) {
      ImGui::SameLine(0, 6 * scale);
      if (ImGui::GetCursorPosX() + w > lineX + width) ImGui::NewLine();
    }
    first = false;
  };
  for (const Json& p : mine) {
    const int id = p.value("id", 0);
    const std::string label = presetLabel(id) + " " + p.value("name", std::string());
    beside(label.c_str());
    ImGui::PushID(id);
    if (textButton(label.c_str(), id == chosen)) {
      row.chosen[key] = id;
      std::snprintf(row.name, sizeof row.name, "%s", p.value("name", std::string()).c_str());
      doc.apply(std::make_unique<RecallPreset>(instrument.id, id), false);
      row.status = "Recalled " + node.id + " preset " + presetLabel(id) + ".";
      changed = true;
    }
    ImGui::PopID();
  }
  if (mine.empty()) { beside("none yet"); ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "none yet"); }
  ImGui::SetNextItemWidth(std::min(width, 150 * scale));
  ImGui::InputTextWithHint("##name", "preset name", row.name, sizeof row.name);
  const bool enter = ImGui::IsItemDeactivatedAfterEdit() && ImGui::IsKeyPressed(ImGuiKey_Enter);
  try {
    const auto setPresets = [&](Json list, const char* what) { doc.apply(std::make_unique<SetPresets>(instrument.id, std::move(list), what)); changed = true; };
    const auto live = [&](const std::string& address) { return liveValue(engine, address); };
    ImGui::SameLine(0, 6 * scale);
    if (textButton("Save new") || enter) {
      const int id = saveSongPreset(doc, engine, instrument.id, node.id, row.name);
      row.chosen[key] = id;
      row.status = "Saved " + node.id + " preset " + presetLabel(id) + ".";
      changed = true;
    }
    ImGui::SameLine(0, 6 * scale);
    if (textButton("Overwrite")) {
      if (chosen < 0) row.status = "Click a preset to choose it first.";
      else { setPresets(presetsWithValues(instrument, chosen, capturePreset(instrument, live, node.id), capturePresetData(instrument, node.id)), "Overwrite preset"); row.status = "Replaced the preset with the current settings."; }
    }
    ImGui::SameLine(0, 6 * scale);
    if (textButton("Rename")) {
      if (chosen < 0) row.status = "Click a preset to choose it first.";
      else { setPresets(presetsWithName(instrument, chosen, row.name), "Rename preset"); row.status = "Renamed."; }
    }
    ImGui::SameLine(0, 6 * scale);
    if (textButton(row.armed ? "sure?" : "x")) {
      if (chosen < 0) row.status = "Click a preset to choose it first.";
      else if (!row.armed) row.armed = true;
      else {
        setPresets(presetsWithout(instrument, chosen), "Remove preset");
        row.chosen.erase(key);
        row.armed = false;
        row.status = "Removed the preset; the others keep their numbers.";
      }
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove the chosen preset (press twice); the others keep their numbers");
  } catch (const std::exception& e) { row.status = e.what(); }
  ImGui::PopID();
  return changed;
}

bool drawNodePresetMenu(SongPresetRow& row, Document& doc, const Engine& engine, const Instrument& instrument, const GraphNode& node) {
  const float scale = ImGui::GetStyle().FontScaleDpi, mark = 12 * scale;
  const std::string key = instrument.id + "/" + node.id, title = node.id + " presets";
  const Json mine = presetsOfNode(instrument, node.id);
  const int chosen = chosenPreset(row, key, mine);
  bool changed = false;
  if (ImGui::IsWindowAppearing()) row.menuName[0] = 0;

  float width = std::max(210 * scale, ImGui::CalcTextSize(title.c_str()).x + 30 * scale);
  for (const Json& p : mine) width = std::max(width, mark + ImGui::CalcTextSize((p.value("name", std::string()) + "    2000").c_str()).x);
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "%s", title.c_str());
  ImGui::SameLine(ImGui::GetStyle().WindowPadding.x + width - ImGui::CalcTextSize("(?)").x);
  helpMark("Presets of this node, kept in the song. Click one to recall it; the piano keys play on, so you can hear it.\n\n"
           "Add saves the node as it is now. A pattern recalls a preset with its number in the Cmd column (Ctrl+P there lists them).");

  // the list, its own scrollbar when it is long
  if (mine.empty()) ImGui::TextUnformatted("none yet");
  const float rowHeight = ImGui::GetTextLineHeight() + 2 * scale + ImGui::GetStyle().ItemSpacing.y;
  const bool longList = mine.size() > 14;
  if (longList) ImGui::BeginChild("list", ImVec2(width + ImGui::GetStyle().ScrollbarSize, 14 * rowHeight), false, ImGuiWindowFlags_NoNav);
  for (const Json& p : mine) {
    const int id = p.value("id", 0);
    ImGui::PushID(id);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    if (id == chosen) ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(at.x + 3 * scale, at.y + scale + ImGui::GetTextLineHeight() / 2), 2.5f * scale, kAccent);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + mark);
    if (menuRow(p.value("name", std::string()).c_str(), presetLabel(id).c_str(), width - mark)) {
      row.chosen[key] = id;
      doc.apply(std::make_unique<RecallPreset>(instrument.id, id), false);
      row.status = "Recalled " + node.id + " preset " + presetLabel(id) + ".";
      changed = true;
    }
    ImGui::PopID();
  }
  if (longList) ImGui::EndChild();
  ImGui::Separator();

  try {
    const float addWidth = ImGui::CalcTextSize("Add").x + 18 * scale;
    ImGui::SetNextItemWidth(width - addWidth - 6 * scale);
    bool add = ImGui::InputTextWithHint("##name", "name for the current state", row.menuName, sizeof row.menuName, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine(0, 6 * scale);
    add |= flatButton("Add");
    if (add) {
      const int id = saveSongPreset(doc, engine, instrument.id, node.id, row.menuName);
      row.chosen[key] = id;
      row.menuName[0] = 0;
      row.status = "Saved " + node.id + " preset " + presetLabel(id) + ".";
      changed = true;
    }
    const auto live = [&](const std::string& address) { return liveValue(engine, address); };
    if (flatButton("Overwrite", chosen >= 0)) {
      doc.apply(std::make_unique<SetPresets>(instrument.id, presetsWithValues(instrument, chosen, capturePreset(instrument, live, node.id), capturePresetData(instrument, node.id)), "Overwrite preset"));
      row.status = "Preset " + presetLabel(chosen) + " now holds the current state.";
      changed = true;
    }
    ImGui::SameLine(ImGui::GetStyle().WindowPadding.x + width - ImGui::CalcTextSize("Remove").x - 18 * scale);
    if (flatButton("Remove", chosen >= 0, removeColour())) {
      doc.apply(std::make_unique<SetPresets>(instrument.id, presetsWithout(instrument, chosen), "Remove preset"));
      row.chosen.erase(key);
      row.status = "Removed the preset; the others keep their numbers.";
      changed = true;
    }
  } catch (const std::exception& e) { row.status = e.what(); }
  return changed;
}

}  // namespace wax::app
