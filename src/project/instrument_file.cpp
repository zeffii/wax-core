#include "project/instrument_file.h"

#include <set>
#include <stdexcept>

#include "project/save.h"
#include "project/samples.h"

namespace wax {
namespace {

constexpr const char* kFormat = "webtracker-instrument";

// The sample ids a definition plays: `samples` maps a node to one id or a list of them.
std::set<std::string> usedSamples(const Json& definition) {
  std::set<std::string> used;
  const Json samples = definition.value("samples", Json::object());
  for (const auto& [node, value] : samples.items()) {
    if (value.is_string()) used.insert(value.get<std::string>());
    else if (value.is_array()) for (const Json& v : value) if (v.is_string()) used.insert(v.get<std::string>());
  }
  return used;
}

}  // namespace

std::string serializeInstrument(const Project& project, const std::string& id) {
  const Json song = Json::parse(serializeProject(project));   // (the definition as a song would save it, with every edit)
  const Json instruments = song.value("instruments", Json::object());
  if (!instruments.contains(id)) throw std::runtime_error("No instrument called \"" + id + "\".");
  const Json definition = instruments[id];
  const Json pool = song.value("samples", Json::object());
  Json samples = Json::object();
  for (const std::string& s : usedSamples(definition)) if (!isPoolSample(s) && pool.contains(s)) samples[s] = pool[s];
  const Json file = {{"format", kFormat}, {"version", song.value("version", 1)}, {"name", id}, {"instrument", definition}, {"samples", samples}};
  return file.dump(1);
}

InstrumentFile parseInstrument(const std::string& text) {
  Json data;
  try { data = Json::parse(text); } catch (const std::exception&) { throw std::runtime_error("Not an instrument file (invalid JSON)."); }
  if (!data.is_object() || data.value("format", std::string()) != kFormat) throw std::runtime_error("Not an instrument file.");
  if (data.value("version", 0) != 1) throw std::runtime_error("Unsupported file version " + data.value("version", Json()).dump() + "; this build reads version 1.");
  InstrumentFile out;
  out.name = data.value("name", std::string("instrument"));
  out.definition = data.value("instrument", Json());
  if (!out.definition.is_object() || !out.definition.contains("graph")) throw std::runtime_error("The instrument file has no graph.");
  out.samples = Json::object();
  const Json samples = data.value("samples", Json::object());   // (named, so it outlives the loop over its items)
  for (const auto& [sid, sample] : samples.items()) if (!isPoolSample(sid)) out.samples[sid] = sample;
  for (const std::string& s : usedSamples(out.definition)) {
    if (!out.samples.contains(s) && !isPoolSample(s)) throw std::runtime_error("The instrument uses unknown sample \"" + s + "\".");
  }
  for (Json& n : out.definition["graph"]["nodes"]) if (n.value("type", std::string()) == "note") n["type"] = "msg";   // the message node was first called note
  Json one = Json::object();
  one["one"] = out.definition;
  upgradeLfoPortUnits(one);
  Json whole = Json::object();
  whole["instruments"] = one;
  upgradePresetRanges(whole);
  out.definition = whole["instruments"]["one"];
  return out;
}

}  // namespace wax
