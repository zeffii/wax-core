// The Strudel tutorial in a window beside the code: the web app's own text (webtracker src/live/tutorial.md, embedded with the code lanes'
// modules) laid out here. Everything in it is shown as time first: an example (```4: four bars of it) has its
// timeline above it, a "::show 4 | CODE | WORDS::" line has it beside the code and the words. Either is copied with a click.
#pragma once

#include <string>
#include <vector>

#include "app/code_timeline.h"

namespace wax::app {

// A paragraph, heading, list item... of the text.
struct TutorialBlock {
  enum class Kind { Title, Heading, SubHeading, Text, Item, Example, Show, Table } kind = Kind::Text;
  std::string text;                                  // Item: without its mark
  std::string mark;                                  // Item: "1." or a dot
  std::vector<std::vector<std::string>> rows;        // Table: the cells, the header first
  // Example (its code is `text`) and Show:
  std::string code, words;                           // Show: the code as shown, and the words under it (`text` is what is copied)
  std::vector<TimelineRow> picture;
  int ticks = 0, barTicks = 0, beatTicks = 0;
};
std::vector<TutorialBlock> readTutorial(const std::string& markdown);

struct TutorialWindow {
  bool open = false;
  std::vector<TutorialBlock> blocks;   // read when it is first opened
  int copied = -1;                     // the example copied last, and when
  double copiedAt = 0;
};
void drawTutorialWindow(TutorialWindow& window);

}  // namespace wax::app
