#include "app/preset_popup.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <vector>

#include "app/song_presets.h"
#include "app/theme.h"
#include "app/widgets.h"
#include "edit/presets.h"
#include "imgui.h"

namespace wax::app {

bool PresetPopup::hasKeys() const { return open || closedFrame == ImGui::GetFrameCount(); }

namespace {

const Column* cmdColumnAt(const CellEditor& editor, const Engine& engine) {
  const std::vector<Column>& columns = engine.laneColumns(editor.lane());
  if (editor.cell() < 0 || editor.cell() >= static_cast<int>(columns.size())) return nullptr;
  const Column& c = columns[static_cast<std::size_t>(editor.cell())];
  return c.kind == ColumnKind::Cmd ? &c : nullptr;
}

std::string lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

void close(PresetPopup& popup) {
  popup.open = false;
  popup.closedFrame = ImGui::GetFrameCount();
}

}  // namespace

std::string openPresetPopup(PresetPopup& popup, const CellEditor& editor, const Document& doc, const Engine& engine) {
  const Column* column = cmdColumnAt(editor, engine);
  if (!column) return "Ctrl+P works in a Cmd column.";
  const Lane* lane = nullptr;
  for (const Lane& l : doc.project().lanes) if (l.id == editor.lane()) lane = &l;
  if (!lane) return "No lane here.";
  popup.open = true;
  popup.lane = lane->id;
  popup.instrument = column->target.empty() ? lane->instrument : column->target;   // (a meta machine's Cmd proxy: the other machine's presets)
  popup.typed.clear();
  popup.at = 0;
  return "";
}

bool drawPresetPopup(PresetPopup& popup, CellEditor& editor, Document& doc, const Engine& engine) {
  if (!popup.open) return false;
  const Instrument* instrument = doc.project().findInstrument(popup.instrument);
  if (!instrument || editor.lane() != popup.lane) { close(popup); return false; }
  const float scale = ImGui::GetStyle().FontScaleDpi;
  ImGuiIO& io = ImGui::GetIO();

  // typing filters (or names a new preset)
  for (const ImWchar c : io.InputQueueCharacters)
    if (c >= 32 && c < 127 && popup.typed.size() < 32) { popup.typed += static_cast<char>(c); popup.at = 0; }
  io.InputQueueCharacters.resize(0);
  if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && !popup.typed.empty()) { popup.typed.pop_back(); popup.at = 0; }

  // the lines: the presets that match, grouped, then the save lines
  struct Line { std::string text; int preset = -1; std::string saveScope; bool save = false; };
  std::vector<Line> lines;
  std::vector<std::pair<std::string, std::vector<int>>> groups;   // heading -> indices into lines
  const std::string query = lower(popup.typed);
  const Json all = presetList(*instrument);
  std::vector<std::string> scopes{std::string()};
  for (const Json& p : all) if (!presetScope(p).empty() && std::find(scopes.begin(), scopes.end(), presetScope(p)) == scopes.end()) scopes.push_back(presetScope(p));
  for (const std::string& scope : scopes) {
    std::vector<int> members;
    for (const Json& p : all) {
      if (presetScope(p) != scope) continue;
      const std::string name = p.value("name", std::string()), number = presetLabel(p.value("id", 0));
      if (!query.empty() && lower(name).find(query) == std::string::npos && lower(number) != query) continue;
      members.push_back(static_cast<int>(lines.size()));
      lines.push_back({number + "  " + name, p.value("id", 0), "", false});
    }
    if (!members.empty()) groups.push_back({scope.empty() ? "instrument" : scope, members});
  }
  const int presetLines = static_cast<int>(lines.size());
  for (const std::string& scope : presetScopes(*instrument))
    lines.push_back({"+ save " + (scope.empty() ? std::string("instrument") : scope) + " as new" + (popup.typed.empty() ? std::string("...") : ": " + popup.typed), -1, scope, true});
  const int count = static_cast<int>(lines.size());
  if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) popup.at = (popup.at + 1) % std::max(1, count);
  if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) popup.at = (popup.at + count - 1) % std::max(1, count);
  popup.at = std::clamp(popup.at, 0, std::max(0, count - 1));

  int run = -1;
  if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) run = popup.at;
  if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) { close(popup); return false; }

  ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.3f, io.DisplaySize.y * 0.22f), ImGuiCond_Appearing);
  ImGui::SetNextWindowSizeConstraints(ImVec2(300 * scale, 0), ImVec2(520 * scale, io.DisplaySize.y * 0.6f));
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav;
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(withAlpha(kBg, 250)));
  ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(withAlpha(kText, 80)));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
  const bool shown = ImGui::Begin("##presetpopup", nullptr, flags);
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(2);
  if (shown) {
    const ImVec4 dim = ImGui::ColorConvertU32ToFloat4(kDimText);
    ImGui::TextColored(dim, "%s \xC2\xB7 song presets", popup.lane.c_str());
    if (popup.typed.empty()) ImGui::TextColored(dim, "type to find, or to name a new preset");
    else ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccent), "find: %s", popup.typed.c_str());
    const auto lineAt = [&](int index, float indent) {
      const bool on = index == popup.at;
      ImGui::SetCursorPosX(ImGui::GetCursorPosX() + indent);
      ImGui::PushID(index);
      if (ImGui::Selectable(lines[static_cast<std::size_t>(index)].text.c_str(), on)) run = index;
      if (on && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
      ImGui::PopID();
    };
    for (const auto& [heading, members] : groups) {
      ImGui::TextColored(dim, "%s", heading.c_str());
      for (const int index : members) lineAt(index, 10 * scale);
    }
    if (presetLines == 0) ImGui::TextColored(dim, all.empty() ? "No presets yet." : "No preset has that name.");
    ImGui::Separator();
    for (int index = presetLines; index < count; index++) lineAt(index, 0);
  }
  ImGui::End();

  if (run < 0 || run >= count) return false;
  const Line chosen = lines[static_cast<std::size_t>(run)];
  close(popup);
  int number = chosen.preset;
  bool changed = false;
  if (chosen.save) {
    try {
      number = saveSongPreset(doc, engine, popup.instrument, chosen.saveScope, popup.typed);
      changed = true;
    } catch (const std::exception& e) { popup.message = e.what(); return false; }
  }
  if (editor.writeCommand(0, number)) {
    popup.message = "Preset " + presetLabel(number) + " written.";
    return true;
  }
  popup.message = chosen.save ? "Saved preset " + presetLabel(number) + "; no pattern here to write it into." : "No pattern here.";
  return changed;
}

}  // namespace wax::app
