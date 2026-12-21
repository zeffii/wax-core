#include "project/project.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

#include "core/node_registry.h"
#include "project/master.h"

namespace wax {

namespace {

// A row as the web reads it: cells split by any run of white space. A row pasted from the Windows clipboard by an older build
// can hold a carriage return between cells; it is read as a space, as the web app does. Other rows are left exactly as they are.
std::string tidyRow(const std::string& row) {
  if (row.find_first_of("\r\t\n") == std::string::npos) return row;
  std::string out;
  bool gap = false;
  for (const char c : row) {
    if (c == ' ' || c == '\r' || c == '\t' || c == '\n') { gap = !out.empty(); continue; }
    if (gap) { out += ' '; gap = false; }
    out += c;
  }
  return out;
}

}  // namespace
namespace {

constexpr const char* kFormat = "webtracker";
constexpr int kVersion = 1;

std::runtime_error problem(const std::string& message) { return std::runtime_error(message); }

std::string text(const Json& object, const char* key) { return object.value(key, std::string()); }

Song readSong(const Json& data) {
  Song song;
  song.raw = data;
  song.name = data.value("name", song.name);
  song.bpm = data.value("bpm", song.bpm);
  song.ticksPerBeat = data.value("ticksPerBeat", song.ticksPerBeat);
  song.length = data.value("length", song.length);
  song.swing = data.value("swing", song.swing);
  song.beatsPerBar = data.value("beatsPerBar", song.beatsPerBar);
  return song;
}

GraphNode readNode(const Json& n) {
  GraphNode node;
  node.id = n.at("id").get<std::string>();
  node.type = n.at("type").get<std::string>();
  if (node.type == "busin") node.type = "bus-in";   // build 748 called it busin
  if (node.type == "note") node.type = "msg";       // the message node was first called note
  node.params = n.value("params", Json::object());
  node.ports = n.value("ports", std::vector<std::string>());
  node.stereo = n.value("stereo", false);
  node.alias = text(n, "alias");
  node.source = text(n, "source");
  node.parts = n.value("parts", Json());
  node.data = n.value("data", Json());
  if (n.contains("patch") && n["patch"].is_object()) node.patch.set(readBildPatch(n["patch"]));
  node.keepView = n.value("keepView", false);
  if (n.contains("presetRow") && n["presetRow"].is_boolean()) node.presetRow = n["presetRow"].get<bool>() ? 1 : 0;
  if (n.contains("x") && n["x"].is_number() && n.contains("y") && n["y"].is_number()) { node.x = n["x"].get<double>(); node.y = n["y"].get<double>(); node.placed = true; }
  return node;
}

Graph readGraph(const Json& data) {
  Graph graph;
  for (const Json& n : data.value("nodes", Json::array())) graph.nodes.push_back(readNode(n));
  for (const Json& c : data.value("connections", Json::array())) {
    graph.connections.push_back({c.at(0).get<std::string>(), c.at(1).get<std::string>()});
  }
  graph.voices = data.value("voices", 1);
  graph.tune = data.contains("tune") && data["tune"].is_number() ? std::clamp(static_cast<int>(std::lround(data["tune"].get<double>())), -48, 48) : 0;
  graph.neverSleeps = text(data, "sleep") == "never";
  return graph;
}

Instrument readInstrument(const std::string& id, const Json& data) {
  Instrument instrument;
  instrument.id = id;
  instrument.raw = data;
  instrument.graph = readGraph(data.value("graph", Json::object()));
  instrument.noteColumns = data.value("noteColumns", 1);
  instrument.noVel = data.value("noVel", false);
  instrument.previewMs = std::clamp(data.value("previewMs", 0), 0, 10000);

  for (const Json& e : data.value("exposed", Json::array())) {
    instrument.exposed.push_back({text(e, "node"), text(e, "param"), e.value("bits", 8), text(e, "scale") == "log", text(e, "label"), text(e, "long")});
  }
  for (const Json& c : data.value("commands", Json::array())) {
    Command command;
    command.id = c.value("id", 0);
    command.node = text(c, "node");
    command.param = text(c, "param");
    command.log = text(c, "scale") == "log";
    if (c.contains("fixed") && c["fixed"].is_number()) command.fixed = c["fixed"].get<double>();
    command.reset = c.value("reset", 0);
    command.setting = text(c, "setting");
    instrument.commands.push_back(std::move(command));
  }
  // A sampler instrument saved before the range command (F1, web build 843) gets it, where its id and parameter are both free (as the web's
  // file.js does on loading).
  for (const GraphNode& node : instrument.graph.nodes) {
    if (node.type != "sampler" || instrument.commands.empty()) continue;
    const bool taken = std::any_of(instrument.commands.begin(), instrument.commands.end(), [&](const Command& c) { return c.id == 0xF1 || (c.node == node.id && c.param == "range"); });
    if (!taken) { Command range; range.id = 0xF1; range.node = node.id; range.param = "range"; instrument.commands.push_back(range); }
    break;
  }
  const Json triggers = data.value("triggers", Json::array());
  for (std::size_t i = 0; i < triggers.size(); i++) {
    instrument.triggers.push_back({triggers[i].value("note", static_cast<int>(i)), text(triggers[i], "label"), text(triggers[i], "long")});
  }
  if (data.contains("meta")) {
    instrument.isMeta = true;
    for (const Json& m : data["meta"].value("columns", Json::array())) {
      MetaColumn column;
      column.id = text(m, "id");
      column.instrument = text(m, "instrument");
      column.role = text(m, "role");
      column.nc = m.value("nc", 0);
      column.tc = m.value("tc", 0);
      column.node = text(m, "node");
      column.param = text(m, "param");
      column.bits = m.value("bits", 0);
      column.root = m.value("root", 60);
      column.header = text(m, "header");
      instrument.metaColumns.push_back(std::move(column));
    }
  }
  return instrument;
}

Lane readLane(const Json& data) {
  Lane lane;
  lane.id = data.at("id").get<std::string>();
  lane.instrument = data.at("instrument").get<std::string>();
  lane.raw = data;
  const Json patterns = data.value("patterns", Json::object());   // (named, so it outlives the loop over its items)
  for (const auto& [id, p] : patterns.items()) {
    Pattern pattern;
    pattern.id = id;
    pattern.name = p.value("name", id);
    if (p.contains("color")) pattern.color = p["color"];
    pattern.index = p.value("index", 0);
    if (p.contains("code")) {   // a code lane's clip: its code and its length in ticks
      pattern.code = p.value("code", std::string());
      pattern.rows.assign(static_cast<std::size_t>(std::max(1, p.value("length", 64))), "|");
    } else {
      pattern.rows = p.value("rows", std::vector<std::string>());
      for (std::string& row : pattern.rows) row = tidyRow(row);
    }
    lane.patterns.push_back(std::move(pattern));
  }
  for (const Json& p : data.value("placements", Json::array())) {
    lane.placements.push_back({p.at("puid").get<std::string>(), p.value("start", 0), p.value("length", 0)});
  }
  lane.mutes = data.value("mutes", std::vector<int>());
  lane.offs = data.value("offs", std::vector<int>());
  lane.silenced = data.value("silenced", false);
  return lane;
}

}  // namespace

double GraphNode::param(const std::string& name, double fallback) const {
  const auto found = params.find(name);
  if (found == params.end()) return fallback;
  if (found->is_number()) return found->get<double>();
  if (found->is_boolean()) return found->get<bool>() ? 1.0 : 0.0;
  return fallback;
}

const Instrument* Project::findInstrument(const std::string& id) const {
  for (const Instrument& instrument : instruments) if (instrument.id == id) return &instrument;
  return nullptr;
}

std::vector<std::string> Project::nodeTypes() const {
  std::set<std::string> types;
  for (const Instrument& instrument : instruments) for (const GraphNode& node : instrument.graph.nodes) types.insert(node.type);
  return {types.begin(), types.end()};
}

Instrument instrumentFromJson(const std::string& id, const Json& data) { return readInstrument(id, data); }

Lane blankLane(const std::string& laneId, const std::string& instrumentId) {
  Json data = Json::object();
  data["id"] = laneId;
  data["instrument"] = instrumentId;
  data["patterns"] = Json::object();
  data["placements"] = Json::array();
  data["mutes"] = Json::array();
  data["offs"] = Json::array();
  data["curves"] = Json::array();
  return readLane(data);
}

// IT channels saved before the Off column (web build 847) get it after Vol, the cells of their patterns moved to match, and the block count
// commands (FF, F0) where their ids are free. Port of the web's upgradeItLayout (src/project/file.js).
void upgradeItLayout(Json& data) {
  if (!data.contains("instruments") || !data["instruments"].is_object()) return;
  // IT channels saved before build 849 (850 for F1, 882 for the volume slides) get the sampler's pitch, range and volume commands where
  // their id is free (the web's IT_PITCH_COMMANDS)
  static const std::pair<int, const char*> kItPitchCommands[] = {{0x1E, "subdivide"}, {0x20, "portDown"}, {0x21, "portUp"}, {0x22, "portFineDown"},
      {0x23, "portFineUp"}, {0x24, "portTo"}, {0x40, "vibSpeed"}, {0x41, "vibDepth"}, {0x42, "vibWave"}, {0x50, "vibSync"}, {0x51, "vibPhase"}, {0xF1, "range"},
      {0x18, "volLin"}, {0x19, "volLog"}, {0x1A, "volDown"}, {0x1B, "volUp"}, {0x1C, "volFineDown"}, {0x1D, "volFineUp"},
      {0x90, "volDownMs"}, {0x91, "volUpMs"}, {0x92, "volFineDownMs"}, {0x93, "volFineUpMs"}, {0x0A, "reverse"}};
  for (auto& [pid, def] : data["instruments"].items()) {
    if (!def.is_object() || !def.contains("graph") || !def.contains("commands") || !def["commands"].is_array()) continue;
    std::string node;
    for (const Json& n : def["graph"].value("nodes", Json::array())) if (n.value("type", std::string()) == "itchan") { node = n.value("id", std::string()); break; }
    if (node.empty()) continue;
    Json& commands = def["commands"];
    for (const auto& [cid, param] : kItPitchCommands) {
      const bool taken = std::any_of(commands.begin(), commands.end(), [cid = cid](const Json& c) { return c.value("id", -1) == cid; });
      if (!taken) commands.push_back(Json{{"id", cid}, {"node", node}, {"param", param}});
    }
  }
  for (auto& [id, def] : data["instruments"].items()) {
    if (!def.is_object() || !def.contains("graph") || !def["exposed"].is_array()) continue;
    std::string node;
    for (const Json& n : def["graph"].value("nodes", Json::array())) if (n.value("type", std::string()) == "itchan") { node = n.value("id", std::string()); break; }
    if (node.empty()) continue;
    Json& exposed = def["exposed"];
    bool has = false;
    int vcol = -1;
    for (std::size_t i = 0; i < exposed.size(); i++) {
      if (exposed[i].value("node", std::string()) != node) continue;
      if (exposed[i].value("param", std::string()) == "offset") has = true;
      if (exposed[i].value("param", std::string()) == "vcol") vcol = static_cast<int>(i);
    }
    if (has) continue;
    const int where = vcol >= 0 ? vcol + 1 : static_cast<int>(exposed.size());
    const int noteColumns = std::max(1, std::min(8, def.value("noteColumns", 1)));
    const int noteCells = noteColumns * (def.value("noVel", false) ? 1 : 2) + static_cast<int>(def.value("triggers", Json::array()).size());
    exposed.insert(exposed.begin() + where, Json{{"node", node}, {"param", "offset"}, {"label", "Off"}, {"long", "Sample offset"}, {"bits", 16}});
    if (data.contains("lanes") && data["lanes"].is_array()) {
      for (Json& lane : data["lanes"]) {
        if (lane.value("instrument", std::string()) != id || !lane.contains("patterns") || !lane["patterns"].is_object()) continue;
        for (auto& [pid, pattern] : lane["patterns"].items()) {
          if (!pattern.contains("rows") || !pattern["rows"].is_array()) continue;
          for (Json& row : pattern["rows"]) {
            if (!row.is_string()) continue;
            std::istringstream words(row.get<std::string>());
            std::vector<std::string> cells;
            for (std::string w; words >> w;) cells.push_back(w);
            if (static_cast<int>(cells.size()) < noteCells + where) continue;   // a short row: its missing cells are blank anyway
            cells.insert(cells.begin() + noteCells + where, "....");
            std::string line;
            for (std::size_t k = 0; k < cells.size(); k++) line += (k ? " " : "") + cells[k];
            row = line;
          }
        }
      }
    }
    if (def.contains("commands") && def["commands"].is_array()) {
      for (const int cid : {0xFF, 0xF0}) {
        bool taken = false;
        for (const Json& c : def["commands"]) if (c.value("id", -1) == cid) taken = true;
        if (taken) continue;
        Json command = {{"id", cid}, {"node", node}, {"param", "blockCount"}};
        if (cid == 0xF0) command["fixed"] = 65535;
        def["commands"].push_back(command);
      }
    }
  }
}

// An lfo wired to a parameter port, saved before web build 889, sent the port 0 to 1 from its swing (or min and max); since then it
// runs between lo and hi in the port's own units. Its lo and hi are worked out so it sounds as it did. Port of the web's
// upgradeLfoPortUnits (src/project/file.js). `instruments` is the object of instrument definitions.
void upgradeLfoPortUnits(Json& instruments) {
  if (!instruments.is_object()) return;
  const NodeRegistry& types = builtinNodes();
  for (auto& [instrumentId, def] : instruments.items()) {
    if (!def.is_object() || !def.contains("graph") || !def["graph"].is_object()) continue;
    Json& graph = def["graph"];
    if (!graph.contains("nodes") || !graph["nodes"].is_array()) continue;
    for (Json& lfo : graph["nodes"]) {
      if (lfo.value("type", std::string()) != "lfo") continue;
      const Json params = lfo.value("params", Json::object());
      if (params.contains("lo") || params.contains("hi")) continue;
      const std::string from = lfo.value("id", std::string()) + ".out";
      std::string toNode, toParam;
      for (const Json& wire : graph.value("connections", Json::array())) {
        if (!wire.is_array() || wire.size() < 2 || !wire[0].is_string() || !wire[1].is_string() || wire[0].get<std::string>() != from) continue;
        const std::string to = wire[1].get<std::string>();
        const auto dot = to.find('.');
        if (dot == std::string::npos || to.compare(dot + 1, 1, "@") != 0) continue;
        toNode = to.substr(0, dot);
        toParam = to.substr(dot + 2);
        break;
      }
      if (toNode.empty()) continue;
      const NodeType* targetType = nullptr;
      for (const Json& n : graph["nodes"]) if (n.value("id", std::string()) == toNode) targetType = types.find(n.value("type", std::string()));
      if (!targetType) continue;
      const int at = targetType->paramIndex(toParam);
      if (at < 0) continue;
      const ParamSpec& spec = targetType->params[static_cast<std::size_t>(at)];
      const bool log = spec.min > 0 && spec.max / spec.min >= 50;
      const auto valueAt = [&](double x) {
        x = std::clamp(x, 0.0, 1.0);
        return log ? spec.min * std::pow(spec.max / spec.min, x) : spec.min + x * (spec.max - spec.min);
      };
      const auto number = [&](const char* name, double fallback) { return params.contains(name) && params[name].is_number() ? params[name].get<double>() : fallback; };
      const bool ranged = number("range", 0) >= 0.5;
      Json next = params;
      next["lo"] = valueAt(ranged ? number("min", 0) : 0);
      next["hi"] = valueAt(ranged ? number("max", 1) : number("amount", 1));
      lfo["params"] = next;
    }
  }
}

// (as upgradePresetRanges in the web's src/project/presets.js)
GraphNode graphNodeFromJson(const Json& node) { return readNode(node); }

const Graph* graphNamed(const Project& project, const std::string& graphId) {
  const std::size_t slash = graphId.find('/');
  const Instrument* instrument = project.findInstrument(graphId.substr(0, slash));
  if (!instrument) return nullptr;
  if (slash == std::string::npos) return &instrument->graph;
  for (const GraphNode& node : instrument->graph.nodes)
    if (node.id == graphId.substr(slash + 1) && node.type == "bild") return node.patch ? &node.patch->graph : nullptr;
  return nullptr;
}

BildPatch readBildPatch(const Json& patch) {
  BildPatch out;
  out.graph = readGraph(patch);
  out.macros = patch.value("macros", Json::array());
  out.fileNodes = patch.value("nodes", Json::array());
  return out;
}

PatchBox::PatchBox(const PatchBox& other) : patch_(other.patch_ ? std::make_unique<BildPatch>(*other.patch_) : nullptr) {}
PatchBox& PatchBox::operator=(const PatchBox& other) {
  if (this != &other) patch_ = other.patch_ ? std::make_unique<BildPatch>(*other.patch_) : nullptr;
  return *this;
}
PatchBox::~PatchBox() = default;
void PatchBox::set(BildPatch value) { patch_ = std::make_unique<BildPatch>(std::move(value)); }
void PatchBox::reset() { patch_.reset(); }

int upgradePresetRanges(Json& data) {
  constexpr int kInstrumentRange = 0x1000;
  int moved = 0;
  if (!data.contains("instruments") || !data["instruments"].is_object()) return 0;
  for (auto& [instrumentId, def] : data["instruments"].items()) {
    if (!def.is_object() || !def.contains("presets") || !def["presets"].is_array()) continue;
    Json& presets = def["presets"];
    std::vector<Json*> old;
    std::set<int> used;
    for (Json& p : presets) {
      used.insert(p.value("id", -1));
      if (p.value("id", 0) < kInstrumentRange) old.push_back(&p);
    }
    if (old.empty()) continue;
    std::stable_sort(old.begin(), old.end(), [](const Json* a, const Json* b) { return a->value("id", 0) < b->value("id", 0); });
    std::map<int, int> renumbered;
    int next = kInstrumentRange;
    for (Json* p : old) {
      while (used.count(next)) next++;
      renumbered[p->value("id", 0)] = next;
      used.insert(next);
      (*p)["id"] = next;
      moved++;
    }
    std::stable_sort(presets.begin(), presets.end(), [](const Json& a, const Json& b) { return a.value("id", 0) < b.value("id", 0); });
    if (!data.contains("lanes") || !data["lanes"].is_array()) continue;
    for (Json& lane : data["lanes"]) {
      if (lane.value("instrument", std::string()) != instrumentId || !lane.contains("patterns")) continue;
      for (auto& [patternId, pattern] : lane["patterns"].items()) {
        if (!pattern.contains("rows") || !pattern["rows"].is_array()) continue;
        for (Json& row : pattern["rows"]) {
          if (!row.is_string()) continue;
          std::string line = row.get<std::string>();
          const std::size_t end = line.find_last_not_of(" \t");
          if (end == std::string::npos) continue;
          const std::size_t start = line.find_last_of(" \t", end) == std::string::npos ? 0 : line.find_last_of(" \t", end) + 1;
          const std::string cell = line.substr(start, end + 1 - start);
          if (cell.size() != 6 || cell[0] != '0' || cell[1] != '0' || cell.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) continue;
          const auto found = renumbered.find(static_cast<int>(std::stoul(cell.substr(2), nullptr, 16)));
          if (found == renumbered.end()) continue;
          char replacement[8];
          std::snprintf(replacement, sizeof replacement, "00%04X", found->second);
          row = line.substr(0, start) + replacement + line.substr(end + 1);
        }
      }
    }
  }
  return moved;
}

Project parseProject(const std::string& fileText) {
  Json data;
  try {
    data = Json::parse(fileText);
  } catch (const Json::parse_error&) {
    throw problem("Not a webtracker file (invalid JSON).");
  }
  if (!data.is_object() || text(data, "format") != kFormat) throw problem("Not a webtracker file.");
  if (const int version = data.value("version", 0); version != kVersion) {
    throw problem("Unsupported file version " + std::to_string(version) + "; this build reads version " + std::to_string(kVersion) + ".");
  }

  Project project;
  try {
    if (!data.contains("instruments")) data["instruments"] = Json::object();
    ensureMaster(data);
    upgradeItLayout(data);
    upgradeLfoPortUnits(data["instruments"]);
    upgradePresetRanges(data);
    project.song = readSong(data.at("song"));
    const Json& instruments = data.at("instruments");
    for (const auto& [id, def] : instruments.items()) project.instruments.push_back(readInstrument(id, def));
    for (const Json& lane : data.at("lanes")) project.lanes.push_back(readLane(lane));
    project.samples = data.value("samples", Json::object());
    project.file = data;
  } catch (const Json::exception& e) {
    throw problem(std::string("The file is damaged: ") + e.what());
  }

  for (const Lane& lane : project.lanes) {
    if (!project.findInstrument(lane.instrument)) {
      throw problem("Lane \"" + lane.id + "\" uses unknown instrument \"" + lane.instrument + "\".");
    }
  }
  return project;
}

Project loadProject(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw problem("Cannot open \"" + path + "\".");
  std::ostringstream contents;
  contents << file.rdbuf();
  return parseProject(contents.str());
}

}  // namespace wax
