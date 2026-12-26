// The node strip: a rack over the bottom of the graph (as the device view of a DAW): one unit beside the next for every node of the instrument
// that has something to set, draw or edit, in the order the sound goes through them. A unit has a header (its light, name and fold arrow),
// its pictures (response, echoes, room, ...) in dark wells, its parameters as dials, toggles and lists (rack_layout.h, rack_params.h), one
// editable Bezier canvas for each of its drawings, and the buttons of its editor windows. The floating parameter windows keep their bars.
// A thin grip on the strip's top edge sets its height (a taller strip fits more rows of controls); pulled all the way down it hides (the
// grip stays; pull it up to bring the strip back). Clicking a node's name picks the node. The light switches an effect off (its bypass);
// the arrow folds a unit to a narrow spine, and a click on the spine opens it again. The wheel moves along the rack.
// A unit that works on a signal but gets none is greyed; the helpers (chord, listen, bus-in...) have a tinted plate.
// A right-click on a unit (off its dials and drawings, which have menus of their own) opens the node's presets.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>

#include "imgui.h"

#include "app/envelope_editor.h"
#include "app/node_response.h"
#include "app/param_panel.h"
#include "app/rack_params.h"
#include "app/squelch_panel.h"
#include "core/probe.h"
#include "edit/document.h"
#include "engine/engine.h"

namespace wax::app {

struct NodeStripState {
  RackDrag dial;                                 // the dial being dragged
  SquelchPanelState squelch;                     // the squelch nodes' own panels, in the rack or in windows
  std::set<std::string> folded;                  // the units folded to a spine ("instrument/node"), while the program runs
  std::map<std::string, EnvelopeView> views;     // one per drawing ("node/drawing"): the chosen anchor, snap and so on
  ResponseHandles response;                      // what the mouse can take hold of in the pictures drawn this frame
  int responseDrag = -1;                         // the handle being dragged (its index in `response.list`), or -1
  bool responseFresh = false;                    // the drag has not changed anything yet (its first change starts the undo step)
  float dragHeight = 0;                          // the height the grip is being pulled to (web pixels)
};

struct NodeStripResult {
  bool paramsChanged = false;   // a parameter was set: the caller runs syncParams
  bool dataChanged = false;     // a drawing was changed: the caller runs syncData
};

// How tall the strip is over a graph area `areaHeight` high (web pixels times the scale, i.e. screen pixels): 0 when the instrument has no node UIs,
// the grip alone when the strip is pulled down. The graph keeps its own overlays (the node bank) above this line.
float nodeStripHeight(const Document& doc, const std::string& instrumentId, float areaHeight);

// Whether a node of this type has pictures or an editor of its own (the graph leaves them to the strip while it is shown).
bool hasStripUi(const std::string& nodeType);

// Draws the strip over the bottom of the graph area `areaMin`..`areaMax`. `panel` is where the editor buttons leave their requests and which
// node is picked; `probeOf` gives the live pictures their audio.
NodeStripResult drawNodeStrip(NodeStripState& state, ParamPanelState& panel, Document& doc, const Engine& engine, LiveRing& ring, bool songPlays, const std::string& instrumentId, ImVec2 areaMin, ImVec2 areaMax,
                              const std::function<std::shared_ptr<SpectrumProbe>(const std::string& instrument, const std::string& node)>& probeOf);

}  // namespace wax::app
