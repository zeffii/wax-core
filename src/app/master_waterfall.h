// The Master instrument's backdrop: the output's spectrum as it plays, drawn as a 3D plot at an angle (frequency up to the right at 30
// degrees, time back up to the left, the newest line in front), fading, like a mountain range of the last second or so. Faint, behind the graph, as the other instruments' pattern rows are.
#pragma once

#include <string>

#include "imgui.h"

#include "live/output_tap.h"

namespace wax::app {

void drawMasterWaterfall(ImDrawList* dl, ImVec2 min, ImVec2 max, OutputTap& tap, double sampleRate, bool playing);

// The same picture, small and without labels, of one instrument's own output (beside its pattern rows on the Instrument screen).
void drawInstrumentWaterfall(ImDrawList* dl, ImVec2 min, ImVec2 max, const std::string& instrument, OutputTap& tap, double sampleRate, bool playing);

}  // namespace wax::app
