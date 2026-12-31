// The settings screen's values, kept between runs in the user's preferences folder (config.json). The views read them from settings();
// the Config screen changes them. Each is the web app's setting of the same name where there is one.
#pragma once

#include <string>
#include <vector>

#include "imgui.h"

namespace wax::app {

struct Settings {
  // wire colours by kind of signal (the web's wireAudio, wireControl, wireStereo, wireParam) and whether control wires are dashed
  ImU32 wireAudio = IM_COL32(0x5e, 0x94, 0xc9, 255);
  ImU32 wireControl = IM_COL32(0xe0, 0x94, 0x29, 255);
  ImU32 wireStereo = IM_COL32(0xb1, 0x77, 0xc5, 255);
  ImU32 wireParam = IM_COL32(0xf4, 0x85, 0x7b, 255);
  bool wireDashed = true;
  bool follow = true;   // the grids scroll with the playing row
  int windowWidth = 1280, windowHeight = 800;   // the window's size when it was last closed or resized (not while it is maximised)
  bool windowMaximised = false;
  int windowX = -100000, windowY = -100000;   // where its top left corner was (-100000: not known); a screen no longer there is not used
  static constexpr float kStripHeight = 252.0f;   // the node strip's usual height: three rows of controls
  float stripHeight = kStripHeight;   // the node strip at the bottom of the graph (web pixels; its grip changes it, pulled under 20 it hides)
  bool stripShown = true;
  float mixerHeight = 178.0f;   // the mixer's height in web pixels (the grip on its top edge changes it; pulled under 20 it hides)
  bool insertCut = false;   // Insert silence cuts a pattern that runs across the cursor row (off: it stays whole)
  bool noteRoll = true;        // the Pattern screen draws a piano roll faintly behind each lane's rows
  bool noteRollOctaves = true; // ...with a faint line where each octave starts (at every C)
  bool patternAll = false;     // the Pattern screen shows every lane side by side (off: one lane, picked by its tab)
  static constexpr bool kNotePreviewDefault = true;   // never off by default
  bool notePreview = kNotePreviewDefault;   // a note typed into the grid sounds as it goes in
  int videoRowStep = 1;         // File > Export MP4 shows every this many rows (1 to 4): fewer rows pass by in a song with many ticks per beat
  int editStep = 1;             // rows the caret moves down after a value is entered in a field (0 to 16; 0: it stays)
  float helpText = 1.25f;        // the text size of the windows to read in: the tutorial, machine help, node help, a pattern as code (Ctrl+wheel over one)
  float codeText = 1.0f;         // the code window's text size (Ctrl + / - / 0 while it has the keyboard, Ctrl+wheel over the code lane editor; both code editors share it)
  float patternDots = 0.45f;     // how bright an empty cell's dots are against a written cell, in the pattern grid
  float patternBackdrop = 0.5f;  // how bright the pattern rows behind the Instrument screen's graph are (0 hides them)
  float patternText = 1.0f;    // the Pattern grid's text size, as a multiple of the normal size
  bool seqNames = false;       // the Song screen's pattern cells show the pattern's name after its number (off: just the two-digit number; H toggles)
  bool soloHatch = false;      // solo-edit shows the whole song with the rest hatched and locked (off: the pattern on its own, rows from 0)
  bool hideEmpty = false;      // the Pattern screen leaves out columns with nothing in them
  bool seqOverview = true;     // the Song screen's strip at the right edge showing the whole song scaled to fit
  bool patternOverview = true; // the same, small, over the pattern editor's top right
  bool minimapOn = false;      // each cell of the Song screen shows a small picture of its pattern
  bool minimapLengths = true, minimapCaps = true, minimapParams = true;   // the picture's note lengths, note off / cut marks, parameter strip
  std::vector<std::string> pinnedMachines;   // the machines whose parameter windows are kept open (the web's floatPins); one that is not in the song is skipped
  std::string uiFont = "plex";     // the UI's typeface: "proggy" or "plex" (IBM Plex Mono)
  bool skinFont = true;             // a skin ("khaki", "cobalt") is drawn in its own typeface, not in uiFont
  bool sampleStrip = true;     // the Instrument screen's strip of sample pictures (graph toolbar)
  bool codeTimeline = true;    // the code lane editor shows its timeline under the code
  bool delayComp = true;       // delay compensation (as the web's Config, Playing): quicker paths wait for the slowest
  bool panelBorders = true;    // the floating parameter panels have a hairline border
  bool tintPatterns = true;    // the Pattern screen tints each pattern's rows with the pattern's colour
  // editing (the web's rowWrap and laneWrap): Up/Down wrap round the first and last row; Left/Right go past the last column to the next lane
  // and, with laneWrap, from the last lane back to the first
  bool rowWrap = false, laneWrap = false;
  int threads = 1;   // threads that render the instruments (the calling thread counts); 1: all on one. The sound is the same whatever the number
  // the graph's toolbar switches (the web's graphGrid, graphGridSize, graphGridMajor, graphSnap, wireStraight, pvHideCc)
  bool graphGrid = true;       // a faint dot grid behind the nodes
  int graphGridSize = 24, graphGridMajor = 12;   // the pixels between dots, and the dots between the brighter ones (0: none brighter)
  bool graphSnap = true;       // a node moved lands on a dot (Ctrl while dragging moves freely)
  int wireStraight = 60;       // wires between nodes closer than this (pixels) lose their S-curve, easing in up to twice it; 0 keeps every wire curved
  bool pvHideCc = false;       // the parameter view leaves out the parameters a command writes from a pattern
  bool tickLines = true;       // time and rate sliders: faint lines where song ticks fall (the web's tickLines)
  bool tickSnap = true;        // and a drag lands on a line when it is close; Alt drags freely (the web's tickSnap)
  bool graphPullOut = false;   // the web's graphPullOut: dragging a node far out of its chain takes it out (Shift+drag always does)
  // the Sample screen (the web's sliceSensitivity, sliceMinGap, sliceReplace, sliceWhole, waveHide*, hexMode, sampleAskMB)
  int sliceSensitivity = 50, sliceMinGap = 30;
  bool sliceReplace = true, sliceWhole = false;
  bool waveHideLoop = false, waveHideSel = false, waveHideSus = false;
  std::string hexMode = "both";   // what a slice marker shows: "relative" (0000..FFFF through the sample), "absolute" (its frame) or "both"
  int sampleAskMB = 10;           // the sample browser asks before reading files over this many megabytes
  // automatic backups (the web's backupOn, backupMinutes, backupKeep)
  bool backupOn = true;
  int backupMinutes = 3, backupKeep = 30;
  std::string demosFolder;  // File > Demos: the folder of demo songs (empty: looked for next to the app and in a webtracker checkout)
  std::string chordTaste;   // the chord progression builder's learned taste (JSON text: weights and counts), one for every song
  bool chordLog = true;     // saving a song also writes its chords to the chord log, which the chord suggestions learn from (app/chord_log.h)
  std::string drumStore;       // where extracted drums go (empty: "drums" in the preferences folder)
  std::string chordLogFolder;   // where the log is kept (empty: "chord-log" in the preferences folder); can be a git checkout
  std::vector<std::string> sampleBookmarks;   // folders the user marked in the sample browser, shown first there, in the order they were marked
  std::vector<std::string> recentFiles;   // the File menu's recent songs, newest first (at most kRecentMax)
  static constexpr int kRecentMax = 10;
  int arrangementRow = 0;   // the Song screen's row size in ticks (Ctrl+wheel); 0: a bar
};

Settings& settings();
std::string preferencesPath(const char* name);   // a file or folder of the preferences folder, or empty when there is none
std::string chordLogFolder();   // the folder in use: the chosen one, or the one in the preferences folder (empty when there is none)
void loadSettings();
void saveSettings();
void resetSettings();
void rememberRecent(const std::string& path);   // puts a song at the top of the recent list and saves the settings

}  // namespace wax::app
