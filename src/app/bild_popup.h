// The bild node's popup: its patch of building blocks, edited live (every change rebuilds the instrument, so the sound follows the
// wiring). On the left the palette (only building blocks), in the middle the patch in the circuit look (the graph view with
// GraphViewState::circuit), the picked block's parameters floating over it, and on the right the macros: the bild node's knobs m1..m8,
// each driving block parameters over a range. Port of webtracker src/ui/bildpop.js.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "app/graph_view.h"
#include "app/param_panel.h"
#include "edit/document.h"
#include "engine/engine.h"

namespace wax::app {

// The building blocks a patch is made of, by palette group (as BILD_BLOCKS in the web's graph/bild.js).
const std::vector<std::pair<std::string, std::vector<std::string>>>& bildBlocks();
bool isBildBlock(const std::string& type);

struct BildPopupState {
  bool open = false;
  std::string instrument, bild;   // the bild node shown
  bool names = false;             // every block's name above it (else the hovered and picked ones)
  bool placed = false;            // the window has its first place and size
  bool raise = false;             // just opened: it comes to the front once
  GraphViewState view;
  ParamPanelState panel;
  std::string picked;             // the block picked
};

void openBildPopup(BildPopupState& state, const std::string& instrument, const std::string& bild);

// Draws the popup when it is open. Returns true when a parameter was set (the caller runs syncParams); graph edits go through `doc`.
bool drawBildPopup(BildPopupState& state, Document& doc, const Engine& engine);

}  // namespace wax::app
