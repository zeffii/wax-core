#include "app/shortcut_sheet.h"

#include <array>
#include <cctype>
#include <map>
#include <string>

#include "imgui.h"

#include "app/theme.h"

namespace wax::app {

namespace {

std::string lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

// The words of the find box, in lower case.
std::vector<std::string> wordsOf(const char* text) {
  std::vector<std::string> words;
  std::string word;
  for (const char* c = text; ; c++) {
    if (*c == 0 || std::isspace(static_cast<unsigned char>(*c))) { if (!word.empty()) words.push_back(lower(word)); word.clear(); if (*c == 0) break; }
    else word += *c;
  }
  return words;
}

}  // namespace

void drawShortcutSheet(const char* id, const std::vector<Shortcut>& entries, float width, float height) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  static std::map<std::string, std::array<char, 96>> finds;   // the find box of each sheet, kept while the program runs
  std::array<char, 96>& find = finds[id];
  ImGui::BeginChild(id, ImVec2(width, height), false, ImGuiWindowFlags_NoNav);
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kText), "Shortcuts");
  // the find box: a shortcut stays when its keys and its text together hold every word typed (whole or part words), as in the web app
  ImGui::SetNextItemWidth(-1);
  ImGui::InputTextWithHint("##find", "find a shortcut", find.data(), find.size());
  if (ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) { find[0] = 0; ImGui::SetWindowFocus(nullptr); }
  const std::vector<std::string> words = wordsOf(find.data());
  ImGui::Dummy(ImVec2(1, 3 * scale));
  int shown = 0;
  for (const Shortcut& s : entries) {
    if (!words.empty()) {
      const std::string text = lower(std::string(s.keys) + " " + s.what);
      bool keep = true;
      for (const std::string& w : words) if (text.find(w) == std::string::npos) { keep = false; break; }
      if (!keep) continue;
    }
    shown++;
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarm), "%s", s.keys);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(kDimText));
    ImGui::PushTextWrapPos(0);
    ImGui::Indent(10 * scale);
    ImGui::TextUnformatted(s.what);
    ImGui::Unindent(10 * scale);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(1, 3 * scale));
  }
  if (!words.empty() && shown == 0) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "No shortcut has all of those words.");
  ImGui::EndChild();
}

const std::vector<Shortcut>& patternShortcuts() {
  static const std::vector<Shortcut> list = {
      {"Enter", "switch editing on or off; the grid takes the keys while it is on"},
      {"Enter on a code lane", "edit the clip under the cursor in the code panel (a clip is put there first when there is none); Ctrl+Enter applies the code and stays in it, Ctrl and +, - or 0 size its text, Ctrl+/ comments lines out and back in, Tab or Esc comes back"},
      {"Click", "click a cell to put the cursor there; click a row number to play from it"},
      {"Up / Down", "move a row"},
      {"Left / Right", "move a cell; past the last column it goes on into the next lane (All lanes view)"},
      {"PgUp / PgDn", "sixteen rows up or down"},
      {"Home / End", "the first or last row (Shift: select to it)"},
      {"Tab, Shift+Tab", "the next or previous lane (in solo-edit: see below)"},
      {"Ctrl+Shift+Left, Ctrl+Shift+Right", "the previous or next lane"},
      {"Shift+arrows", "select cells; Esc drops the selection"},
      {"Ctrl+Delete, Ctrl+Insert", "the selection (or cell) goes and the rows below move up; the rows from it down move down (within one pattern)"},
      {"Ctrl+Alt+Up, Ctrl+Alt+Down", "rotate the selected rows by one; with nothing selected, add or remove a Note + Vol column (also on the Instrument screen)"},
      {"Left, Right", "one character of the cell (a note's # or - and octave, a hex digit): type over it; on into the next cell at the ends"},
      {"Ctrl+Left, Ctrl+Right", "the first character of the next or previous column"},
      {"Ctrl+Up, Ctrl+Down", "two rows up or down (Shift: select)"},
      {"Ctrl+I", "interpolate the selection along a curve (Enter keeps it, Esc puts it back)"},
      {"Ctrl+P", "in a Cmd cell: the song presets (10xx instrument, 20xx a node); Enter writes one, the last lines save a new one"},
      {"Shift+Q, Shift+A", "transpose the notes under the cursor or in the selection a semitone (Ctrl+Shift: an octave)"},
      {"Alt+Up, Alt+Down", "the tempo a bpm up or down (Shift: ten), on every screen"},
      {"Ctrl+Comma, Ctrl+Period", "move the hex values under the cursor or in the selection by one (Shift: a digit)"},
      {"Ctrl+Alt+C", "the Chord Palette: the song's own list of chords, copied from rows, heard on any lane, pasted where the cursor is"},
      {"Ctrl+Alt+P", "the chord progression builder: sketch chords in time, keep the suggestions you like (native only)"},
      {"Alt+Enter", "solo-edit the pattern under the cursor (it alone can be changed); again leaves it"},
      {"Esc", "drops the selection; with none, leaves solo-edit if on; then back to the sequence (Song screen)"},
      {"Tab / Esc", "in solo-edit: Tab switches between the pattern alone and the whole song with the rest locked; Esc (with no selection) leaves it"},
      {"Ctrl+G", "this placement gets its own copy of the pattern under the cursor: edit it without changing the other places it is used"},
      {"Shift+1 (!)", "a note off in every note column of the cursor's row, then down a row"},
      {"Ctrl+C, X, V, A", "copy, cut, paste; select the whole lane. Ctrl+Z undoes, Ctrl+Y or Ctrl+Shift+Z redoes"},
      {"Ctrl+B, Ctrl+E, Ctrl+L", "start the loop at this row, end it with this row; Ctrl+L switches it off and on"},
      {"Z-M, Q-P", "play notes (and type them while editing)"},
      {"[ ]", "octave down / up"},
      {"Space", "on a parameter column: write the parameter's live value into the cell and move down"},
      {"Ctrl+Space", "the live values of every parameter column of the row"},
      {"1", "note off"},
      {"\\", "note preview on or off"},
      {"`", "note cut"},
      {"0-9, A-F", "overwrite the character under the cursor (an empty cell fills with zeros)"},
      {"Delete, Backspace, .", "clear the cell, or the selected cells; the cursor stays"},
      {"Ctrl+Shift+Delete", "take the pattern under the cursor out of the arrangement (it stays in the list)"},
      {"Alt+T", "tint the patterns by colour, or not"},
      {"Ctrl + / Ctrl - / Ctrl+0", "the grid's text bigger, smaller, normal"},
      {"F5, F6, F7, F8", "play from the start (or the loop); play from the cursor; play just this row once; stop"},
      {"F9", "follow the song: the grid scrolls with the playing row"},
      {"F1, F2, F3", "Song, Pattern and Instrument screens"},
      {"Ctrl+O, S, Shift+S", "open, save, save as"},
  };
  return list;
}

const std::vector<Shortcut>& instrumentShortcuts() {
  static const std::vector<Shortcut> list = {
      {"Click a node", "select it; Shift+click adds it to the group"},
      {"Double-click a node", "open its parameters"},
      {"Tab, Alt+arrows", "move between nodes (Shift+Tab goes back)"},
      {"Delete, Ctrl+X", "remove the node(s) or the chosen wire"},
      {"Alt+R", "remove the node and join the wires round it: what fed it feeds what it fed"},
      {"Ctrl+D", "duplicate the selected node(s)"},
      {"Alt+V", "keep the node's pictures beside it (again: only while picked)"},
      {"Drag a node", "move it (a lassoed group moves together); Ctrl while dragging ignores the snap"},
      {"Shift+drag a node", "take it out of its chain (its neighbours are joined) and move it"},
      {"Esc while dragging", "move only the node: its wires stay as they are"},
      {"Drag empty space", "lasso nodes"},
      {"Middle button drag", "pan the whole graph"},
      {"Drag dot", "from an output dot (right) to an input dot (left) to wire them"},
      {"Tab over a wire", "pick among wires lying on top of each other"},
      {"Right-click a wire", "insert a node into it"},
      {"Right-click, double-click", "empty space: insert a node"},
      {"Right-click a node", "replace it with another type from the same menu"},
      {"Insert", "the machine menu: add a node (at the mouse, or in the middle of the view)"},
      {"Ctrl+Z, Ctrl+Y", "undo and redo"},
      {"Piano keys", "play the instrument; [ ] change the octave"},
  };
  return list;
}

const std::vector<Shortcut>& songShortcuts() {
  static const std::vector<Shortcut> list = {
      {"Enter", "switch editing on; with it on, Enter opens the pattern under the cursor in the Pattern screen (a new one when none is there)"},
      {"Esc", "switch editing off"},
      {"Click", "click a cell to put the cursor there; click a tick number to play from that row"},
      {"Up / Down", "move a row (Ctrl+wheel sets how many ticks a row is)"},
      {"Left / Right, Tab", "move to the previous or next lane"},
      {"PgUp / PgDn", "sixteen rows up or down"},
      {"Home / End", "the first or last row"},
      {"Space", "place the outlined pattern from the list here and move on to where it ends"},
      {"0-9, A-F", "two hex digits: place the lane's pattern with that number here"},
      {"V", "the pattern minimaps in the cells on or off"},
      {"Ctrl+Shift+Left / Right", "move the lane (and its machine) one place left or right"},
      {"I", "insert a new empty pattern here, over any that plays (Enter makes one only on empty ground)"},
      {"N", "clone: this placement gets its own copy of the pattern; where none is, a new 16-row pattern"},
      {"S", "slice the pattern in two at the cursor"},
      {".", "remove the pattern under the caret (it stays in the list); nothing else moves"},
      {"Alt+, Alt+.", "move the pattern a row earlier or later (Shift+< >: sixteen rows)"},
      {"+ -", "make this placement sixteen ticks longer or shorter"},
      {"Shift+ + -", "the pattern itself sixteen rows longer or shorter, with all its placements"},
      {"Shift+arrows", "select a block of lanes and rows (PgUp, PgDn, Home, End too); any other key drops it"},
      {"G", "glue the selected block into one new pattern per lane (asks about lanes that play nothing there)"},
      {"Delete", "remove the pattern here (it stays in the list); on empty ground pull the patterns below up; with a block selected, remove the patterns starting in it"},
      {"Ctrl+C / Ctrl+X", "copy / cut the selected block (without one, the pattern under the cursor)"},
      {"Ctrl+V", "paste at the cursor (or where the selection is); a pattern goes back into its own lane as the same pattern, into another lane with the same columns as a copy"},
      {"Ctrl+D", "copy the block to the rows right below it; again for another copy"},
      {"Ctrl+B, Ctrl+E, Ctrl+L", "start the loop at this row, end it where this row starts; Ctrl+L switches it off and on"},
      {"Ctrl+Enter", "open the pattern under the cursor on its own (solo-edit): nothing else can be edited or pasted into"},
      {"L / Shift+L", "the loop on or off / a loop round the pattern under the cursor (again to remove it)"},
      {"Alt+S", "solo the lane under the cursor (the others let go); again to bring everyone back"},
      {"Alt+M", "silence the lane under the cursor whatever its marks say; again to bring it back"},
      {"W", "set a waypoint: remember the arrangement as it is"},
      {"Shift+W", "go back to the waypoint (one undo step)"},
      {"Insert, Shift+Insert", "push the patterns from here down sixteen ticks, or one tick"},
      {"Shift+Delete", "pull the patterns from here up one tick"},
      {"M, O, Ctrl+1", "put a mute marker here (the lane is silent from the first until the next), or a note-off marker; again takes it away"},
      {"K, Shift+K", "step the pattern's colour forward or back"},
      {"Ctrl+Up / Down", "step through the pattern list"},
      {"H", "(while editing) show or hide the pattern names in the cells (the number stays; the status bar has the name)"},
      {"Ctrl+Z, Ctrl+Y", "undo, redo"},
      {"F5, F6, F7, F8", "play from the start (or the loop); play from the cursor; play just this row once; stop"},
      {"F9", "follow the song: the sequence scrolls with the playing row"},
      {"F1, F2, F3", "Song, Pattern and Instrument screens"},
      {"Ctrl+O, S, Shift+S", "open, save, save as"},
      // the lane curves (automation): as the web sheet's Curves group; every line says "curve" so the find box gathers them
      {"Right-click a lane", "curve: add one for a parameter (it spans the pattern under the pointer, pinned to its edges), show another of the lane's curves, switch it on or off, change its destination (the line stays as drawn), delete it"},
      {"Drag an anchor", "curve: move it; it snaps to rows and to pattern edges (and pins there, a diamond); Alt drags freely"},
      {"Double-click the line", "curve: a new anchor there"},
      {"Click the line", "curve: select that segment; then C curve, L straight, G gap, Esc lets go"},
      {"Click the segment box", "curve: the little box beside a hovered or selected segment cycles it: curve, straight, gap"},
      {"Right-click an anchor", "curve: pin or unpin it, delete it, the kind of the segment after it, extend or skip"},
      {"Click an anchor, then", "curve anchor keys below (they come before the other keys until Esc)"},
      {"E", "curve anchor: on the last anchor, extend over the next pattern"},
      {"Shift+E", "curve anchor: on the last anchor, skip a pattern (a gap) and start a new section over the next"},
      {"C, L, G", "curve anchor: the segment after it is a curve, a straight line or a gap"},
      {"B", "curve anchor: break the segment after it (a gap), or join it again"},
      {"[ and ]", "curve anchor: the previous or next anchor"},
      {"Left / Right", "curve anchor: its value down or up (Shift: bigger steps); a run of nudges is one undo"},
      {"Delete", "curve anchor: remove it"},
      {"Esc", "curve: let go of the selected anchor or segment"},
  };
  return list;
}

const std::vector<Shortcut>& sampleShortcuts() {
  static const std::vector<Shortcut> list = {
      {"Tab, Shift+Tab", "the list, the settings, the waveform (the lit bar has the keys)"},
      {"List: Up, Down", "another sample; PgUp/PgDn, Home/End jump; Enter: its settings"},
      {"List: Delete", "remove the sample (when no instrument plays it)"},
      {"Ctrl+R", "record what you hear into a new sample; again: stop"},
      {"Settings: Up, Down", "another field"},
      {"Settings: Left, Right", "change it (Shift, Ctrl: bigger steps); on a loop: on/off"},
      {"Settings: Enter", "type a value (Esc lets it be); Space flips a loop"},
      {"Wave: Left, Right", "the playhead a frame (Ctrl: a pixel); Home, End"},
      {"Wave: Shift+arrows", "grow the selection with the playhead; Ctrl+A all"},
      {"Wave: L, Shift+L", "loop, sustain loop on the selection"},
      {"Wave: Delete, Esc", "cut the selection; Esc drops it"},
      {"Shift+C X S R N", "crop, cut, silence, reverse, normalise"},
      {"Shift+I O D B", "fade in, fade out, remove DC, bake crossfade"},
      {"Ctrl+C X V", "copy, cut, paste at the playhead (Shift: over it)"},
      {"Shift+Z A W", "zoom to the selection, out, whole"},
      {"Shift+E", "auto-slice"},
      {"Shift+M, Shift+U", "a slice marker at the selection, remove the nearest"},
      {"Shift+< >, - +", "pick a slice marker, move it"},
      {"Space", "play from the playhead (Alt: from the slice left of the mouse)"},
      {"Piano keys", "play the sample; [ ] change the octave"},
      {"Ctrl+Z, Ctrl+Y", "undo and redo"},
  };
  return list;
}

}  // namespace wax::app
