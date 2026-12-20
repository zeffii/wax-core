#include "app/meta_editor.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "app/theme.h"
#include "app/widgets.h"
#include "seq/columns.h"
#include "seq/names.h"

namespace wax::app {
namespace {

constexpr const char* kMaster = "master";

// One thing another instrument offers to play, ready to become a column (port of proxyChoices in seq/metacolumns.js).
struct Choice {
  std::string label;
  MetaColumn spec;
};

std::string paramName(const Instrument& target, const Exposed& e) {
  if (!e.longName.empty()) return e.longName;
  std::set<std::string> nodes;
  for (const Exposed& x : target.exposed) nodes.insert(x.node);
  return longName(e.param) + (nodes.size() > 1 ? " \xc2\xb7 " + e.node : std::string());
}

std::vector<Choice> proxyChoices(const Instrument& def) {
  std::vector<Choice> out;
  const int pairs = def.noteColumns == 0 ? 0 : std::clamp(def.noteColumns, 1, 8);
  const auto spec = [&](const char* role, int nc, int tc) { MetaColumn c; c.instrument = def.id; c.role = role; c.nc = nc; c.tc = tc; return c; };
  for (int nc = 0; nc < pairs; nc++) {
    const std::string suffix = pairs > 1 ? " " + std::to_string(nc + 1) : std::string();
    out.push_back({"Note" + suffix, spec("note", nc, 0)});
    out.push_back({"Note" + suffix + ", relative to a root", spec("rnote", nc, 0)});
    if (!def.noVel) out.push_back({"Velocity" + suffix, spec("vel", nc, 0)});
  }
  for (std::size_t tc = 0; tc < def.triggers.size(); tc++) {
    const Trigger& t = def.triggers[tc];
    out.push_back({!t.longName.empty() ? t.longName : t.label, spec("trig", 0, static_cast<int>(tc))});
  }
  for (const Exposed& e : def.exposed) {
    MetaColumn c = spec("param", 0, 0);
    c.node = e.node;
    c.param = e.param;
    out.push_back({paramName(def, e), c});
  }
  if (!def.commands.empty() || !def.raw.value("presets", Json::array()).empty()) out.push_back({"Commands and presets (Cmd)", spec("cmd", 0, 0)});
  return out;
}

bool same(const MetaColumn& a, const MetaColumn& b) {
  return a.instrument == b.instrument && a.role == b.role && a.nc == b.nc && a.tc == b.tc && a.node == b.node && a.param == b.param;
}

std::string freeId(const std::vector<MetaColumn>& list) {
  int n = static_cast<int>(list.size()) + 1;
  const auto taken = [&](const std::string& id) { return std::any_of(list.begin(), list.end(), [&](const MetaColumn& c) { return c.id == id; }); };
  while (taken("c" + std::to_string(n))) n++;
  return "c" + std::to_string(n);
}

const char* tokenName(Token token) {
  switch (token) {
    case Token::Note: return "note";
    case Token::Hex1: return "1hex";
    case Token::Hex4: return "4hex";
    case Token::Cmd: return "cmd";
    default: return "2hex";
  }
}

std::string rootName(int root) {
  static const char* const names[12] = {"C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"};
  const int semitones = std::clamp(root, 12, 127) - 12;
  return std::string(names[semitones % 12]) + std::to_string(semitones / 12);
}

// "C-4", "c#3", "D4" -> a MIDI number (C-4 is 60), as the root box takes it.
std::optional<int> noteOfName(const std::string& name) {
  static const int classes[7] = {9, 11, 0, 2, 4, 5, 7};   // A..G
  if (name.size() < 2) return std::nullopt;
  const char letter = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
  if (letter < 'A' || letter > 'G') return std::nullopt;
  std::size_t at = 1;
  int sign = 0;
  if (name[at] == '#') { sign = 1; at++; } else if (name[at] == 'b') { sign = -1; at++; } else if (name[at] == '-') at++;
  if (at + 1 != name.size() || !std::isdigit(static_cast<unsigned char>(name[at]))) return std::nullopt;
  const int midi = (name[at] - '0' + 1) * 12 + classes[letter - 'A'] + sign;
  return midi >= 0 && midi <= 127 ? std::optional<int>(midi) : std::nullopt;
}

bool blankCell(const std::string& cell) { return cell.find_first_not_of(".|") == std::string::npos; }

}  // namespace

MetaEditorResult drawMetaEditor(MetaEditorState& state, Document& doc, const Engine& engine, const std::string& metaId, float scale) {
  MetaEditorResult result;
  const Project& project = doc.project();
  const Instrument* meta = project.findInstrument(metaId);
  if (!meta || !meta->isMeta) return result;
  if (state.meta != metaId) state = MetaEditorState{metaId};
  const std::vector<MetaColumn>& specs = meta->metaColumns;
  const Lane* lane = nullptr;
  for (const Lane& l : project.lanes) if (l.instrument == metaId) { lane = &l; break; }

  // what each column came out as (none for one whose machine is gone), and where its cells stand in a row
  std::vector<Column> built;
  try { built = buildColumns(*meta, project, engine.registry()); } catch (const std::exception&) {}
  std::map<std::string, std::pair<const Column*, int>> builtOf;   // spec id -> its column and its cell's place
  {
    const std::vector<int> visible = visibleMetaSpecs(*meta, project);
    for (std::size_t i = 0; i < visible.size() && i < built.size(); i++) builtOf[specs[static_cast<std::size_t>(visible[i])].id] = {&built[i], static_cast<int>(i)};
  }
  const auto holdsData = [&](const std::string& id) {
    const auto found = builtOf.find(id);
    if (!lane || found == builtOf.end()) return false;
    const std::size_t at = static_cast<std::size_t>(found->second.second);
    for (const Pattern& pattern : lane->patterns)
      for (const std::string& row : pattern.rows) {
        std::istringstream words(row);
        std::string cell;
        for (std::size_t i = 0; i <= at && words >> cell; i++)
          if (i == at && !blankCell(cell)) return true;
      }
    return false;
  };
  const auto apply = [&](std::vector<MetaColumn> next, const std::string& label, const std::string& note) {
    doc.apply(std::make_unique<SetMetaColumns>(metaId, std::move(next), label));
    state.note = note;
    result.changed = true;
  };
  const auto at = [&](const std::string& id) {
    for (std::size_t i = 0; i < specs.size(); i++) if (specs[i].id == id) return static_cast<int>(i);
    return -1;
  };
  const auto insertAt = [&]() { const int i = at(state.selected); return state.insertAfter && i >= 0 ? i + 1 : static_cast<int>(specs.size()); };
  const ImVec4 dim = ImGui::ColorConvertU32ToFloat4(kDimText), text = ImGui::ColorConvertU32ToFloat4(kText);

  // ---- the head line (in from the left edge, clear of the browser's grip)
  ImGui::Indent(14 * scale);
  ImGui::Dummy(ImVec2(0, 4 * scale));
  ImGui::TextColored(dim, "Machine");
  ImGui::SameLine();
  ImGui::TextColored(text, "%s", metaId.c_str());
  ImGui::SameLine();
  ImGui::TextColored(dim, "(meta): it plays other instruments.");
  ImGui::SameLine();
  helpMark("Each of its pattern columns is a proxy of one thing of another instrument: its notes, a velocity, a trigger or a shown parameter. "
           "A new column is empty in every pattern; nothing already written moves. Headers are automatic: n1 n2 notes, v1 velocities, t1 triggers, "
           "p1 p2 parameters, c1 Cmd columns, numbered in column order. A Cmd column sends the other machine its commands and recalls its song presets (00 and the number; Ctrl+P lists them). A relative note is a 2hex cell: 80 plays the root note, 81 a semitone above, 7F one below, "
           "00 is a note off. A machine that only a meta machine plays needs no lane of its own.");
  ImGui::Dummy(ImVec2(0, 4 * scale));

  const float leftW = 240 * scale;
  // ---- the left side: what can be played
  ImGui::BeginChild("metaleft", ImVec2(leftW, 0), false);
  ImGui::TextColored(dim, "INSTRUMENTS IN THE SONG");
  if (textButton("+ Spacer (a gap between groups)")) {
    std::vector<MetaColumn> next = specs;
    MetaColumn gap;
    gap.role = "spacer";
    gap.id = freeId(next);
    next.insert(next.begin() + insertAt(), gap);
    state.selected = gap.id;
    apply(std::move(next), "Add a spacer", "Added a spacer. Give it a header to name the group after it.");
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("A rule between groups of columns; its header, if you give it one, names the group to its right");
  bool any = false;
  for (const Instrument& def : project.instruments) {
    if (def.id == metaId || def.id == kMaster || def.isMeta) continue;
    any = true;
    const std::vector<Choice> choices = proxyChoices(def);
    int used = 0;
    for (const Choice& c : choices) if (std::any_of(specs.begin(), specs.end(), [&](const MetaColumn& s) { return same(s, c.spec); })) used++;
    const bool unfolded = state.open.count(def.id) > 0;
    ImGui::PushID(def.id.c_str());
    char head[160];
    std::snprintf(head, sizeof head, "%s %s", unfolded ? "v" : ">", def.id.c_str());
    if (textButton(head, false, true)) { if (unfolded) state.open.erase(def.id); else state.open.insert(def.id); }
    ImGui::SameLine(0, 10 * scale);
    if (used) ImGui::TextColored(dim, "%d used", used); else ImGui::TextColored(dim, "%d things", static_cast<int>(choices.size()));
    if (unfolded) {
      ImGui::Indent(14 * scale);
      for (std::size_t ci = 0; ci < choices.size(); ci++) {
        const Choice& choice = choices[ci];
        std::vector<int> have;
        for (std::size_t i = 0; i < specs.size(); i++) if (same(specs[i], choice.spec)) have.push_back(static_cast<int>(i));
        char row[200];
        if (have.size() > 1) std::snprintf(row, sizeof row, "[x] %s  x%d", choice.label.c_str(), static_cast<int>(have.size()));
        else std::snprintf(row, sizeof row, "[%c] %s", have.empty() ? ' ' : 'x', choice.label.c_str());
        ImGui::PushID(static_cast<int>(ci));
        const bool clicked = textButton(row, !have.empty());
        ImGui::PopID();
        if (clicked) {
          if (!have.empty()) {   // the last of them goes; one that holds data only at a second click
            const MetaColumn& last = specs[static_cast<std::size_t>(have.back())];
            if (holdsData(last.id) && state.pending != last.id) { state.pending = last.id; state.note = "That column holds data: click again to remove it."; }
            else {
              const std::string gone = last.id;
              std::vector<MetaColumn> next = specs;
              next.erase(next.begin() + have.back());
              if (state.selected == gone) state.selected.clear();
              state.pending.clear();
              apply(std::move(next), "Remove a column", "Removed the column of " + choice.label + ".");
            }
          } else {
            const bool first = std::none_of(specs.begin(), specs.end(), [&](const MetaColumn& s) { return s.instrument == def.id; });
            std::vector<MetaColumn> next = specs;
            MetaColumn added = choice.spec;
            added.id = freeId(next);
            next.insert(next.begin() + insertAt(), added);
            state.selected = added.id;
            apply(std::move(next), "Add a column", "Added a column for " + choice.label + ".");
            if (first) result.bound = def.id;   // the machine is played from here now
          }
          break;   // (the lists changed under us)
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(have.empty() ? "Click to add a column for it" : "Click to remove the column (the last one, if there are several)");
      }
      ImGui::Unindent(14 * scale);
    }
    ImGui::PopID();
    if (result.changed) break;
  }
  if (!any) ImGui::TextColored(dim, "No other instruments yet.");
  ImGui::EndChild();

  ImGui::SameLine(0, 16 * scale);
  // ---- the right side: the columns
  ImGui::BeginChild("metaright", ImVec2(0, 0), false);
  ImGui::TextColored(dim, "COLUMNS, LEFT TO RIGHT");
  if (result.changed) { ImGui::EndChild(); ImGui::Unindent(14 * scale); return result; }   // (drawn afresh next frame from what the project now holds)
  if (specs.empty()) ImGui::TextColored(dim, "No columns yet: pick something on the left.");
  else if (ImGui::BeginTable("metacolumns", 6, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX, ImVec2(0, std::max(80 * scale, ImGui::GetContentRegionAvail().y - 70 * scale)))) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("#");
    ImGui::TableSetupColumn("Header");
    ImGui::TableSetupColumn("Source");
    ImGui::TableSetupColumn("Kind");
    ImGui::TableSetupColumn("Width");
    ImGui::TableSetupColumn("Root");
    ImGui::PushStyleColor(ImGuiCol_Text, dim);
    ImGui::TableHeadersRow();
    ImGui::PopStyleColor();
    for (std::size_t i = 0; i < specs.size() && !result.changed; i++) {
      const MetaColumn& s = specs[i];
      const bool spacer = s.role == "spacer";
      const auto found = builtOf.find(s.id);
      const Column* column = found == builtOf.end() ? nullptr : found->second.first;
      ImGui::PushID(s.id.c_str());
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      char number[16]; std::snprintf(number, sizeof number, "%d", static_cast<int>(i) + 1);
      if (ImGui::Selectable(number, s.id == state.selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) { state.selected = s.id; state.pending.clear(); }
      ImGui::TableNextColumn();   // the header: up to 8 letters, typed (empty: the automatic one)
      {
        char buffer[16];
        std::snprintf(buffer, sizeof buffer, "%s", s.header.c_str());
        ImGui::SetNextItemWidth(ImGui::CalcTextSize("MMMMMMMM").x + 8 * scale);
        const std::string hint = spacer ? "group" : column ? column->label : "";
        ImGui::InputTextWithHint("##header", hint.c_str(), buffer, 9);
        if (ImGui::IsItemActivated()) state.selected = s.id;
        if (ImGui::IsItemDeactivatedAfterEdit()) {
          std::string typed = buffer;
          typed.erase(0, typed.find_first_not_of(' '));
          typed.erase(typed.find_last_not_of(' ') + 1);
          if (typed != s.header) {
            std::vector<MetaColumn> next = specs;
            next[i].header = typed;
            apply(std::move(next), "Column header", "");
          }
        }
      }
      ImGui::TableNextColumn();   // what it plays
      if (spacer) ImGui::TextColored(dim, "(spacer)");
      else if (column) ImGui::TextUnformatted(column->longName.c_str());
      else ImGui::TextColored(dim, "%s (not there)", s.instrument.c_str());
      ImGui::TableNextColumn();   // the kind: a note as it is or relative to a root
      if (s.role == "note" || s.role == "rnote") {
        ImGui::SetNextItemWidth(ImGui::CalcTextSize("Note, relative").x + 30 * scale);
        if (ImGui::BeginCombo("##kind", s.role == "note" ? "Note, as is" : "Note, relative")) {
          for (const char* role : {"note", "rnote"}) {
            if (ImGui::Selectable(std::string(role) == "note" ? "Note, as is" : "Note, relative", s.role == role) && s.role != role) {
              std::vector<MetaColumn> next = specs;
              next[i].role = role;
              apply(std::move(next), "Column kind", "The cells of that column are cleared, as a note and a relative note are not the same.");
            }
          }
          ImGui::EndCombo();
        }
      } else {
        ImGui::TextUnformatted(spacer ? "Spacer" : s.role == "vel" ? "Velocity" : s.role == "trig" ? "Trigger" : s.role == "cmd" ? "Command" : "Value");
      }
      ImGui::TableNextColumn();   // the width: a parameter's can be chosen
      if (s.role == "param") {
        int bits = s.bits;
        if (!bits) if (const Instrument* target = project.findInstrument(s.instrument))
          for (const Exposed& e : target->exposed) if (e.node == s.node && e.param == s.param) bits = e.bits;
        if (!bits) bits = 8;
        const char* name = bits == 4 ? "1hex" : bits == 16 ? "4hex" : "2hex";
        ImGui::SetNextItemWidth(ImGui::CalcTextSize("4hex").x + 30 * scale);
        if (ImGui::BeginCombo("##width", name)) {
          for (const int b : {4, 8, 16}) {
            if (ImGui::Selectable(b == 4 ? "1hex" : b == 16 ? "4hex" : "2hex", b == bits) && b != bits) {
              std::vector<MetaColumn> next = specs;
              next[i].bits = b;
              apply(std::move(next), "Column width", "");
            }
          }
          ImGui::EndCombo();
        }
      } else if (spacer) {
        ImGui::TextColored(dim, "as wide as its header");
      } else if (column) {
        ImGui::TextColored(dim, "%s", tokenName(column->token));
      }
      ImGui::TableNextColumn();   // a relative note's root
      if (s.role == "rnote") {
        char buffer[8];
        std::snprintf(buffer, sizeof buffer, "%s", rootName(s.root).c_str());
        ImGui::SetNextItemWidth(ImGui::CalcTextSize("C#4").x + 10 * scale);
        ImGui::InputText("##root", buffer, 4);
        if (ImGui::IsItemDeactivatedAfterEdit()) {
          std::string typed = buffer;
          if (!typed.empty()) typed[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(typed[0])));
          const std::optional<int> midi = noteOfName(typed);
          if (midi && *midi >= 12 && *midi != s.root) {
            std::vector<MetaColumn> next = specs;
            next[i].root = *midi;
            apply(std::move(next), "Root note", "");
          }
        }
        ImGui::SameLine();
        ImGui::TextColored(dim, "80 = root");
      }
      ImGui::PopID();
    }
    ImGui::EndTable();
  }

  // ---- the buttons for the picked column
  if (!result.changed && !specs.empty()) {
    const int i = at(state.selected);
    const bool has = i >= 0;
    const auto button = [&](const char* label, bool enabled, const char* tip) {
      ImGui::BeginDisabled(!enabled);
      const bool clicked = textButton(label);
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tip);
      ImGui::SameLine(0, 12 * scale);
      return clicked && enabled;
    };
    std::vector<MetaColumn> next = specs;
    if (button("<", has && i > 0, "Move the column left")) { std::swap(next[static_cast<std::size_t>(i)], next[static_cast<std::size_t>(i - 1)]); apply(std::move(next), "Move a column", ""); }
    else if (button(">", has && i + 1 < static_cast<int>(specs.size()), "Move the column right")) { std::swap(next[static_cast<std::size_t>(i)], next[static_cast<std::size_t>(i + 1)]); apply(std::move(next), "Move a column", ""); }
    else if (button(has && state.pending == state.selected ? "Sure? It holds data" : "Remove", has, "Take the column away (its cells go with it)")) {
      if (holdsData(state.selected) && state.pending != state.selected) { state.pending = state.selected; state.note = "That column holds data: click Remove again to take it away."; }
      else { next.erase(next.begin() + i); state.selected.clear(); state.pending.clear(); apply(std::move(next), "Remove a column", "Column removed."); }
    } else if (button("Duplicate", has, "A second column for the same thing, right after it (two columns may drive one parameter)")) {
      MetaColumn copy = specs[static_cast<std::size_t>(i)];
      copy.id = freeId(next);
      copy.header.clear();
      next.insert(next.begin() + i + 1, copy);
      state.selected = copy.id;
      apply(std::move(next), "Duplicate a column", "Column duplicated.");
    }
    ImGui::NewLine();
    checkbox("a new column goes after the picked one", &state.insertAfter);
  }
  if (!lane) {   // nowhere for its columns to be written yet
    ImGui::TextColored(dim, "No lane plays this machine yet.");
    ImGui::SameLine();
    if (textButton("Add a lane for this machine")) result.addLane = true;
  }
  if (!state.note.empty()) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAccent), "%s", state.note.c_str());
  ImGui::EndChild();
  ImGui::Unindent(14 * scale);
  return result;
}

}  // namespace wax::app
