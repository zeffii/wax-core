// How a node's parameters are laid out on its rack unit (the node strip): which control each one gets (dial, toggle, a row of wave shapes, a
// list) and where it sits. Only the arrangement, no drawing: rack_controls.h draws, rack_params.h makes the controls work.
#pragma once

#include <set>
#include <string>
#include <vector>

#include "core/node.h"
#include "project/project.h"

namespace wax::app {

enum class RackControl {
  Dial,     // a range
  Toggle,   // two states
  Waves,    // a few wave shapes, one icon each
  List,     // named choices, picked from a drop-down
};

RackControl rackControlOf(const std::string& nodeType, const ParamSpec& spec);

// A range with its middle at zero ("bias", "tilt"): its dial fills from the middle.
bool isBipolar(const ParamSpec& spec);

// One control's place in its section: `span` cells wide, from `column` (a half column when a row is centred), on `row`.
struct RackCell {
  const ParamSpec* spec = nullptr;
  std::string label;   // its name on the unit (the hint shows the full one)
  RackControl control = RackControl::Dial;
  int row = 0, span = 1;
  float column = 0;
};

struct RackSection {
  std::string title;    // "" for none
  int columns = 1;
  std::vector<RackCell> cells;
};

// The sections of a node type's unit when `rows` rows of controls fit: a big node's parameters in named groups (the table in rack_layout.cpp),
// any other node's in one group without a title. Within a group the parameters keep their order, left to right and then down, in as few
// columns as fit. Every parameter is somewhere, except "bypass": that is the light in the unit's header.
std::vector<RackSection> layoutRack(const NodeType& type, int rows);

// The nodes of a graph in the order the sound goes through them (a node comes after everything wired into it); nodes that do not depend on
// each other, and those in a loop, stay in the graph's own order.
std::vector<const GraphNode*> signalOrder(const Graph& graph);

// The nodes that work on a signal and get none: nothing is wired into them, or only nodes that get none themselves. A pitch or modulation input
// does not count (a synth plays without), and nor does the code node, which can make its own sound.
std::set<std::string> nodesWithoutSignal(const Graph& graph);

// Whether a node stands beside the signal's path: it deals in notes, in the sound or notes of other instruments, or in the world outside
// (chord, arp, listen, bus-in...), not in the sound passing through.
bool isHelperNode(const std::string& nodeType);

}  // namespace wax::app
