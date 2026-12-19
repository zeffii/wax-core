// Song presets: a snapshot of the parameters of an instrument's nodes, kept on the instrument as
//   presets: [{ id, name, node?, values: { "node.param": number }, data?: { node: its drawings } }]
// For the whole instrument, or (with `node`) for that one node only: recalling it changes that node and leaves the rest. The id is what a
// pattern's command 00 recalls, and says who the preset is for: 10xx the instrument, 20xx a node. It is stable: a new preset gets the
// lowest free one in its range, and removing a preset leaves the others where they are. These functions build the new list; SetPresets
// (edit/document.h) puts it on the instrument. (As src/project/presets.js in the web app.)
#pragma once

#include <functional>
#include <optional>
#include <string>

#include "project/project.h"

namespace wax {

// The sound as it is now. `live` gives the running value of "instrument.node.param", or nothing when the engine has none (the value the
// graph holds is used then).
// With `onlyNode`, that node's values alone.
Json capturePreset(const Instrument& instrument, const std::function<std::optional<double>(const std::string&)>& live, const std::string& onlyNode = "");

// The drawings the instrument's nodes carry now ({ node: data }, only nodes that have any): kept with a preset beside its values.
Json capturePresetData(const Instrument& instrument, const std::string& onlyNode = "");

constexpr int kInstrumentPresets = 0x1000, kNodePresets = 0x2000, kPresetRange = 0x100;

// The instrument's presets with `values` (and the drawings `data`, when given) added under the lowest free id of its range (named
// "preset 1003" when `name` is empty); `id` gets that id. `node`: a preset for that node (20xx); empty: for the instrument (10xx).
// Throws when the range is full.
Json presetsWithAdded(const Instrument& instrument, const std::string& name, const Json& values, int& id, const Json& data = Json(),
                      const std::string& node = "");
Json presetsWithValues(const Instrument& instrument, int id, const Json& values, const Json& data = Json());   // overwrite: id and name stay
Json presetsWithName(const Instrument& instrument, int id, const std::string& name);   // throws when the name is empty
Json presetsWithout(const Instrument& instrument, int id);

std::string presetLabel(int id);   // "1003"
std::string presetTitle(const Json& preset);   // "cardinal · 2001 dark", "instrument · 1000 verse"
std::string presetScope(const Json& preset);   // its node, or "" for the whole instrument
Json presetList(const Instrument& instrument);   // the presets (an empty array when it has none)

}  // namespace wax
