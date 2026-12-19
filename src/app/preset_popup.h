// The pattern editor's preset popup (Ctrl+P in a Cmd cell, as the web's src/ui/presetpop.js): the song presets of the lane's instrument,
// grouped by who they are for (the instrument, then each node). Up and Down choose, typing filters by name, Enter writes 00 and the preset's
// number into the cell, Esc closes. The last lines save the current sound as a new preset, for the instrument or for a node whose preset
// row shows; what was typed becomes its name.
#pragma once

#include <string>

#include "edit/cell_editor.h"
#include "edit/document.h"
#include "engine/engine.h"

namespace wax::app {

struct PresetPopup {
  bool open = false;
  std::string lane, instrument;
  std::string typed;
  int at = 0;                // the line chosen
  int closedFrame = -1;      // the frame it closed in: its Enter or Esc goes no further
  std::string message;       // for the status line (the caller takes it)

  bool hasKeys() const;
};

// Opens it on the editor's cursor. Returns the message for the status line ("" when it opened).
std::string openPresetPopup(PresetPopup& popup, const CellEditor& editor, const Document& doc, const Engine& engine);

// Draws it when open. True when the song changed (a cell written, or a preset saved: the caller syncs the lanes).
bool drawPresetPopup(PresetPopup& popup, CellEditor& editor, Document& doc, const Engine& engine);

}  // namespace wax::app
