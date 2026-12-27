// Small pictures for the rack units of plain effects that have no picture of their own: what the settings do, at a glance. They follow the
// graph's values and take the size they are given.
//   saturator    its curve, input across and output up         compressor   the level in across and the level out up
//   delay        the echoes over time                          hall         the tail falling away after the pre-delay
//   chorus       the delay of each of its voices moving over two seconds
//   padsynth, spreadosc   three pictures: the harmonics as smeared as they are, with the slope of the tilt over them; how wide it sits between
//                         left and right; how the pitch of each side wanders (motion)
#pragma once

#include <string>

#include "imgui.h"

#include "core/node.h"
#include "project/project.h"

namespace wax::app {

// How wide the picture of this node type is, in points (0: it has none).
float rackPictureWidth(const std::string& nodeType);

void drawRackPicture(ImDrawList* dl, const GraphNode& node, const NodeType& type, ImVec2 min, ImVec2 max, float scale);

}  // namespace wax::app
