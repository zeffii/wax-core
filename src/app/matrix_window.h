// The modulation matrix of an orrery as a small table: one row for each of its sixteen routes, with a tick to switch it, the source, a second
// source that scales it, the parameter it goes to and the amount. The routes are the node's data.matrix, the amounts its parameters
// mod1 to mod16 (nodes/orrery_matrix.h).
#pragma once

#include <string>

#include "app/param_panel.h"
#include "edit/document.h"
#include "engine/engine.h"

namespace wax::app {

struct MatrixWindow {
  bool open = false;
  std::string instrument, node;
  ParamPanelState bars;   // the state of the amount sliders (a drag is one undo)
};

// Whether the node type has a matrix to edit.
bool hasMatrix(const std::string& nodeType);

void showMatrix(MatrixWindow& window, const std::string& instrument, const std::string& node);

// Draws the window when open. True when a route or an amount changed (the caller then runs syncData and syncParams).
bool drawMatrixWindow(MatrixWindow& window, Document& doc, const Engine& engine);

}  // namespace wax::app
