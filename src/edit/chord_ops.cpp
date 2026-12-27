#include "edit/chord_ops.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>

#include "seq/lane.h"

namespace wax {
namespace {

const char* const kNoteNames[12] = {"C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"};

std::vector<std::string> wordsOf(const std::string& text) {
  std::istringstream in(text);
  std::vector<std::string> words;
  for (std::string word; in >> word;) words.push_back(word);
  return words;
}

std::string joined(const std::vector<std::string>& words) {
  std::string text;
  for (const std::string& word : words) text += (text.empty() ? "" : " ") + word;
  return text;
}

// Whether a note that started above `tick` in this cell of the lane has not been let go of yet.
bool stillHeld(const Lane& lane, const std::vector<RowOwner>& owners, int tick, std::size_t cell) {
  for (int t = tick - 1; t >= 0; t--) {
    if (std::find(lane.offs.begin(), lane.offs.end(), t) != lane.offs.end()) return false;
    const RowOwner& owner = owners[static_cast<std::size_t>(t)];
    if (owner.pattern < 0) continue;
    const std::vector<std::string> cells = wordsOf(lane.patterns[static_cast<std::size_t>(owner.pattern)].rows[static_cast<std::size_t>(owner.row)]);
    if (cell >= cells.size() || cells[cell] == "...") continue;
    return noteOfCellText(cells[cell]) >= 0;   // (a note; else a note off or a cut)
  }
  return false;
}

}  // namespace

std::string noteCellText(int midi) { return std::string(kNoteNames[midi % 12]) + static_cast<char>('0' + std::clamp(midi / 12 - 1, 0, 9)); }

int noteOfCellText(const std::string& text) {
  if (text.size() != 3 || !std::isdigit(static_cast<unsigned char>(text[2]))) return -1;
  for (int pitch = 0; pitch < 12; pitch++)
    if (text.compare(0, 2, kNoteNames[pitch]) == 0) {
      const int note = 12 * (text[2] - '0' + 1) + pitch;
      return note <= 127 ? note : -1;
    }
  return -1;
}

ChordNotes sortedChord(ChordNotes notes) {
  std::sort(notes.begin(), notes.end());
  notes.erase(std::unique(notes.begin(), notes.end()), notes.end());
  return notes;
}

std::vector<ChordNotes> songChords(const Project& project) {
  std::vector<ChordNotes> chords;
  const Json& raw = project.song.raw;
  if (!raw.is_object() || !raw.contains("chords") || !raw["chords"].is_array()) return chords;
  for (const Json& entry : raw["chords"]) {
    if (!entry.is_string()) continue;
    ChordNotes notes;
    for (const std::string& word : wordsOf(entry.get<std::string>())) if (const int note = noteOfCellText(word); note >= 0) notes.push_back(note);
    if (!notes.empty()) chords.push_back(sortedChord(notes));
  }
  return chords;
}

ChordNotes notesInRow(const Lane& lane, const std::vector<Column>& columns, int songLength, int tick) {
  ChordNotes notes;
  const std::vector<RowOwner> owners = rowOwners(lane, songLength);
  if (tick < 0 || tick >= static_cast<int>(owners.size()) || owners[static_cast<std::size_t>(tick)].pattern < 0) return notes;
  const RowOwner& owner = owners[static_cast<std::size_t>(tick)];
  const std::vector<std::string> cells = wordsOf(lane.patterns[static_cast<std::size_t>(owner.pattern)].rows[static_cast<std::size_t>(owner.row)]);
  for (std::size_t c = 0; c < columns.size() && c < cells.size(); c++) {
    if (columns[c].kind != ColumnKind::Note || columns[c].rel) continue;   // (a relative cell holds a distance, not a note)
    if (const int note = noteOfCellText(cells[c]); note >= 0) notes.push_back(note);
  }
  return notes;
}

std::vector<SoundingChord> soundingChords(const Lane& lane, const std::vector<Column>& columns, int from, int to) {
  std::vector<std::size_t> noteCells;
  for (std::size_t c = 0; c < columns.size(); c++)
    if (columns[c].kind == ColumnKind::Note && columns[c].target.empty() && !columns[c].rel) noteCells.push_back(c);
  std::vector<SoundingChord> chords;
  if (noteCells.empty() || to <= from) return chords;

  std::vector<int> held(noteCells.size(), -1);   // the note each column is holding, -1 when none
  std::set<int> lastPitches;
  const auto takeChord = [&](int tick) {
    ChordNotes notes;
    for (const int note : held) if (note >= 0) notes.push_back(note);
    if (notes.empty()) return;
    std::set<int> pitches;
    for (const int note : notes) pitches.insert(note % 12);
    if (pitches == lastPitches) return;
    lastPitches = pitches;
    chords.push_back({tick, sortedChord(notes)});
  };

  const std::vector<RowOwner> owners = rowOwners(lane, to);
  for (int tick = 0; tick < to && tick < static_cast<int>(owners.size()); tick++) {
    bool started = false, letGo = false;
    if (std::find(lane.offs.begin(), lane.offs.end(), tick) != lane.offs.end()) { std::fill(held.begin(), held.end(), -1); letGo = true; }
    if (const RowOwner& owner = owners[static_cast<std::size_t>(tick)]; owner.pattern >= 0) {
      const std::vector<std::string> cells = wordsOf(lane.patterns[static_cast<std::size_t>(owner.pattern)].rows[static_cast<std::size_t>(owner.row)]);
      for (std::size_t c = 0; c < noteCells.size(); c++) {
        if (noteCells[c] >= cells.size()) continue;
        const std::string& cell = cells[noteCells[c]];
        if (const int note = noteOfCellText(cell); note >= 0) { held[c] = note; started = true; }
        else if (cell == "===" || cell == "^^^") { held[c] = -1; letGo = true; }
      }
    }
    if (tick < from) continue;
    if (started || tick == from) takeChord(tick);
    else if (letGo && std::all_of(held.begin(), held.end(), [](int note) { return note < 0; })) lastPitches.clear();
  }
  return chords;
}

bool playsOnePitch(const Lane& lane, const std::vector<Column>& columns) {
  int only = -1;
  for (const Pattern& pattern : lane.patterns)
    for (const std::string& row : pattern.rows) {
      const std::vector<std::string> cells = wordsOf(row);
      for (std::size_t c = 0; c < columns.size() && c < cells.size(); c++) {
        const int note = columns[c].kind == ColumnKind::Note && !columns[c].rel ? noteOfCellText(cells[c]) : -1;
        if (note < 0 || note == only) continue;
        if (only >= 0) return false;
        only = note;
      }
    }
  return only >= 0;
}

void SetSongChords::apply(Project& project) {
  Json& raw = project.song.raw;
  if (!raw.is_object()) raw = Json::object();
  old_ = raw.contains("chords") ? raw["chords"] : Json();
  if (chords_.empty()) { raw.erase("chords"); return; }
  Json list = Json::array();
  for (const ChordNotes& chord : chords_) {
    std::vector<std::string> names;
    for (const int note : chord) names.push_back(noteCellText(note));
    list.push_back(joined(names));
  }
  raw["chords"] = list;
}

void SetSongChords::revert(Project& project) {
  if (old_.is_null()) project.song.raw.erase("chords"); else project.song.raw["chords"] = old_;
}

WidenMachineThen::WidenMachineThen(const Instrument& machine, int columns, std::unique_ptr<Edit> inner)
    : columns_(machine.id, columns),
      voices_(machine.graph.voices < columns ? std::make_unique<SetInstrumentSetup>(machine.id, columns, machine.graph.neverSleeps) : nullptr),
      inner_(std::move(inner)) {}

void WidenMachineThen::apply(Project& project) {
  columns_.apply(project);
  if (voices_) voices_->apply(project);
  inner_->apply(project);
}

void WidenMachineThen::revert(Project& project) {
  inner_->revert(project);
  if (voices_) voices_->revert(project);
  columns_.revert(project);
}

std::unique_ptr<Edit> chordIntoRow(const Project& project, const std::string& laneId, int tick, const ChordNotes& chord, std::string& problem) {
  const Lane* lane = nullptr;
  for (const Lane& l : project.lanes) if (l.id == laneId) lane = &l;
  const Instrument* machine = lane ? project.findInstrument(lane->instrument) : nullptr;
  if (!machine || machine->isMeta || machine->noteColumns < 1) { problem = "This lane plays no notes of its own."; return nullptr; }
  const std::vector<RowOwner> owners = rowOwners(*lane, project.song.length);
  if (tick < 0 || tick >= static_cast<int>(owners.size()) || owners[static_cast<std::size_t>(tick)].pattern < 0) { problem = "No pattern here to paste into."; return nullptr; }
  const RowOwner& owner = owners[static_cast<std::size_t>(tick)];
  const Pattern& pattern = lane->patterns[static_cast<std::size_t>(owner.pattern)];

  // the row's cells begin with a note and a velocity per note column (the note alone on a machine without velocities)
  const std::size_t notes = std::min(chord.size(), kMostChordNotes), perColumn = machine->noVel ? 1 : 2;
  const std::size_t had = static_cast<std::size_t>(machine->noteColumns), columns = std::max(had, notes);
  std::vector<std::string> cells = wordsOf(pattern.rows[static_cast<std::size_t>(owner.row)]);
  while (cells.size() < had * perColumn) cells.push_back(cells.size() % perColumn == 0 ? "..." : "..");
  for (std::size_t c = had; c < columns; c++) {   // the new columns go after the ones there are
    const auto at = cells.begin() + static_cast<std::ptrdiff_t>(c * perColumn);
    if (perColumn == 2) cells.insert(at, {"...", ".."}); else cells.insert(at, "...");
  }
  for (std::size_t c = 0; c < columns; c++) {
    const std::size_t cell = c * perColumn;
    if (c < notes) { cells[cell] = noteCellText(chord[c]); continue; }
    cells[cell] = stillHeld(*lane, owners, tick, cell) ? "===" : "...";
    if (perColumn == 2) cells[cell + 1] = "..";
  }
  std::unique_ptr<Edit> row = std::make_unique<SetRow>(laneId, pattern.id, owner.row, joined(cells));
  if (columns == had) return row;
  return std::make_unique<WidenMachineThen>(*machine, static_cast<int>(columns), std::move(row));
}

}  // namespace wax
