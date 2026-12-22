// The picture of the multiband compressor (mbcomp) beside its node in the graph view, drawn in web pixels with the Canvas of
// picture_canvas.h:
//   the bands       the four bands along the frequency axis, a line to drag for each crossover, a click on a band solos it (again: all)
//   one cell a band  its curve (level in against level out, with the shared knee): drag the threshold dot sideways, the end dot up or
//                    down for the ratio, the dot on the gain track for the make-up gain; under it the attack and release drawn as the
//                    dip in gain a hit makes, each end dragged sideways
//   live            while it plays: where the band's level sits on its curve, and how far it is pulled down (the meter beside it)
#pragma once

#include "imgui.h"

#include "app/node_pictures.h"

namespace wax::app {

// The size of the picture of a node type, in web pixels; zero for a type that is not one of these.
PictureSize dynamicsPictureSize(const std::string& nodeType);

// Draws the picture whose top left is `origin`; handles (what is dragged or clicked) are added to `handles`.
void drawDynamicsPicture(ImDrawList* dl, ImFont* font, const GraphNode& node, const NodeType& type, ImVec2 origin, float scale, const PictureTiming& timing, ResponseHandles& handles);

// The parameter changes dragging a "@mb." handle to `at` makes.
std::vector<std::pair<std::string, double>> dragDynamicsHandle(const ResponseHandles::Handle& handle, const GraphNode& node, const NodeType& type, ImVec2 at);

}  // namespace wax::app
