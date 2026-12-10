#include "app/graph_toolbar.h"

#include <algorithm>
#include <cmath>

#include "app/config.h"
#include "app/theme.h"

namespace wax::app {

namespace {

constexpr int kSwitches = 7;

enum class Kind { Grid, Snap, Dashed, Straight, Pull, HideCc, Samples };

struct Switch {
  Kind kind;
  const char* name;
  const char* what;
};

const Switch kList[kSwitches] = {
    {Kind::Grid, "Grid", "the dot grid behind the nodes"},
    {Kind::Snap, "Snap", "nodes land on the grid dots when moved (hold Ctrl while dragging to move freely)"},
    {Kind::Dashed, "Dashed wires", "control and parameter wires drawn dashed, audio wires solid"},
    {Kind::Straight, "Straight short wires", "wires between close nodes go straight instead of in an S-curve"},
    {Kind::Pull, "Pull out", "dragging a node far out of its chain takes it out of the wires"},
    {Kind::HideCc, "Hide command parameters", "leaves out, in the parameter view, the parameters a command writes from a pattern"},
    {Kind::Samples, "Sample pictures", "along the bottom of the graph, a small picture of each sample the machine's sampler plays, with a playhead for each voice sounding from it"},
};

constexpr int kDefaultStraight = 60;   // what the switch turns the distance back on to

bool isOn(Kind kind) {
  const Settings& s = settings();
  switch (kind) {
    case Kind::Grid: return s.graphGrid;
    case Kind::Snap: return s.graphSnap;
    case Kind::Dashed: return s.wireDashed;
    case Kind::Straight: return s.wireStraight > 0;
    case Kind::Pull: return s.graphPullOut;
    case Kind::HideCc: return s.pvHideCc;
    case Kind::Samples: return s.sampleStrip;
  }
  return false;
}

void flip(Kind kind) {
  Settings& s = settings();
  switch (kind) {
    case Kind::Grid: s.graphGrid = !s.graphGrid; break;
    case Kind::Snap: s.graphSnap = !s.graphSnap; break;
    case Kind::Dashed: s.wireDashed = !s.wireDashed; break;
    case Kind::Straight: s.wireStraight = s.wireStraight > 0 ? 0 : kDefaultStraight; break;
    case Kind::Pull: s.graphPullOut = !s.graphPullOut; break;
    case Kind::HideCc: s.pvHideCc = !s.pvHideCc; break;
    case Kind::Samples: s.sampleStrip = !s.sampleStrip; break;
  }
  saveSettings();
}

// The icons: thin strokes in a 16 by 16 box, as the web's.
void drawIcon(ImDrawList* dl, Kind kind, ImVec2 lo, float u, ImU32 ink) {   // u: pixels per icon unit
  const auto at = [&](float x, float y) { return ImVec2(lo.x + x * u, lo.y + y * u); };
  const float w = std::max(1.0f, 1.3f * u);
  switch (kind) {
    case Kind::Grid:
      for (float x : {3.0f, 8.0f, 13.0f}) for (float y : {3.0f, 8.0f, 13.0f}) dl->AddCircleFilled(at(x, y), 0.9f * u, ink);
      break;
    case Kind::Snap:   // a horseshoe magnet
      dl->PathArcTo(at(8, 5), 5 * u, 3.14159f, 6.28318f);
      dl->PathStroke(ink, 0, w);
      dl->AddLine(at(3, 5), at(3, 9), ink, w); dl->AddLine(at(13, 5), at(13, 9), ink, w);
      dl->AddRect(at(3, 9), at(6, 12), ink, 0, 0, w); dl->AddRect(at(10, 9), at(13, 12), ink, 0, 0, w);
      break;
    case Kind::Dashed:
      dl->AddLine(at(1.5f, 8), at(4, 8), ink, w); dl->AddLine(at(6.7f, 8), at(9.3f, 8), ink, w); dl->AddLine(at(12, 8), at(14.5f, 8), ink, w);
      break;
    case Kind::Straight:
      dl->AddLine(at(2, 12), at(14, 4), ink, w);
      dl->AddCircle(at(2.5f, 11.5f), 1.3f * u, ink, 0, w); dl->AddCircle(at(13.5f, 4.5f), 1.3f * u, ink, 0, w);
      break;
    case Kind::Pull:
      dl->AddLine(at(2, 8), at(6, 8), ink, w); dl->AddLine(at(10, 8), at(14, 8), ink, w);
      dl->AddRect(at(6, 3), at(10, 7), ink, 0.6f * u, 0, w); dl->AddLine(at(8, 9), at(8, 13), ink, w);
      break;
    case Kind::HideCc:   // two parentheses
      dl->PathArcTo(at(9, 8), 3.2f * u, 1.9f, 4.38f); dl->PathStroke(ink, 0, w);
      dl->PathArcTo(at(10, 8), 3.2f * u, -1.24f, 1.24f); dl->PathStroke(ink, 0, w);
      break;
    case Kind::Samples:   // a small waveform, a playhead through it
      for (const auto& [x, h] : {std::pair{2.0f, 2.0f}, {4.0f, 4.5f}, {6.0f, 3.5f}, {8.0f, 2.5f}, {10.0f, 1.8f}, {12.0f, 1.2f}, {14.0f, 0.8f}}) dl->AddLine(at(x, 8 - h), at(x, 8 + h), ink, std::max(1.0f, 0.9f * u));
      dl->AddLine(at(9, 2), at(9, 14), ink, w);
      break;
  }
}

const std::vector<ToolbarSwitch>& switches() {
  static std::vector<ToolbarSwitch> list;
  if (list.empty())
    for (const Switch& sw : kList) {
      const Kind kind = sw.kind;
      list.push_back({sw.name, sw.what, [kind] { return isOn(kind); }, [kind] { flip(kind); }, [kind](ImDrawList* dl, ImVec2 lo, float u, ImU32 ink) { drawIcon(dl, kind, lo, u, ink); }});
    }
  return list;
}

}  // namespace

ToolbarBox graphToolbarBox(ImVec2 areaMin, ImVec2 areaMax, float scale) { return toolbarBox(areaMin, areaMax, scale, kSwitches); }

void drawGraphToolbar(ImDrawList* dl, ImVec2 areaMin, ImVec2 areaMax, float scale, bool active) {
  drawToolbar(dl, graphToolbarBox(areaMin, areaMax, scale), switches(), scale, active);
}

}  // namespace wax::app
