// The look of the window: colour themes (generated from the web app's themes.css, plus the native "slate"), thin lines, flat.
// The colours are plain variables the views read; setTheme() changes them all at once and restyles ImGui.
#pragma once

#include "imgui.h"

namespace wax::app {

// Sets ImGui's sizes for the display scale (once) and the colours of the current theme.
void applyTheme(float dpiScale);

int themeCount();
const char* themeName(int index);
int themeIndex();
// Chooses a theme by position or by name (an unknown name leaves the theme as it is); restyles ImGui.
void setTheme(int index);
bool setThemeByName(const char* name);
// True when the current theme has a light background.
bool themeIsLight();

// A skin is a theme that goes further than colours: square corners, bevelled edges, its own typeface (fonts.h), and dark "screens" set into
// light panels, with an ink of their own. "khaki" and "cobalt" are the two there are (theme.cpp, kSkins). On a plain theme everything below does nothing,
// so a view can call it without asking which it is.
bool themeIsSkin();

// While one of these lives, the colours below and ImGui's text and field colours are the skin's screen ones: make one just before drawing
// what stands on kSheet (a grid, a wave, a value in its box). A PushStyleColor made while it lives must be popped before it goes.
class ScreenInk {
 public:
  ScreenInk();
  ~ScreenInk();
  ScreenInk(const ScreenInk&) = delete;
  ScreenInk& operator=(const ScreenInk&) = delete;

 private:
  bool changed_ = false;
};

// The skin's bevels, one line wide, just inside the box: a raised one is a button or a panel, a sunken one holds a screen or a value.
void raisedEdge(ImDrawList* dl, ImVec2 min, ImVec2 max);
void sunkenEdge(ImDrawList* dl, ImVec2 min, ImVec2 max);
// A corner's radius: as given on the plain themes, square on a skin.
float cornerRadius(float radius);
// A fixed colour made for a dark ground (the pale blue of a loop, say), for writing with: as it is, or much darker on a skin's panels.
ImU32 writingInk(ImU32 colour);
// The caret on a note: a yellowish green, the same in every theme (a darker one on the light themes), so it stands apart from the accent
// colours, slate's teal too.
inline ImU32 noteCaretColour() { return themeIsLight() ? IM_COL32(20, 125, 20, 255) : IM_COL32(125, 240, 50, 255); }

// The colours of the theme, for the views.
inline ImU32 kBg, kText, kPanel, kField, kLine, kSoft, kDimText, kAccent, kWarm, kHiFg;
inline ImU32 kSubBeatRow, kBeatRow, kBarRow, kCursorCell;
inline ImU32 kSheet;   // the grids' own ground (the sequence under the lane names, the pattern rows): 10% lighter than the window on a light theme, 10% darker on a dark one
// the web's fixed state colours (the same in every theme): --rec red (a pattern column's hex), --info blue (a command), and the
// light blue of the song-tick lines on time sliders
inline const ImU32 kRec = IM_COL32(216, 50, 63, 255), kInfo = IM_COL32(74, 127, 208, 255), kTickLine = IM_COL32(159, 208, 255, 255);

// The colour of a button that takes something away: red, or blue on a theme whose own ground is red ("red october"), where red would not stand out.
inline ImU32 removeColour() {
  const int r = kBg & 0xFF, g = (kBg >> 8) & 0xFF, b = (kBg >> 16) & 0xFF;
  return r > 2 * (g > b ? g : b) ? kInfo : kRec;
}

inline ImU32 withAlpha(ImU32 c, int alpha) { return (c & 0x00FFFFFFu) | (static_cast<ImU32>(alpha < 0 ? 0 : alpha > 255 ? 255 : alpha) << 24); }
inline ImU32 textAlpha(int a) { return withAlpha(kText, a); }
inline ImU32 dimAlpha(int a) { return withAlpha(kDimText, a); }
inline ImU32 accentAlpha(int a) { return withAlpha(kAccent, a); }
inline ImU32 lineAlpha(int a) { return withAlpha(kLine, a); }

}  // namespace wax::app
