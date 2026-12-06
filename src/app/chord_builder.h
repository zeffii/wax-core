// The chord progression builder (native only): a strip of bars where chords are dropped at rough places in time. Some are set by
// the user (a start chord, or any chord they want at a given moment, or just the notes it should hold); for the open ones it offers
// chords that fit what is around them, ranked by a learned taste (app/chord_fitness.h). Keeping a suggestion or turning it down
// teaches the taste, which is saved in the user's settings. The finished progression is voiced and written into a lane: one pattern
// per chord, cut where the chords start, reused when a chord comes back the same.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "app/chord_fitness.h"
#include "edit/document.h"
#include "engine/engine.h"
#include "live/player.h"

namespace wax::app {

struct ChordSlot {
  int tick = 0;                      // from the start of the strip
  std::string chord;                 // empty: open, waiting for a suggestion
  std::string hint;                  // notes the chord should hold ("D F A")
  std::vector<std::string> turnedDown;   // suggestions turned down here, not offered again
  bool locked = false;               // its chord (or, for an open slot, its notes) stays as it is: no suggestion, fill or redo changes it
};

// A lane's progression as it was last left, so closing the builder (often by mistake) loses nothing.
struct ChordStrip {
  int start = 0, bars = 8;
  std::vector<ChordSlot> slots;
  std::string written;   // the slots as they were when last written to the lane or read from it ("" never): unlike now, there is unwritten work
};

struct ChordBuilder {
  bool open = false;
  std::string lane;
  int start = 0;                     // the song tick the strip starts at
  int bars = 8;
  std::vector<ChordSlot> slots;      // kept in time order
  int selected = -1;
  int dragging = -1;
  std::vector<chords::Suggestion> shown;
  bool stale = true;                 // the suggestions need working out again
  bool readPending = false;          // the strip is to be filled from the notes already in the lane (done on the next draw)
  char chordBox[32] = {}, hintBox[64] = {};
  bool tasteLoaded = false;
  chords::Taste taste;
  struct Sound { double at; bool on; int note; };
  std::vector<Sound> queue;          // auditions waiting to sound or stop
  std::string status;
  std::string written;               // as ChordStrip::written, for the strip being edited
  std::map<std::string, ChordStrip> kept;   // each lane's strip as last left (lane id -> strip)
  bool playing = false;              // the strip is being played: a playhead crosses it and the chord sounding lights up
  double playStart = 0, secondsPerTick = 0;
  bool askBeforeClosing = false;     // closed with unwritten work: asks whether to write it first
};

// Opens the builder on a lane, the strip starting at the bar the cursor is in. A strip opened afresh (another lane or another bar,
// or nothing on it yet) is filled from the chords already written there.
void showChordBuilder(ChordBuilder& builder, const std::string& lane, int cursorTick, int ticksPerBar);

// Draws the window when open. True when the lane was written (the caller syncs the lanes).
bool drawChordBuilder(ChordBuilder& builder, Document& doc, const Engine& engine, LiveRing& ring);

}  // namespace wax::app
