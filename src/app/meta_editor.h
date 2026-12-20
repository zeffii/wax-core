// The Selections editor of a meta machine, on the Instrument screen where another machine's graph would be. Port of webtracker
// src/ui/metaeditor.js. On the left the other instruments of the song, each with the things it offers to play (its notes, velocities,
// triggers and shown parameters): clicking one adds a column for it. On the right the columns in the order they stand, each with a
// header of its own if you like, its kind and width, and for a relative note its root.
#pragma once

#include <set>
#include <string>

#include "edit/document.h"
#include "engine/engine.h"

namespace wax::app {

struct MetaEditorState {
  std::string meta;                // the machine shown (a different one starts the lists afresh)
  std::string selected;            // the column picked (its id)
  std::string pending;             // a column that holds data, clicked once to be removed: a second click removes it
  bool insertAfter = false;        // a new column goes after the picked one, not at the end
  std::set<std::string> open;      // the instruments whose list is unfolded
  std::string note;                // the last word, under the columns
};

struct MetaEditorResult {
  bool changed = false;            // the columns changed: the lanes follow
  std::string bound;               // a machine played from here for the first time (its empty lanes can go)
  bool addLane = false;            // "Add a lane for this machine" was clicked
};

// Draws the editor filling the current window.
MetaEditorResult drawMetaEditor(MetaEditorState& state, Document& doc, const Engine& engine, const std::string& metaId, float scale);

}  // namespace wax::app
