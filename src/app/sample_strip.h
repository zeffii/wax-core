// The Instrument screen's strip of sample pictures: along the bottom of the graph, a small picture of each sample a sampler of
// the machine plays (in slot order), and on each the playheads of the voices sounding from it, each voice its own colour, the
// marker's height the voice's envelope (as the IT channel's window draws them).
#pragma once

#include <string>

#include "engine/engine.h"
#include "imgui.h"
#include "project/project.h"

namespace wax::app {

// Draws into [min, max] (the graph area): the strip sits on its bottom edge. `node`: the sampler to show when it is one (the
// node picked in the graph), else the machine's first sampler. Nothing when the machine has no sampler with samples.
void drawSampleStrip(ImDrawList* dl, ImVec2 min, ImVec2 max, const Project& project, const std::string& instrument, const std::string& node, Engine& engine);

}  // namespace wax::app
