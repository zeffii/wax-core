// One parameter on a rack unit: its name, its control (rack_layout.h says which) and its value, and what the mouse does with it. The menu,
// the hint and the units are the ones of the parameter windows, so a parameter behaves the same in both; only the look differs.
//   dial     drag up or down (Shift: fine; Alt: past the song's tick lines without catching), double-click resets
//   toggle   click          waves   click a shape          list   click for the names, or click one of the dots under it
#pragma once

#include <string>

#include "app/rack_layout.h"
#include "edit/document.h"
#include "engine/engine.h"
#include "imgui.h"

namespace wax::app {

struct RackDrag {
  double position = 0;    // where the drag has got to, 0 to 1 (finer than the value, which may be a whole number or caught on a tick line)
  bool changed = false;   // this drag has changed the value: its next change belongs to the same undo step
};

inline constexpr float kRackRow = 57;   // the height of one row of controls, in points

// How wide a cell must be for a section's names (screen pixels).
float rackCellWidth(const RackSection& section, float scale);

// The mouse on a dial that is the last item: whether it moved it, the value it gives, and whether that belongs to the drag's undo step. The
// caller applies it and sets drag.changed while the item is active.
struct DialMove { bool moved = false; double value = 0; bool fold = false; };
DialMove dragDial(RackDrag& drag, const Document& doc, const GraphNode& node, const ParamSpec& spec, double value);

// Draws the control in the cell at `at`, `width` wide (all the cells it spans). True when something changed.
bool drawRackParam(RackDrag& drag, Document& doc, const Engine& engine, const std::string& instrumentId, const GraphNode& node, const RackCell& cell,
                   ImVec2 at, float width, bool off);

}  // namespace wax::app
