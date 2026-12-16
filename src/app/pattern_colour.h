// The colour of a pattern, as the web draws it: one of 16 preset pastels, a custom "#rrggbb", or (automatic) one of six by the
// pattern's index. Stepping goes through the presets and back to automatic.
#pragma once

#include "project/project.h"

namespace wax::app {

// Colours are packed as ImGui packs them (red in the low byte, alpha in the high), so they go straight into ImU32;
// this file needs no ImGui (the video export draws with it too).

// The pattern's colour at an alpha (0-255).
unsigned int patternColour(const Pattern& pattern, int alpha);

// The 16 presets, for a picker: how many there are, and one of them at an alpha.
int patternPresetCount();
unsigned int patternPresetColour(int preset, int alpha);

// A custom colour as the web stores it: "#rrggbb" from red, green, blue in 0-1.
Json customPatternColor(float red, float green, float blue);

// The colour after stepping `delta` (+1 / -1) through automatic, the presets, and back (null: automatic). A custom colour steps as automatic.
Json steppedPatternColor(const Pattern& pattern, int delta);

}  // namespace wax::app
