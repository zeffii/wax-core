#include "app/machine_help.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>

#include "app/column_info.h"
#include "app/theme.h"
#include "app/widgets.h"
#include "imgui.h"
#include "seq/names.h"

namespace wax::app {
namespace {

const std::map<std::string, const char*>& helpTexts() {
  static const std::map<std::string, const char*> table = {
#include "app/cmd_help_table.inc"
  };
  return table;
}

const char* helpFor(const std::string& key) {
  const auto found = helpTexts().find(key);
  return found == helpTexts().end() ? nullptr : found->second;
}

std::string lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

struct Row {
  int id = 0;
  std::string hex, name, range, help;
  bool resets = false;   // the A0 to AF row: covers them all
};

}  // namespace

int drawMachineHelp(MachineHelp& h, const Project& project, const Lane* lane, const std::vector<Column>& columns, int focus, int* value) {
  if (!h.open) return -1;
  const float scale = ImGui::GetStyle().FontScaleDpi;
  ImGui::SetNextWindowSize(ImVec2(560 * scale, 600 * scale), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - 600 * scale, 90 * scale), ImGuiCond_FirstUseEver);
  const std::string title = std::string(lane ? lane->id : "no lane") + "  machine help###machinehelp";
  int clicked = -1;
  if (ImGui::Begin(title.c_str(), &h.open)) {
    pushReadingText();
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##find", "find a command or column", h.find.data(), h.find.size());
    if (ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) { if (h.find[0]) h.find[0] = 0; else h.open = false; }
    const std::string q = lower(h.find.data());
    const auto has = [&](std::initializer_list<std::string> texts) { if (q.empty()) return true; for (const std::string& t : texts) if (lower(t).find(q) != std::string::npos) return true; return false; };
    const ImVec4 dim = ImGui::ColorConvertU32ToFloat4(kDimText), warm = ImGui::ColorConvertU32ToFloat4(kWarm);
    if (!lane) ImGui::TextColored(dim, "No lane.");
    else {
      // the columns
      bool heading = false;
      const Column* cmd = nullptr;
      for (const Column& c : columns) {
        if (c.kind == ColumnKind::Cmd) { cmd = &c; continue; }
        if (c.kind == ColumnKind::Spacer) continue;
        const std::string name = c.longName.empty() ? c.label : c.longName, note = columnNote(project, *lane, c);
        if (!has({c.label, name, note})) continue;
        if (!heading) { ImGui::TextColored(dim, "COLUMNS"); heading = true; }
        ImGui::TextColored(warm, "%-5s", c.label.c_str());
        ImGui::SameLine(0, 8 * scale);
        ImGui::TextUnformatted(name.c_str());
        ImGui::SameLine(0, 10 * scale);
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(dim, "%s", note.c_str());
        ImGui::PopTextWrapPos();
      }
      // the commands, by number; the sixteen resets share one row
      if (cmd) {
        std::vector<Row> rows;
        bool resets = false;
        for (const CommandTarget& t : cmd->commands) {
          Row r;
          r.id = t.id;
          char hex[4];
          std::snprintf(hex, sizeof hex, "%02X", t.id);
          r.hex = hex;
          if (t.reset) {
            if (resets) continue;
            resets = true;
            r.hex = "A0-AF"; r.name = "Reset settings"; r.resets = true;
            if (const char* text = helpFor("special:reset")) r.help = text;
          } else if (t.setting) {
            r.name = t.setting == 1 ? "Save settings" : "Load settings";
            if (const char* text = helpFor(t.setting == 1 ? "special:save" : "special:load")) r.help = text;
          } else {
            std::string node, param;
            const std::string instrumentId = cmd->target.empty() ? lane->instrument : cmd->target;
            for (const Instrument& inst : project.instruments) if (inst.id == instrumentId) for (const Command& k : inst.commands) if (k.id == t.id) { node = k.node; param = k.param; }
            r.name = longName(param);
            r.range = commandRange(project, *lane, *cmd, t);
            const char* text = helpFor(node + "." + param);
            if (!text) text = helpFor(param + (t.fixed ? "*" : ""));
            if (text) r.help = text;
          }
          rows.push_back(r);
        }
        if (!cmd->presets.empty()) {
          Row r;
          r.id = 0; r.hex = "00"; r.name = "Recall preset";
          r.help = "The value is the preset's number (" + std::to_string(cmd->presets.size()) + " in this song for this instrument, listed under PRESETS). A preset for one node changes only that node.";
          rows.push_back(r);
        }
        std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.id < b.id; });
        ImGui::Dummy(ImVec2(1, 4 * scale));
        ImGui::TextColored(dim, "COMMANDS");
        ImGui::SameLine(0, 8 * scale);
        helpMark("In the Cmd column: two digits for the command, then a four-digit value. Click a command to write it into the Cmd cell under the cursor.");
        int shown = 0;
        for (const Row& r : rows) {
          if (!has({r.hex, r.name, r.help, r.range})) continue;
          shown++;
          ImGui::PushID(r.id);
          const bool on = focus >= 0 && (r.id == focus || (r.resets && focus >= 0xA0 && focus <= 0xAF));
          const ImVec2 at = ImGui::GetCursorScreenPos();
          ImGui::BeginGroup();
          ImGui::TextColored(warm, "%s", r.hex.c_str());
          ImGui::SameLine(0, 8 * scale);
          ImGui::TextUnformatted(r.name.c_str());
          if (!r.range.empty()) { ImGui::SameLine(0, 10 * scale); ImGui::TextColored(dim, "%s", r.range.c_str()); }
          if (!r.help.empty()) {
            ImGui::Indent(18 * scale);
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(dim, "%s", r.help.c_str());
            ImGui::PopTextWrapPos();
            ImGui::Unindent(18 * scale);
          }
          ImGui::EndGroup();
          const ImVec2 end = ImGui::GetItemRectMax();
          if (on) ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(at.x + ImGui::GetContentRegionAvail().x, end.y), withAlpha(kAccent, 40));
          if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) clicked = r.resets ? 0xA0 : r.id;
          }
          ImGui::Dummy(ImVec2(1, 3 * scale));
          ImGui::PopID();
        }
        if (!shown) ImGui::TextColored(dim, "No command matches.");
        // the song's presets for this instrument, grouped by who they are for (the instrument, then each node): a click writes 00 and the number
        std::vector<const PresetValues*> presets;
        for (const PresetValues& p : cmd->presets) {
          char number[8];
          std::snprintf(number, sizeof number, "%04X", p.id);
          if (has({number, p.name, p.node.empty() ? std::string("instrument") : p.node})) presets.push_back(&p);
        }
        if (!presets.empty()) {
          ImGui::Dummy(ImVec2(1, 4 * scale));
          ImGui::TextColored(dim, "PRESETS");
          ImGui::SameLine(0, 8 * scale);
          helpMark("00 and the number recalls one: 10xx the instrument's, 20xx a node's (that node only). Click one to write it into the Cmd cell under the cursor.");
          std::vector<std::string> scopes{std::string()};
          for (const PresetValues* p : presets) if (!p->node.empty() && std::find(scopes.begin(), scopes.end(), p->node) == scopes.end()) scopes.push_back(p->node);
          for (const std::string& scope : scopes) {
            bool titled = false;
            for (const PresetValues* p : presets) {
              if (p->node != scope) continue;
              if (!titled) { ImGui::TextColored(dim, "%s", scope.empty() ? "instrument" : scope.c_str()); titled = true; }
              ImGui::PushID(p->id + 0x10000);
              char cell[12];
              std::snprintf(cell, sizeof cell, "00%04X", p->id);
              ImGui::BeginGroup();
              ImGui::TextColored(warm, "  %s", cell);
              ImGui::SameLine(0, 8 * scale);
              ImGui::TextUnformatted(p->name.c_str());
              ImGui::EndGroup();
              if (ImGui::IsItemHovered()) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { clicked = 0; if (value) *value = p->id; }
              }
              ImGui::PopID();
            }
          }
        }
      } else ImGui::TextColored(dim, "This machine has no commands; everything it takes is in the columns above.");
    }
    popReadingText();
  }
  ImGui::End();
  return clicked;
}

}  // namespace wax::app
