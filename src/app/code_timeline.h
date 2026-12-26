// What a clip of a code lane plays, as a timeline under its code (as webtracker src/live/timelineview.js): bars from left to right, a
// row for each track, a block for each note as long as it is held, each chord in its own colour. The rows are laid out by the web
// app's own code (src/live/timeline.js, in codelane::compileClip's result), so the two apps show the same picture.
#pragma once

#include <string>
#include <vector>

#include "core/node.h"   // Json
#include "imgui.h"

namespace wax::app {

struct TimelineBlock {
  double at = 0, end = 0;     // in ticks from the clip's start
  std::vector<int> notes;
  float vel = 1;
  ImU32 colour = 0;
  std::string chord, say;     // the chord's name as written ("" for none); the block in words, for the tooltip
};
struct TimelineRow {
  std::string label;
  bool muted = false, chords = false;
  int lo = 0, hi = 0;         // the lowest and highest note
  std::vector<TimelineBlock> blocks;
};

std::vector<TimelineRow> readTimeline(const Json& rows);
// The height it needs, its rows within `room` pixels (0: nothing to show).
float timelineHeight(const std::vector<TimelineRow>& rows, float room);
// Draws it over the width there is. `playhead`: in ticks from the clip's start, or below 0 for none.
void drawTimeline(const std::vector<TimelineRow>& rows, int ticks, int barTicks, int beatTicks, float room, double playhead);

}  // namespace wax::app
