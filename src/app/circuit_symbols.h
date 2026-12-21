// The circuit look of a bild patch: each building block drawn as a circuit-diagram symbol rather than a tile (an AC source for an
// oscillator, an amplifier triangle for a gain stage, a summing junction for a mix, a potentiometer for a control...). The wires stay the
// graph's curves. Port of webtracker src/graph/circuit.js.
#pragma once

#include <string>

#include "imgui.h"

namespace wax::app {

constexpr float kCircuitW = 56;   // a block's cell, in web pixels: this wide...
float circuitHeight(int rows);    // ...and this tall, for the ports it has on its busier side

// Strokes the block's symbol inside its cell (screen pixels); `scale` is screen pixels per web pixel.
void drawCircuitSymbol(ImDrawList* dl, const std::string& type, ImVec2 min, ImVec2 max, ImU32 colour, float thickness, float scale);

}  // namespace wax::app
