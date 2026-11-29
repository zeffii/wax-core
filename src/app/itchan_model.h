// The editing model behind the IT channel's panel: plain functions on the node's data, no drawing. Each returns the new data and leaves its
// argument alone. Port of webtracker src/graph/itchanmodel.js (the sample side first).
//
// A slot of the node plays a sample of the bank. By default it plays all of it, with the loops the bank gives it. A slot's proxy,
// `data.smp[slot].proxy`, picks a stretch of the sample (`start`, `end`, in the bank sample's frames) and may give it loops of its own
// (`loop`, `sus`: { on, start, end, pingpong, xfade, track }, also in the bank sample's frames). The node does the rest (itchan.cpp, buildBank).
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "project/project.h"
#include "project/sample_edit.h"

namespace wax::app::itmodel {

struct Range { int start = 0, end = 0; };

// The stretch a slot plays: [start, end) in the bank sample's frames.
Range rangeOf(const Json& data, int slot, int length);

// One loop of a slot, and where it comes from. `active` is false when the loop is off or lies outside the stretch (which the node drops).
struct LoopInfo {
  bool on = false, pingpong = false, own = false, exists = false, inside = false, active = false;
  double start = 0, end = 0, xfade = 0;
  std::string trackMode;   // "" (constant width), "center", "left" or "right": how the width follows the pitch (IT 3)
  double trackAmount = 1;
};
struct Loops { LoopInfo loop, sus; };
Loops loopsOf(const EditableSample& bank, const Json& data, int slot);

// Moves the stretch's start or end (`edge`: "start" or "end") to `frame`, keeping at least 2 frames.
Json moveRangeEdge(const Json& data, int slot, const std::string& edge, double frame, int length);

// What a change to a loop may hold: a field left at its default of "unset" is not changed.
struct LoopChange {
  std::optional<bool> on, pingpong;
  std::optional<double> start, end, xfade;
  bool setTrack = false;           // `trackMode` and `trackAmount` are to be written ("" takes the tracking off)
  std::string trackMode;
  double trackAmount = 1;
};
// Sets one loop (`which`: "loop" or "sus") of a slot's proxy; the loop is kept inside the stretch.
Json setLoop(const Json& data, int slot, const std::string& which, const EditableSample& bank, const LoopChange& change);

// Slides a loop along the sample, its length unchanged: its start goes to `start`, held inside the stretch.
Json moveLoop(const Json& data, int slot, const std::string& which, const EditableSample& bank, double start);

// Back to the bank's stretch and loops.
Json clearProxy(const Json& data, int slot);

// ---- instruments and their envelopes (data.ins: a list of instruments or nulls; see itchan.cpp for the fields) ----

constexpr int kDefaultFade = 10;   // a new instrument fades out at this speed once its note is released (IT's own default is none)
constexpr int kEnvMaxPoints = 25;  // what an IT file holds
constexpr int kEnvMaxTick = 9999;

// A new instrument playing sample `slot` on every key.
Json newInstrument(int slot);
// One instrument for each sample, each playing its own sample on every key: the same as having none, until it is edited.
Json instrumentsFor(int count);
// The data's instrument list with `patch` (keys to set) applied to instrument `index`, which is made when it is not there yet.
Json withInstrument(const Json& data, int index, const Json& patch);

// A starting envelope for `kind` ("vol", "pan2", "pit"): volume a short rise and fall with a sustain point, the others flat in the middle.
Json newEnvelope(const std::string& kind);
struct AddedPoint { Json env; int index = -1; };
// Adds a point, keeping the ticks in order. The same envelope and index -1 when it is full or the tick is taken.
AddedPoint addPoint(const Json& env, double tick, double value);
// Moves a point; its tick stays between its neighbours' (the first stays at tick 0).
Json movePoint(const Json& env, int index, double tick, double value);
// Removes a point (an envelope keeps at least two).
Json removePoint(const Json& env, int index);
// Sets the loop (`kind` "loop") or sustain ("sus") marks to a pair of points; from < 0 clears them.
Json setMarks(const Json& env, const std::string& kind, int from, int to);

}  // namespace wax::app::itmodel
