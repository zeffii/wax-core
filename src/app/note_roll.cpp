#include "app/note_roll.h"

#include <algorithm>

namespace wax::app {

int midiOfCell(const std::string& cell) {
  static const char* const kNames[12] = {"C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"};
  if (cell.size() != 3 || cell[2] < '0' || cell[2] > '9') return -1;
  for (int pc = 0; pc < 12; pc++) if (cell.compare(0, 2, kNames[pc]) == 0) return (cell[2] - '0' + 1) * 12 + pc;
  return -1;
}

const NoteRoll& NoteRolls::of(const std::string& laneId, int rowsVersion, const Rows& rows, const std::vector<Column>& columns) {
  Entry& entry = lanes_[laneId];
  if (entry.version == rowsVersion && entry.columns == columns.size() && entry.roll.notes.size() == rows.size() * NoteRoll::kVoices * 2) return entry.roll;
  entry.version = rowsVersion;
  entry.columns = columns.size();
  NoteRoll& roll = entry.roll;
  roll.notes.assign(rows.size() * NoteRoll::kVoices * 2, -1.0f);
  // the note columns written as note names (a meta machine's relative two-digit notes are left out)
  std::vector<std::size_t> noteColumns;
  for (std::size_t c = 0; c < columns.size(); c++) if (columns[c].kind == ColumnKind::Note && !columns[c].rel) noteColumns.push_back(c);
  int low = 127, high = -1;
  for (std::size_t v = 0; v < noteColumns.size() && v < static_cast<std::size_t>(NoteRoll::kVoices); v++) {
    int held = -1;   // a note sounds until the next note, a note off or cut, or a row with no pattern under it
    for (std::size_t t = 0; t < rows.size(); t++) {
      const std::vector<std::string>& row = rows[t];
      const std::string* cell = noteColumns[v] < row.size() ? &row[noteColumns[v]] : nullptr;
      const int note = cell ? midiOfCell(*cell) : -1;
      bool starts = false;
      if (note >= 0) { held = note; starts = true; low = std::min(low, note); high = std::max(high, note); }
      else if (row.empty() || (cell && (*cell == "===" || *cell == "^^^"))) held = -1;
      const std::size_t at = (t * NoteRoll::kVoices + v) * 2;
      roll.notes[at] = static_cast<float>(held);
      roll.notes[at + 1] = starts ? 1.0f : 0.0f;
    }
  }
  roll.low = high >= 0 ? std::max(0, low - 2) : 0;
  roll.high = high >= 0 ? std::min(127, high + 2) : 0;
  return roll;
}

}  // namespace wax::app
