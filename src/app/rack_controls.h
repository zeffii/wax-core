// The controls of a rack unit, drawn: flat, with a small hint of the real thing (a dial's cap stands a hair above its plate, a list sits in a
// dark well). Only drawing, in screen pixels and the theme's colours; what the mouse does is in rack_params.h.
#pragma once

#include <string>

#include "imgui.h"

namespace wax::app {

// The surfaces of a unit, mixed from the theme (so every theme works, light ones too).
struct RackColours {
  ImU32 face, header;      // the unit's plate and its header bar
  ImU32 well;              // sunk: behind pictures, lists and switches
  ImU32 edge, highlight;   // the dark line under a raised thing, and the light one on its top edge
  ImU32 cap, track;        // a dial's cap, and the part of its ring that is not filled
};
RackColours rackColours();

// What a control's colours depend on.
struct RackLook {
  float scale = 1;
  bool off = false;       // the unit is bypassed: grey
  bool column = false;    // the parameter is a pattern column: amber
};
ImU32 rackInk(const RackLook& look);   // the colour of the lit part

// Wave shapes are this wide each, in points.
inline constexpr float kWaveCell = 17;

// `unit` is the value along the dial, 0 to 1; a bipolar dial fills from its middle.
void drawRackDial(ImDrawList* dl, ImVec2 centre, float unit, bool bipolar, const RackLook& look);
void drawRackToggle(ImDrawList* dl, ImVec2 centre, bool on, const RackLook& look);
// One small wave shape by its name ("saw", "half sine", ...).
void drawWaveShape(ImDrawList* dl, ImVec2 centre, const std::string& name, ImU32 ink, float scale);
// A list's box with the chosen name in it and an arrow at its right.
void drawRackList(ImDrawList* dl, ImVec2 min, ImVec2 max, const std::string& name, const RackLook& look);

// A unit's plate, its header `headerHeight` high at the top (0: none, a folded unit). A helper's (isHelperNode) is tinted.
void drawRackPlate(ImDrawList* dl, ImVec2 min, ImVec2 max, float headerHeight, float scale, bool helper = false);
// Laid over a unit no signal reaches: what is under it fades into the plate.
void drawRackVeil(ImDrawList* dl, ImVec2 min, ImVec2 max, float scale);
// The light in a unit's header: lit when the unit is on.
void drawRackLight(ImDrawList* dl, ImVec2 centre, bool on, float scale);
// Text that reads upwards, its start at `bottom` and its middle on bottom.x. Returns how far up it went.
float drawTextUpwards(ImDrawList* dl, ImVec2 bottom, const std::string& text, ImU32 ink);

}  // namespace wax::app
