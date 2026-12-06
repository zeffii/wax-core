// The faint waveform drawn down an IT channel lane's rows: where each note's sample is at every tick, read from the pattern.
//
// It is switched on per IT channel node, in its window ("wave in pattern": the node's data `patternWave`). The trace follows
// the notes, the Ins and Vol columns, the instrument's keyboard map, the sample's own speed, the slot's stretch and its loops
// (the sustain loop while the key is held), a note off (a fade with an instrument, else a cut) and a cut. It does not follow the
// effects (slides, vibrato, sample offset, retrigger) or the volume envelope: it is a guide to where the sound is, not the sound.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "edit/document.h"
#include "engine/engine.h"
#include "project/sample_edit.h"

namespace wax::app {

inline constexpr int kWaveSlices = 4;   // each row is drawn in this many slices, top to bottom

// The trace of a lane: for each tick, kWaveSlices pairs of (lowest, highest) sample values, already scaled by the note's volume;
// both 0 where nothing plays.
using WaveTrace = std::vector<float>;

class WaveTraces {
public:
  // The trace of `lane`, or nullptr when its instrument has no IT channel with the waveform switched on. `rows` are the lane's rows
  // as the tables show them. Worked out again only when the document has changed.
  const WaveTrace* of(const Document& doc, const Engine& engine, const Lane& lane, const std::vector<std::vector<std::string>>& rows);

private:
  struct Entry { int revision = -1; bool on = false; WaveTrace trace; };
  struct Bank { int revision = -1; EditableSample sample; bool ok = false; };
  const EditableSample* bank(const Document& doc, const std::string& id);
  std::map<std::string, Entry> lanes_;
  std::map<std::string, Bank> banks_;
};

}  // namespace wax::app
