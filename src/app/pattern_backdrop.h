// The Instrument screen's backdrop: the pattern rows the machine is playing, drawn faintly behind its graph. Read only.
#pragma once

#include "imgui.h"
#include "project/project.h"

#include <string>

namespace wax::app {

// Every lane that plays `instrument`, side by side: the row at `tick` in the middle (a little brighter), the rows before and
// after it fading out above and below. `playing` false draws it dimmer still. Draws into `dl` between `min` and `max`.
void drawPatternBackdrop(ImDrawList* dl, ImVec2 min, ImVec2 max, const Project& project, const std::string& instrument, int tick, bool playing);

}  // namespace wax::app
