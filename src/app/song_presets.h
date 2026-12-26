// Song presets in the native app's UI (as the web's node panel preset row and Ctrl+P popup): a node's row of its own presets in the
// parameter view, who a new preset can be for, and saving one from the pattern editor. The list itself is edit/presets.h.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "edit/document.h"
#include "engine/engine.h"

namespace wax::app {

// Whether a node's parameter view shows its song preset row: the big generators (sources with 20 or more parameters) by default,
// any other node when switched on (GraphNode::presetRow).
bool presetRowDefault(const std::string& nodeType);
bool presetRowShown(const GraphNode& node);

// Who a new preset can be for: "" (the whole instrument), then each node whose row shows.
std::vector<std::string> presetScopes(const Instrument& instrument);

// Saves the sound as it is now as a new song preset of `instrumentId` (for `node`, or the instrument when empty) and returns its number.
// The caller runs syncLanes (the Cmd column's presets changed). Throws when its range is full.
int saveSongPreset(Document& doc, const Engine& engine, const std::string& instrumentId, const std::string& node, const std::string& name);

struct SongPresetRow {
  std::map<std::string, int> chosen;   // "instrument/node" -> the preset chosen in its row
  char name[40] = {0};
  std::string nameFor;                 // the row the name box was filled for
  bool armed = false;                  // the ✕ was pressed once: the next press removes
  char menuName[40] = {0};             // the menu's name box, emptied each time it opens
  std::string status;                  // what the last action said (for the status line)
};

// The row of a node's song presets: one button per preset (click to recall it), a name box, Save new, Overwrite, Rename and ✕ (twice).
// Returns true when the parameters or the list changed (the caller runs syncParams, syncGraphs and syncLanes).
bool drawSongPresetRow(SongPresetRow& row, Document& doc, const Engine& engine, const Instrument& instrument, const GraphNode& node, float width);

// The same presets as a menu (a right-click on a unit of the rack), drawn inside an open popup: click one to recall it, the menu stays open so
// several can be tried; a name box and Add save the node as it is now; Overwrite and Remove work on the chosen one. Returns true as
// drawSongPresetRow does.
bool drawNodePresetMenu(SongPresetRow& row, Document& doc, const Engine& engine, const Instrument& instrument, const GraphNode& node);

}  // namespace wax::app
