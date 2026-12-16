// The piano roll drawn faintly behind a lane's rows in the pattern editor: for every tick, which notes sound in each note column, and whether
// a note starts on that row. Pitch runs left to right across the lane, from the lane's lowest note to its highest.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "seq/columns.h"

namespace wax::app {

struct NoteRoll {
  static constexpr int kVoices = 8;   // note columns shown (a machine has at most eight)
  // per tick, kVoices pairs: the MIDI note sounding in that column (-1: none), and 1 when the note starts on this row
  std::vector<float> notes;
  int low = 0, high = 0;              // the pitches shown, the lane's lowest and highest notes with a little room; high <= low: no notes
};

// "C-4" as a MIDI note (60); -1 for anything else.
int midiOfCell(const std::string& cell);

// Each lane's roll, made again only when its rows change.
class NoteRolls {
public:
  using Rows = std::vector<std::vector<std::string>>;
  const NoteRoll& of(const std::string& laneId, int rowsVersion, const Rows& rows, const std::vector<Column>& columns);

private:
  struct Entry {
    int version = -1;
    std::size_t columns = 0;
    NoteRoll roll;
  };
  std::map<std::string, Entry> lanes_;
};

}  // namespace wax::app
