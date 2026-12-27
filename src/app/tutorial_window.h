// The Strudel tutorial in a window beside the code: the web app's own text (webtracker src/live/tutorial.md, embedded with the code lanes'
// modules) laid out here. An example is copied with a click, and its "::steps" lines are drawn as the bar they describe.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace wax::app {

// A paragraph, heading, list item... of the text.
struct TutorialBlock {
  enum class Kind { Title, Heading, Text, Item, Code, Steps, Table } kind = Kind::Text;
  std::string text;                                  // Item: without its mark
  std::string mark;                                  // Item: "1." or a dot
  std::vector<std::vector<std::string>> rows;        // Table: the cells, the header first
  std::vector<std::pair<double, double>> steps;      // Steps: from and to, 0 to 1 of the bar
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
