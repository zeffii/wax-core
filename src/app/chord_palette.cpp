#include "app/chord_palette.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

#include "app/chord_fitness.h"
#include "app/theme.h"
#include "app/widgets.h"
#include "edit/chord_ops.h"
#include "imgui.h"

namespace wax::app {
namespace {

constexpr double kShortestSound = 0.6;   // seconds a chord is heard for, however short the click

const Lane* laneNamed(const Project& project, const std::string& id) {
  for (const Lane& lane : project.lanes) if (lane.id == id) return &lane;
  return nullptr;
}

// How many notes at once a lane can be given (0: it plays no notes of its own).
int noteColumnsOf(const Project& project, const Lane& lane) {
  const Instrument* machine = project.findInstrument(lane.instrument);
  return machine && !machine->isMeta && machine->id != "master" ? machine->noteColumns : 0;
}

std::string notesWord(int count) { return std::to_string(count) + (count == 1 ? " note" : " notes"); }

void letGo(ChordPalette& palette, LiveRing& ring) {
  for (const int note : palette.sounding) ring.push({LiveCommand::NoteOff, note, 0});
  palette.sounding.clear();
}

void sound(ChordPalette& palette, const Project& project, const ChordNotes& chord, LiveRing& ring) {
  letGo(palette, ring);
  const Lane* lane = laneNamed(project, palette.lane);
  if (!lane) return;
  LiveCommand command{LiveCommand::NoteOn, 0, 0.8};
  if (lane->instrument.size() < LiveCommand::kMachineName) std::strcpy(command.machine, lane->instrument.c_str());
  for (const int note : chord) { command.note = note; ring.push(command); }
  palette.sounding = chord;
  palette.soundedAt = ImGui::GetTime();
}

// The notes under the caret: its lane's row, or with every lane on show the row across them all (drums on one key left out).
ChordNotes chordUnderCaret(const Project& project, const CellEditor& editor, const Engine& engine, bool everyLane) {
  ChordNotes notes;
  for (const Lane& lane : project.lanes) {
    const bool own = lane.id == editor.lane();
    if (!own && !everyLane) continue;
    const std::vector<Column> columns = engine.laneColumns(lane.id);
    const ChordNotes row = notesInRow(lane, columns, project.song.length, editor.tick());
    if (row.empty() || (!own && playsOnePitch(lane, columns))) continue;
    notes.insert(notes.end(), row.begin(), row.end());
  }
  notes = sortedChord(notes);
  if (notes.size() > kMostChordNotes) notes.resize(kMostChordNotes);
  return notes;
}

// A flat button of the footer, on `colour` when one is given; greyed and dead when `enabled` is false.
bool flatButton(const char* label, bool enabled, ImU32 colour = 0) {
  const float scale = ImGui::GetStyle().FontScaleDpi, padX = 9 * scale, height = 22 * scale;
  const ImVec2 at = ImGui::GetCursorScreenPos(), text = ImGui::CalcTextSize(label), size(text.x + 2 * padX, height);
  const bool pressed = ImGui::InvisibleButton(label, size) && enabled;
  const bool lit = enabled && ImGui::IsItemHovered();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const bool coloured = colour != 0 && enabled;
  const ImU32 fill = coloured ? withAlpha(colour, lit ? 255 : 205) : textAlpha(lit ? 34 : enabled ? 20 : 10);
  dl->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), fill, 3 * scale);
  dl->AddText(ImVec2(at.x + padX, at.y + (height - text.y) / 2), coloured ? IM_COL32_WHITE : enabled ? kText : textAlpha(80), label);
  return pressed;
}

// Where the notes sit in pitch: a line at every C from `low` to `high` (note numbers), a dot per note and a thin line through them.
void pitchMarks(ImDrawList* dl, const ChordNotes& chord, float left, float width, float top, float height, int low, int high, bool on) {
  const float scale = ImGui::GetStyle().FontScaleDpi, middle = std::floor(top + height / 2);
  const auto x = [&](int note) { return left + width * static_cast<float>(note - low) / static_cast<float>(high - low); };
  for (int c = low; c <= high; c += 12) dl->AddRectFilled(ImVec2(std::floor(x(c)), top + 4 * scale), ImVec2(std::floor(x(c)) + 1, top + height - 4 * scale), textAlpha(38));
  dl->AddRectFilled(ImVec2(x(chord.front()), middle), ImVec2(x(chord.back()), middle + 1), textAlpha(90));
  for (const int note : chord) dl->AddCircleFilled(ImVec2(x(note), middle + 0.5f), 2.4f * scale, on ? kAccent : kText);
}

// "Play in [lane]": the lane the chords are heard on.
void lanePicker(ChordPalette& palette, const Project& project) {
  const float scale = ImGui::GetStyle().FontScaleDpi;
  ImGui::AlignTextToFramePadding();
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDimText), "Play in");
  ImGui::SameLine(0, 8 * scale);
  float names = 0;
  for (const Lane& lane : project.lanes) if (noteColumnsOf(project, lane) > 0) names = std::max(names, ImGui::CalcTextSize(lane.id.c_str()).x);
  const float counts = ImGui::CalcTextSize("8 notes").x, rowWidth = names + 24 * scale + counts;
  ImGui::SetNextItemWidth(ImGui::CalcTextSize(palette.lane.c_str()).x + ImGui::GetFrameHeight() + 14 * scale);
  if (!ImGui::BeginCombo("##playin", palette.lane.c_str())) return;
  for (const Lane& lane : project.lanes) {
    const int columns = noteColumnsOf(project, lane);
    if (columns < 1) continue;
    if (menuRow(lane.id.c_str(), notesWord(columns).c_str(), rowWidth)) { palette.lane = lane.id; ImGui::CloseCurrentPopup(); }
  }
  ImGui::EndCombo();
}

// Writes the chord on the caret's row; where no pattern plays a new one is made first, as typing a note does.
bool paste(ChordPalette& palette, Document& doc, CellEditor& editor, const ChordNotes& chord) {
  const Lane* lane = laneNamed(doc.project(), editor.lane());
  if (!lane || noteColumnsOf(doc.project(), *lane) < 1) { palette.message = "This lane plays no notes of its own."; return false; }
  bool created = false;
  if (!editor.patternHere()) {
    created = editor.createPatternHere();
    if (!created) { palette.message = "No pattern here, and one cannot start here."; return false; }
  }
  std::unique_ptr<Edit> edit = chordIntoRow(doc.project(), editor.lane(), editor.tick(), chord, palette.message);
  if (!edit) return created;
  const std::string machineId = lane->instrument;
  const auto cellsOfNotes = [&] { const Instrument* m = doc.project().findInstrument(machineId); return m->noteColumns * (m->noVel ? 1 : 2); };
  const int before = cellsOfNotes(), cell = editor.cell();
  doc.apply(std::move(edit), created);
  if (const int added = cellsOfNotes() - before; added > 0) {
    if (cell >= before) editor.moveTo(editor.tick(), cell + added);   // the caret stays on the column it was on
    palette.message = machineId + " has " + std::to_string(doc.project().findInstrument(machineId)->noteColumns) + " note columns now.";
  }
  return true;
}

}  // namespace

bool drawChordPalette(ChordPalette& palette, bool here, bool everyLane, Document& doc, CellEditor& editor, Player& player) {
  LiveRing& ring = player.ring();
  if (!palette.sounding.empty() && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::GetTime() - palette.soundedAt >= kShortestSound) letGo(palette, ring);
  if (!palette.open || !here) return false;

  const Project& project = doc.project();
  const float scale = ImGui::GetStyle().FontScaleDpi;
  if (const Lane* lane = laneNamed(project, palette.lane); !lane || noteColumnsOf(project, *lane) < 1) {   // not chosen yet, or gone: the caret's, else the first that plays notes
    palette.lane.clear();
    if (const Lane* own = laneNamed(project, editor.lane()); own && noteColumnsOf(project, *own) > 0) palette.lane = own->id;
    for (const Lane& l : project.lanes) if (palette.lane.empty() && noteColumnsOf(project, l) > 0) palette.lane = l.id;
  }
  std::vector<ChordNotes> chords = songChords(project);
  if (palette.picked >= static_cast<int>(chords.size())) palette.picked = static_cast<int>(chords.size()) - 1;   // (an undo took some away)

  // the columns of the list: the notes, where they sit in pitch, the name
  std::size_t most = 5;
  int low = 36, high = 84;   // four octaves at least, whole ones
  for (const ChordNotes& chord : chords) {
    most = std::max(most, chord.size());
    low = std::min(low, chord.front() / 12 * 12);
    high = std::max(high, (chord.back() + 11) / 12 * 12);
  }
  const float noteWidth = ImGui::CalcTextSize("C#4 ").x + 4 * scale, notesWidth = noteWidth * static_cast<float>(most), marksWidth = 142 * scale;
  const float pad = 10 * scale, rowHeight = 24 * scale, nameWidth = ImGui::CalcTextSize("C#maj13").x + 8 * scale;
  const float width = pad + notesWidth + marksWidth + 12 * scale + nameWidth + pad + ImGui::GetStyle().ScrollbarSize;

  ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - width - 60 * scale, 150 * scale), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize(ImVec2(width, 350 * scale), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSizeConstraints(ImVec2(width, 190 * scale), ImVec2(width, 4000 * scale));   // (taller for a longer list; its width is its content's)
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  const bool shown = ImGui::Begin("Chord Palette###chordpalette", &palette.open, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::PopStyleVar();
  bool changed = false;
  if (shown) {
    const float left = ImGui::GetWindowPos().x, inner = ImGui::GetWindowWidth();
    ImGui::SetCursorPos(ImVec2(pad, ImGui::GetCursorPosY() + 6 * scale));
    lanePicker(palette, project);
    ImGui::SameLine(inner - pad - ImGui::GetFrameHeight());
    helpMark("The chords of this song. Copy row takes the notes under the caret, lowest first (with all lanes side by side, the notes of every lane on that row; "
             "a drum that only ever plays one note is left out).\n\nPress a chord to hear it in the lane named here. Paste, or a double-click, writes it at the caret; "
             "a machine with too few note columns gets more.");
    ImGui::SetCursorPosX(0);

    const float footer = 36 * scale;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const float listTop = ImGui::GetCursorScreenPos().y;
    ImGui::BeginChild("chords", ImVec2(0, -footer), false, ImGuiWindowFlags_NoNav);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    int pasteOne = -1;
    for (int i = 0; i < static_cast<int>(chords.size()); i++) {
      const ChordNotes& chord = chords[static_cast<std::size_t>(i)];
      const ImVec2 at = ImGui::GetCursorScreenPos();
      ImGui::PushID(i);
      ImGui::InvisibleButton("chord", ImVec2(std::max(1.0f, ImGui::GetContentRegionAvail().x), rowHeight));
      if (ImGui::IsItemActivated()) {   // the whole line plays it, as the mouse goes down
        palette.picked = i;
        sound(palette, project, chord, ring);
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) pasteOne = i;
      }
      const bool on = palette.picked == i;
      if (on || ImGui::IsItemHovered()) dl->AddRectFilled(at, ImVec2(ImGui::GetItemRectMax().x, at.y + rowHeight), on ? accentAlpha(46) : textAlpha(12));
      if (on && palette.scrollToPicked) { ImGui::SetScrollHereY(); palette.scrollToPicked = false; }
      const float textY = at.y + (rowHeight - ImGui::GetTextLineHeight()) / 2;
      for (std::size_t n = 0; n < chord.size(); n++) dl->AddText(ImVec2(at.x + pad + noteWidth * static_cast<float>(n), textY), kText, noteCellText(chord[n]).c_str());
      pitchMarks(dl, chord, at.x + pad + notesWidth, marksWidth, at.y, rowHeight, low, high, on);
      if (const auto name = chords::nameOfNotes(chord)) dl->AddText(ImVec2(at.x + pad + notesWidth + marksWidth + 12 * scale, textY), kAccent, name->c_str());
      ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImDrawList* window = ImGui::GetWindowDrawList();
    const float listEnd = ImGui::GetCursorScreenPos().y;
    window->AddRectFilled(ImVec2(left, listTop - 1), ImVec2(left + inner, listTop), textAlpha(38));
    window->AddRectFilled(ImVec2(left, listEnd), ImVec2(left + inner, listEnd + 1), textAlpha(38));

    const ChordNotes row = chordUnderCaret(project, editor, player.engine(), everyLane);
    const bool any = palette.picked >= 0;
    ImGui::SetCursorPos(ImVec2(pad, ImGui::GetWindowHeight() - footer + 7 * scale));
    if (flatButton("Copy row", !row.empty())) {
      const auto had = std::find(chords.begin(), chords.end(), row);
      palette.picked = static_cast<int>(had - chords.begin());   // one already in the list is only picked
      palette.scrollToPicked = true;
      if (had == chords.end()) {
        chords.push_back(row);
        doc.apply(std::make_unique<SetSongChords>(chords, "Copy a chord to the palette"));
      }
    }
    ImGui::SameLine(0, 6 * scale);
    if (flatButton("Paste", any)) pasteOne = palette.picked;
    ImGui::SameLine(inner - pad - ImGui::CalcTextSize("Remove").x - 18 * scale);
    if (flatButton("Remove", any, removeColour())) {
      chords.erase(chords.begin() + palette.picked);
      palette.picked = std::min(palette.picked, static_cast<int>(chords.size()) - 1);
      doc.apply(std::make_unique<SetSongChords>(chords, "Remove a chord from the palette"));
      pasteOne = -1;
    }
    if (pasteOne >= 0) changed = paste(palette, doc, editor, chords[static_cast<std::size_t>(pasteOne)]);
  }
  ImGui::End();
  return changed;
}

}  // namespace wax::app
