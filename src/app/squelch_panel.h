// The squelch node's own panel: a drawn front with its knobs, a waveform switch, lamps and, where there is room, a keyboard. It is shown in
// the node's unit of the rack, or in a window of its own over any screen (the unit is folded then); the small button by the name moves it
// from one to the other. Drawn in the author's own units (squelch_panel_lines.inc) and in its own colours, whatever the theme. The knobs
// behave as every dial of the rack does (rack_params.h): drag, Shift for fine, double-click to reset, right-click for the menu.
#pragma once

#include <map>
#include <set>
#include <string>

#include "app/rack_params.h"
#include "edit/document.h"
#include "engine/engine.h"
#include "imgui.h"
#include "live/player.h"

namespace wax::app {

struct SquelchPanelState {
  std::set<std::string> inWindow;        // the nodes shown in a window ("instrument/node"), while the program runs
  RackDrag dial;                         // the knob being dragged
  std::map<std::string, int> octave;     // the octave the drawn keyboard starts at, per node
  int playing = -1;                      // the note a key of the drawing holds down, or -1
  std::string playingOn;                 // and the machine it plays
  bool runStop = false;                  // its RUN / STOP was pressed: the caller starts or stops the song, and clears this
};

// How the panel fits a height (screen pixels): its size against its drawing, and whether the keyboard is on it. A height near what the panel
// needs without the keyboard shows it without; the keyboard comes when there is room for it at a size that can be read and played.
struct SquelchPanelFit { float size = 1; bool keys = false; };
SquelchPanelFit fitSquelchPanel(float height, float scale);
float squelchPanelWidth(float size);

// Draws the panel at `at` in the current window. True when something changed (the caller syncs, as for the rack's other dials).
bool drawSquelchPanel(SquelchPanelState& state, Document& doc, const Engine& engine, LiveRing& ring, bool songPlays, const std::string& instrumentId, const GraphNode& node,
                      ImVec2 at, SquelchPanelFit fit);

// The windows of the nodes that are out of the rack; called every frame, on every screen (`shown` false: hidden for now). True as above.
bool drawSquelchWindows(SquelchPanelState& state, Document& doc, Engine& engine, LiveRing& ring, bool songPlays, bool shown);

}  // namespace wax::app
