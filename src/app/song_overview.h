// The song overview: the whole arrangement scaled into a narrow box, a column per lane holding patterns, each placement a bar in its
// pattern's colour; the loop, the part on show, the cursor and the play position marked. Drawn at the right of the sequence editor
// (Song overview) and as a small overlay in the pattern editor.
#pragma once

#include <string>

#include <imgui.h>

#include "project/project.h"

namespace wax::app {

struct OverviewMarks {
  std::string selectedLane;       // drawn brighter
  int cursorTick = -1;            // the accent line
  int playTick = -1;              // the white line
  int viewFrom = -1, viewTo = -1; // the part on show, a light box (-1: none)
};

// How wide the overview of `project` is (its lanes with patterns).
float songOverviewWidth(const Project& project, float scale);

// Draws it into the box from..to (screen corners); songOverviewTickAt gives the tick at a height in that box.
void drawSongOverview(ImDrawList* draw, ImVec2 from, ImVec2 to, const Project& project, const OverviewMarks& marks, float scale);
int songOverviewTickAt(ImVec2 from, ImVec2 to, const Project& project, float y, float scale);

}  // namespace wax::app
