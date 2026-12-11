// The Instrument screen's strip of sample pictures: along the bottom of the graph, a small picture of each sample the machine's
// sample-playing nodes play (in slot order), and on each the playheads of the voices sounding from it, each voice its own colour, the
// marker's height the voice's envelope (as the IT channel's window draws them).
#pragma once

#include <string>

#include "engine/engine.h"
#include "imgui.h"
#include "project/project.h"

namespace wax::app {

// Draws into [min, max] (the graph area): the strip sits on its bottom edge, a row of pictures for every node that plays samples of
// its own (samplers, IT and XM channels; nodes with the same list share one). Nothing when no node has samples.
void drawSampleStrip(ImDrawList* dl, ImVec2 min, ImVec2 max, const Project& project, const std::string& instrument, Engine& engine);

}  // namespace wax::app
