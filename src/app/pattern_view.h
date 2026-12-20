// A lane laid out along the song, one row per tick, shown as a table that follows the playhead.
#pragma once

#include <string>
#include <vector>

#include "app/note_roll.h"
#include "project/project.h"
#include "seq/lane.h"   // flattenLane

namespace wax::app {

// The editing cursor to draw, and whether the view should scroll to keep it in sight.
// One lane's grid: its cells (rows[tick][column]), the column headings, and the tint of each row (the colour of the pattern that plays there).
struct PatternLane {
  std::string id;
  const std::vector<std::vector<std::string>>* rows = nullptr;
  const std::vector<std::string>* labels = nullptr;
  const std::vector<std::string>* blanks = nullptr;   // each column's empty cell, shown where a pattern's row stops short of it (nullptr: nothing)
  std::vector<unsigned int> tint;   // per tick, an ImU32 colour (0: none); empty: no tint
  // per tick: where patterns start and end, and which rows belong to a pattern other than the one under the cursor; empty: none
  static constexpr unsigned char kStart = 1, kDim = 4, kLocked = 8;   // kLocked: solo-edit keeps the row out of reach: greyed, hatched, no cells to click
  std::vector<unsigned char> marks;
  std::vector<unsigned int> edge;               // on a pattern's first row (kStart): the pattern's colour, for the bar drawn across its top
  // A faint waveform down the lane's rows (wave_trace.h): per tick, kWaveSlices pairs of (lowest, highest) values; nullptr: none
  const std::vector<float>* wave = nullptr;
  // The piano roll behind the rows (note_roll.h); nullptr: none
  const NoteRoll* roll = nullptr;
  bool rollOctaves = true;   // the roll's faint line at every C
};

struct CursorView {
  int lane = 0;                          // which of the lanes shown holds the cursor

  int rowFirst = 0, rowEnd = -1;         // only the rows rowFirst..rowEnd-1 are drawn, numbered from rowFirst (solo-edit on its own); rowEnd -1: all
  bool hideEmpty = false;                // columns with nothing in them anywhere are left out (the cursor's column stays)
  bool show = false;
  int tick = -1, cell = -1;
  int character = 0;                     // the character of the cursor's cell the cursor is on
  bool scrollTo = false;
  int revealFrom = -1, revealTo = -1;   // with scrollTo: bring the rows revealFrom..revealTo-1 (the pattern just entered) into view, all of them if they fit, else from the top
  bool selected = false;                 // a block of cells is selected: ticks tick0..tick1, cells cell0..cell1
  int tick0 = 0, tick1 = 0, cell0 = 0, cell1 = 0;
  bool loop = false;                     // the song has a loop: ticks loopStart..loopEnd-1 (loopOn false: set, but switched off)
  bool loopOn = false;
  int loopStart = 0, loopEnd = 0;
  std::string info;                      // the line under the grid (what the column under the caret is); empty: no line
  float playFrac = 0;                    // how far through the playing row the song is (0..1): the playhead line glides through the row
};

struct PatternViewResult {
  int clickedTick = -1;   // a row number was clicked: play from here
  int cellTick = -1, cell = -1;   // a cell was clicked
  int lane = -1;                  // ...in this one of the lanes shown
  int menuTick = -1, menuCell = -1, menuLane = -1;   // a cell was right-clicked (the context menu)
  int dragTick = -1, dragCell = -1, dragLane = -1;   // the mouse is held and dragged from a cell: the cell under it (a selection runs from the click to here)
  bool pressed = false;           // the mouse went down over the grid (before any release picks a cell: the rows may be moving under it)
  int viewFrom = -1, viewTo = -1; // the ticks on show
  float gridLeft = 0, gridTop = 0, gridRight = 0, gridBottom = 0;   // where the grid is on screen (the song overview sits over its top right)
};

// One lane (the solo view) or several side by side, the lane's name over its columns. `playTick`: the row to highlight (-1: none).
// `follow`: scroll to keep it in view.
PatternViewResult drawPatternView(const std::vector<PatternLane>& lanes, int ticksPerBeat, int beatsPerBar, int playTick, bool follow, const CursorView& cursor = {});

}  // namespace wax::app
