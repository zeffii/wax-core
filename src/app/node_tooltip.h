// The tooltip of a node in the graph, shown after the pointer has rested on its tile for a moment: the node's type, a small picture of
// what it does (a decaying hit for a drum, a response curve for a filter, the taps of a delay...) and the first sentence of its help.
#pragma once

#include <string>

namespace wax::app {

constexpr double kNodeTooltipDelay = 1.5;   // seconds of rest on a tile before the tooltip shows

// Draws the tooltip for a node of this type (call while the tile is hovered and the delay has passed).
void drawNodeTooltip(const std::string& type);

}  // namespace wax::app
