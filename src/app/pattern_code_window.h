// "As code" (the pattern editor's right-click menu): the pattern under the caret in the code lanes' language, to copy and paste into a clip.
// It shows the column (or the selected columns), or the whole pattern. As the web's src/live/patterncode.js; the translation is the web's
// own (src/live/frompattern.js, through codelane::patternCode).
#pragma once

#include <string>
#include <vector>

#include "core/node.h"   // Json
#include "edit/cell_editor.h"
#include "edit/document.h"
#include "engine/engine.h"

namespace wax::app {

struct PatternCodeWindow {
  bool open = false;
  std::string lane, pattern;   // what it shows
  std::vector<int> columns;    // the columns asked for
  bool all = false;            // the whole pattern instead
  bool fresh = false;          // to be written again
  Json made;                   // { code, remarks }
  double copiedAt = -10;
};

// Opens it on the pattern under the caret, columns from..to of its lane.
void showPatternCode(PatternCodeWindow& window, const CellEditor& editor, int from, int to);
void drawPatternCodeWindow(PatternCodeWindow& window, const Document& doc, const Engine& engine);

}  // namespace wax::app
