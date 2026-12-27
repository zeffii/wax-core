// Code lanes (a lane whose machine is a code machine: its patterns are clips of code that play the other machines), run by
// the web app's own code (webtracker src/live/, embedded by tools/gen-live-js.mjs) in QuickJS, so the two apps agree.
// One JavaScript engine for the program, behind a lock: any thread may call, one at a time.
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/node.h"   // Json
#include "core/params.h"
#include "project/project.h"
#include "seq/columns.h"

namespace wax::codelane {

// A code lane laid along the song, for the sequencer (the web's livePayload): events sorted by time, `type` 0 note on, 1 note off,
// 2 parameter; `start[t]` is the first event at or after tick t.
struct Events {
  std::vector<std::string> targets;   // the machines it plays (an event's `target` indexes this)
  std::vector<double> at;             // in ticks, with the fraction
  std::vector<std::uint8_t> type;
  std::vector<std::int16_t> target, track;
  std::vector<std::uint8_t> note;
  std::vector<float> vel;
  std::vector<int> slot;
  std::vector<double> value;
  std::vector<int> start;
};

// The events of a code lane of the project. Empty (no events) when the code can't be run at all; a clip with a mistake plays the
// last code of it that worked, as in the web app.
std::shared_ptr<const Events> laneEvents(const Project& project, const Lane& lane, const ParamRegistry& registry);

// What a clip's code makes, for the editor: { steps: [{ track, at, end, locs: [[from, to]] }], tracks: [{ name, lines, muted }],
// error: null | { message, line }, problems: [{ track, line, message }], shownTracks (the tracks to colour: the last code that worked
// while this one has a mistake), lastGood, rows (the timeline: see app/code_timeline.h) }. `ticks`: the clip's length; `seconds`: how long the code may run.
Json compileClip(const Project& project, const ParamRegistry& registry, const std::string& laneId, const std::string& clipId, const std::string& code, int ticks, double seconds = 3);

// Columns of a pattern written in the pattern language (the web's src/live/frompattern.js): { code, remarks }. `columns`: the lane's columns,
// `chosen`: the wanted ones (empty: all).
Json patternCode(const Project& project, const ParamRegistry& registry, const Lane& lane, const Pattern& pattern, const std::vector<Column>& columns, const std::vector<int>& chosen);

// The tutorial's text (markdown; the web's src/live/tutorial.md), and its pictures (src/live/example.js): `bars` bars of an example's code as
// { rows (for readTimeline), ticks, barTicks, beatTicks }; for a "::show ARGS::" line also { code, whole (the line to copy), words }.
const std::string& tutorialText();
Json tutorialExample(const std::string& code, int bars);
Json tutorialShow(const std::string& args);

// A new clip's code (it plays the first of the song's machines), as the web app writes it.
std::string starterCode(const Project& project);
// The names of the pattern language's own functions (s, note, chord, stack...), for the editor's colours.
const std::vector<std::string>& libraryNames();

// Whether an instrument is a code machine (`live: true` in its definition).
bool isCodeMachine(const Instrument& instrument);

// Ticks in one cycle of the pattern language: a bar of the song.
int barTicks(const Project& project);

}  // namespace wax::codelane
