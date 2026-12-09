// The pattern editor's Interpolate popup (Ctrl+I, as the web's curve popup): pick or bend a shape, draw one by hand or shape a bezier,
// lay a wave on it, and see the cells that will change as dots on it. The cells change as the curve does (one undo step in all);
// Enter or a click outside keeps them, Esc puts them back. The curve is kept for the next time.
#pragma once

#include <string>
#include <vector>

#include "edit/cell_editor.h"
#include "edit/document.h"
#include "seq/interp_curve.h"

namespace wax::app {

struct InterpolateWindow {
  bool open = false;
  std::string lane;
  CellEditor::Selection block;
  seq::InterpCurve curve = seq::newCurve();
  bool tried = false;                 // the curve has been written once since opening
  bool applied = false;               // the cells now hold the curve's values (undone before each new try, and on Esc)
  std::vector<double> xs;             // where the cells sit along the curve (0..1)
  bool painting = false;
  double paintX = 0, paintY = 0;
  int grabPoint = -1;                 // bezier: the anchor held, and which part ('a' the anchor, 'l' and 'r' its handles)
  char grabPart = 0;
  bool placed = false;
  int closedFrame = -1;               // the frame it closed in: its Enter or Esc goes no further

  bool hasKeys() const;
                // the window has been put near the pattern
  std::string message;                // for the status line (the caller takes it)
};

// Opens the popup on the editor's selection. Returns the message for the status line.
std::string openInterpolate(InterpolateWindow& window, CellEditor& editor);

// Draws it when open. True when the lane's cells changed (the caller syncs the lanes).
bool drawInterpolateWindow(InterpolateWindow& window, CellEditor& editor, Document& doc);

}  // namespace wax::app
