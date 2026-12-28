// The code lane editor beside the pattern grid (port of webtracker src/live/panel.js): while the caret is in a code lane it shows the
// clip under the caret, each track in its own colour, and while the song plays the steps sounding now are lit. Ctrl+Enter applies
// the code (one undo step) and the caret stays, Tab or Esc goes back to the grid. What was typed is never left out of the song: it is applied as
// well when the box is left, when the song starts and when it is saved (keepTypedCode). A mistake marks its line and the last code that worked keeps playing.
#pragma once

#include <string>
#include <vector>

#include "app/code_timeline.h"
#include "core/node.h"   // Json
#include "edit/document.h"
#include "engine/engine.h"

namespace wax::app {

struct CodePanel {
  std::string lane, clip;          // what it shows
  std::vector<char> buffer;        // the text being edited
  std::string applied;             // the clip's code as it was loaded or last applied
  Json result;                     // what the applied code makes (steps, tracks, error, problems)
  std::string resultFor;           // (the code and the parameters it was compiled with)
  std::vector<TimelineRow> rows;   // the timeline: of the code that plays, or of the draft while the text differs from it
  Json tracks;                     // the tracks those rows are of, for the text's colours
  // The draft: the text while it is being changed, compiled a moment after each change only to be drawn.
  std::string draft;               // the text as last seen
  double draftAt = 0;              // when it changed
  bool draftRead = true;           // it has been compiled
  std::string draftSays;           // what is wrong with it (said when the typing pauses)
  bool wantFocus = false;          // Enter in the grid: the text box takes the keys
  bool tutorial = false;           // the tutorial's button was clicked (the caller opens or closes its window)
  bool leave = false;              // Tab or Esc in the text box: the grid takes the keys again (the caller hands them over)
};

// Whether a lane of the project plays a code machine.
bool isCodeLane(const Project& project, const std::string& laneId);

// Draws the panel in the space it is called in. `playTick`: the tick sounding, or -1 when stopped. True when the clip's code was applied.
bool drawCodePanel(CodePanel& panel, Document& doc, const Engine& engine, const std::string& laneId, int caretTick, int playTick);

// Applies what was typed and not applied yet. True when that changed the clip's code (the caller sends the lanes to the engine).
bool keepTypedCode(CodePanel& panel, Document& doc);

}  // namespace wax::app
