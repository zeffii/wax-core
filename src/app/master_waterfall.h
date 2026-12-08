// The Master instrument's backdrop: the output's spectrum as it plays, each new line in front and the older ones stepping back and up to
// the right, fading, like a mountain range of the last second or so. Faint, behind the graph, as the other instruments' pattern rows are.
#pragma once

#include "imgui.h"

#include "live/output_tap.h"

namespace wax::app {

void drawMasterWaterfall(ImDrawList* dl, ImVec2 min, ImVec2 max, OutputTap& tap, double sampleRate, bool playing);

}  // namespace wax::app
