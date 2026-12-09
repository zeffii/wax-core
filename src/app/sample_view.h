// The Sample screen (F4): the project's samples in a list, the settings of the chosen one (loops, levels, rate, selection) as small
// controls, and its waveform below with the loop, sustain loop, selection and slice markers drawn on it and edited with the mouse.
// Port of webtracker src/project/samplescreen.js and waveform.js. Every change is one undoable SetSample edit.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "edit/document.h"
#include "live/preview.h"
#include "live/loopback.h"
#include "live/recorder.h"
#include "project/sample_edit.h"

namespace wax::app {

struct SampleView {
  std::string selected;                // the chosen sample's id
  int selFrom = 0, selTo = 0;          // the selection (edits act on it; empty: the whole sample)
  int head = 0;                        // the playhead: where a paste goes, and where Space plays from
  int activeSlice = -1;                // the slice marker the nudge keys move
  int octave = 5;
  double viewFrom = 0, viewTo = 0;     // the part of the sample shown, in frames (0, 0: all of it)
  std::string status;                  // the last thing that went wrong (or was done), shown under the waveform
  SampleClip clip;                     // the clipboard: stays when another sample is chosen

  // what the mouse is dragging on the waveform
  enum class Drag { None, Select, Region, LoopStart, LoopEnd, Slice } drag = Drag::None;
  bool dragSustain = false;
  int dragAnchor = 0, dragStart = 0, dragEnd = 0, dragSlice = 0;
  bool dragMoved = false;
  std::vector<int> dragSlices;

  // the chosen sample decoded for drawing, and the waveform's peaks for the size it is drawn at
  EditableSample cache;
  std::string cacheId;
  int cacheRevision = -1;
  std::vector<float> peaks;
  std::string peaksKey;
  bool spectrogram = false;            // the display shows the spectrogram instead of the waveform
  std::string spectrumKey;             // what the spectrogram picture on show was made for (its pixels are kept as a texture)

  // auto-slice: the dialog's settings and what they would mark
  bool sliceOpen = false;   // (the settings are in Config: app::settings())
  std::vector<int> sliceHits, sliceMarks;
  int sliceFrom = 0, sliceTo = 0;
  std::string sliceKey;

  // the sample's ranges (the range command plays them): the picked one, by its frames (it keeps its place when the numbers change),
  // and a drag on the range strip (0 none, 1 make, 2 the start end, 3 the end end, 4 move)
  int pickFrom = -1, pickTo = -1;
  int rangeDrag = 0, rangeIndex = -1, rangeGrab = 0, rangeAnchor = 0, rangeA = 0, rangeB = 0;
  bool rangeMoved = false;
  bool rangeKeys = false;              // the strip or the table was clicked last: Delete and Esc act on the picked range

  int heldKey = -1;                    // the piano key playing the sample (ImGuiKey), -1 for none

  // the keyboard, as on Impulse Tracker's sample screen: which place has the keys (Tab goes round), the settings field picked there,
  // and a value being typed into it
  enum class Focus { List, Params, Wave } focus = Focus::List;
  int field = 0;
  int typing = -1;                     // the field being typed into, -1 none
  char typed[64] = {};
  bool typeFocus = false;              // (the text box takes the keys on its first frame)
  bool scrollList = false;
  int listSlot = -1;                   // the slot the list's cursor is on (empty slots too); -1: the chosen sample's
  int quietFrame = -1;                 // the frame a load from the browser ended in: its Enter or Esc goes no further
  int loadSlot = -1;                   // an empty slot waiting for a file from the browser (Load), -1 none: the browser has the keys meanwhile

  // recording what you hear into a new sample: what has come in so far (emptied from the recorder every frame, on any screen)
  std::vector<float> recLeft, recRight;
  bool recFromCard = false;                   // what's recorded: Wax's own output, or the sound card's (every program playing)
  std::shared_ptr<Loopback> loopback;         // open while recording the sound card             // the list scrolls to the chosen sample (it was moved to with the keys)
};

// The sample list's slots, as Impulse Tracker's: at least 24, each holding a sample's id or empty. A sample with a "slot" keeps it; the others
// fill the free slots in the order of the file. There is always an empty slot after the last sample.
std::vector<std::string> sampleSlots(const Project& project);

// Loads `sample` (as the file keeps it: see encodeSample) as `id` into the empty slot `slot`, the others keeping theirs: one undo step.
void addSampleAtSlot(Document& document, const std::string& id, Json sample, int slot);

// Draws the screen filling the space it is called in. True when the project changed (the caller then runs syncSamples).
// `recorder` and `rate`: the output's, for recording what you hear into a new sample.
bool drawSampleScreen(SampleView& view, Document& document, Preview& preview, Recorder& recorder, double rate, float scale);

// Keeps a recording going while another screen is shown: call once per frame.
void drainRecording(SampleView& view, Recorder& recorder);

}  // namespace wax::app
