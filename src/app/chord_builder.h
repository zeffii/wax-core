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
#include "app/chord_log.h"
#include "edit/document.h"
#include "engine/engine.h"
#include "live/player.h"

namespace wax::app {

struct ChordSlot {
  int tick = 0;                      // from the start of the strip
  std::string chord;                 // empty: open, waiting for a suggestion
  std::string hint;                  // notes the chord should hold ("D F A")
  std::vector<std::string> turnedDown;   // suggestions turned down here, not offered again
  chords::Origin origin = chords::Origin::Hand;   // who chose its chord (for the chord log)
  bool locked = false;               // its chord (or, for an open slot, its notes) stays as it is: no suggestion, fill or redo changes it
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
  chords::Habits habits;             // the user's own moves, from the chord log
  bool habitsStale = true;           // they need reading again (at the start, and when a song was logged)
  std::map<std::string, chords::Origin> offered;   // moves written to the song that came from a suggestion or a fill, for the chord log
  bool learnSong = false;            // "Learn this song" was pressed: the caller logs its chords as the user's own
  int foundMoves = 0;                // moves that were in the song when it was opened, and are not learned from (set by the caller)
  struct Sound { double at; bool on; int note; };
  std::vector<Sound> queue;          // auditions waiting to sound or stop
  std::string status;
  std::string written;               // the slots as last written to the lane or read from it: unlike now, there is unwritten work
  bool playing = false;              // the strip is being played: a playhead crosses it and the chord sounding lights up
  double playStart = 0, secondsPerTick = 0;
  bool askBeforeClosing = false;     // closed with unwritten work: asks whether to write it first
  bool preview = false;              // preview in situ: the engine plays the strip's chords in the lane (the song is unchanged until written)
  std::string previewSent;           // the strip (as signatureOf) the engine was last sent; "" none
  std::string previewLane;           // the lane the engine is playing a preview in ("" none): put back when the preview ends
};

// Opens the builder on a lane, the strip starting at the bar the cursor is in. A strip opened afresh (another lane or another bar,
// or nothing on it yet) is filled from the chords already written there.
void showChordBuilder(ChordBuilder& builder, const std::string& lane, int cursorTick, int ticksPerBar);

// Draws the window when open. True when the lane was written (the caller syncs the lanes).
bool drawChordBuilder(ChordBuilder& builder, Document& doc, Engine& engine, LiveRing& ring);

}  // namespace wax::app
