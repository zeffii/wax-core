// The Chord Palette: the song's own list of chords, in a small window over the pattern grid. A chord is taken from the row under the
// caret, played by pressing its line (on any lane of the song), and written back at the caret. The list is kept with the song
// (edit/chord_ops.h). Not the web's chord pool (Alt+C), which revoices the one chord under the caret.
#pragma once

#include <string>
#include <vector>

#include "edit/cell_editor.h"
#include "edit/document.h"
#include "live/player.h"

namespace wax::app {

struct ChordPalette {
  bool open = false;
  int picked = -1;          // the chord Paste and Remove work on
  std::string lane;         // the lane the chords are heard on; empty: not chosen yet (the caret's)
  std::string message;      // for the status line, taken by the caller
  bool scrollToPicked = false;
  // The chord sounding now, let go when the mouse is (but heard for a moment at least)
  std::vector<int> sounding;
  double soundedAt = 0;
};

// Draws the window when it is open and `here` (the Pattern screen is on show); called every frame all the same, to let go of a chord still
// sounding. `everyLane`: the grid shows all lanes side by side, so a row is the notes of all of them. True when the song's rows changed: the
// caller sends the lanes to the engine.
bool drawChordPalette(ChordPalette& palette, bool here, bool everyLane, Document& doc, CellEditor& editor, Player& player);

}  // namespace wax::app
