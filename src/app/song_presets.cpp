#include "app/song_presets.h"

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
  Json mine = Json::array();
  for (const Json& p : presetList(instrument)) if (presetScope(p) == node.id) mine.push_back(p);
  int chosen = row.chosen.count(key) ? row.chosen[key] : -1;
  bool chosenExists = false;
  for (const Json& p : mine) chosenExists |= p.value("id", -1) == chosen;
  if (!chosenExists) { chosen = -1; row.chosen.erase(key); }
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

}  // namespace wax::app
