// The IT channel's window: the samples the channel plays (its slots) and, for the chosen slot, the waveform of the bank sample with the stretch
// it plays, its loop and its sustain loop, edited with the mouse like the web's panel (src/graph/itchanview.js, the sample side). Kept in the
// node's data (data.smp[slot].proxy: see itchan_model.h); a drag is one undo step. While notes sound, each voice has a playhead in its own
// colour on the waveform, and the height of its marker is the volume the voice has (its envelope and fadeout) at that moment.
//
//   drag a dark edge        use a stretch of the sample          drag a loop marker     move that end of the loop
//   drag the loop's band    slide the loop                       drag across the wave   make a loop (Shift: the sustain loop)
#pragma once

#include <string>
#include <vector>

#include "edit/document.h"
#include "engine/engine.h"
#include "project/sample_edit.h"

namespace wax::app {

struct ItChanWindow {
  bool open = false;
  std::string instrument, node;
  int slot = 0;
  bool zoom = false;               // show only the stretch the slot plays
  // what the mouse is dragging on the waveform
  int dragKind = 0;                // 0 nothing, 1 an edge of the stretch, 2 an end of a loop, 3 a loop slid, 4 a loop being made
  std::string dragWhich;           // "loop" or "sus"
  bool dragStart = false;          // the start end (else the end) of the stretch or loop
  double grab = 0, madeFrom = 0;
  bool dragStepped = false;
  // the bank sample of the slot decoded, and its waveform for the size drawn
  std::string cachedId;
  int cachedRevision = -1;
  EditableSample bank;
  bool haveBank = false;
  std::vector<float> peaks;
  std::string peaksKey;
  // the instrument side
  int insIndex = 0;                // the instrument shown (0 is Ins 01)
  int envKind = 0;                 // the envelope drawn: 0 volume, 1 panning, 2 pitch
  int markMode = 0;                // what a click on the envelope does: 0 a point, 1 the loop marks, 2 the sustain marks
  int pending = -1;                // the first point of a pair of marks, waiting for the second
  int heldPoint = -1;              // the point being dragged
  int heldSpan = 0;                // the ticks on show while it is dragged
  bool envStepped = false;
};

void showItChan(ItChanWindow& window, const std::string& instrument, const std::string& node);

// Draws the window when open. True when the node's data changed (the caller then runs syncData).
bool drawItChanWindow(ItChanWindow& window, Document& doc, Engine& engine);

}  // namespace wax::app
