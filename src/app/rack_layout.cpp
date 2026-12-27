#include "app/rack_layout.h"

#include <algorithm>
#include <map>
#include <set>

#include "app/units.h"
#include "core/node_registry.h"

namespace wax::app {
namespace {

// A parameter in a group; `label` is what it is called there when its group's title already says part of its name.
struct Member { const char* name; const char* label = nullptr; };
struct Group { const char* title; std::vector<Member> params; };

// The named groups of the big nodes. A parameter that is missing here still shows, in a last group called "more".
const std::map<std::string, std::vector<Group>>& groupTable() {
  static const std::map<std::string, std::vector<Group>> table = {
      {"cardinal",
       {{"osc 1", {{"o1wave", "wave"}, {"o1pw", "pw"}}},
        {"osc 2", {{"o2wave", "wave"}, {"o2pw", "pw"}, {"o2semi", "semi"}, {"o2fine", "fine"}, {"o2track", "track"}, {"o2sync", "sync"}}},
        {"mix", {{"mix"}, {"noise"}, {"fm"}, {"ring"}, {"level"}, {"vel"}}},
        {"voice", {{"unison"}, {"detune"}, {"width"}, {"glide"}, {"slide"}, {"quality"}}},
        {"filter", {{"ftype", "type"}, {"cutoff"}, {"res"}, {"dist"}, {"fkey"}}},
        {"mod env", {{"matk", "attack"}, {"mdec", "decay"}, {"msus", "sustain"}, {"mrel", "release"}, {"e2cut", "to cut"}, {"e2pitch", "to pitch"}, {"e2fm", "to fm"}, {"e2pw", "to pw"}}},
        {"amp env", {{"atk", "attack"}, {"dec", "decay"}, {"sus", "sustain"}, {"rel", "release"}}},
        {"lfo 1", {{"l1wave", "wave"}, {"l1rate", "rate"}, {"l1amt", "amount"}, {"l1dest", "to"}}},
        {"lfo 2", {{"l2wave", "wave"}, {"l2rate", "rate"}, {"l2amt", "amount"}, {"l2dest", "to"}}}}},
      {"padsynth",
       {{"harmonics", {{"bandwidth"}, {"spread"}, {"tilt"}, {"evenodd"}, {"stretch"}, {"harmonics"}, {"quality"}}},
        {"voice", {{"width"}, {"motion"}, {"tune"}, {"glide"}}},
        {"filter", {{"filter", "on"}, {"cutoff"}, {"res"}, {"keytrack", "key"}, {"fenv", "env"}}},
        {"filter env", {{"fatk", "attack"}, {"fdec", "decay"}, {"fsus", "sustain"}, {"frel", "release"}}},
        {"amp env", {{"atk", "attack"}, {"dec", "decay"}, {"sus", "sustain"}, {"rel", "release"}}},
        {"out", {{"vel"}, {"level"}}}}},
      {"twin",
       {{"input", {{"drive"}, {"tilt"}, {"tiltfreq"}, {"noise"}, {"trigger"}}},
        {"filter 1", {{"cutoff1", "cutoff"}, {"res1", "res"}, {"low1", "low"}, {"band1", "band"}, {"high1", "high"}}},
        {"filter 2", {{"cutoff2", "cutoff"}, {"res2", "res"}, {"low2", "low"}, {"band2", "band"}, {"high2", "high"}}},
        {"link", {{"blend"}, {"lock"}, {"ratio"}, {"detune"}, {"track"}, {"transpose"}}},
        {"lfo", {{"lfoshape", "shape"}, {"lforate", "rate"}, {"lfo1", "to 1"}, {"lfo2", "to 2"}}},
        {"follower", {{"fattack", "attack"}, {"frelease", "release"}, {"fsens", "sens"}, {"fol1", "to 1"}, {"fol2", "to 2"}}},
        {"envelopes", {{"time1"}, {"depth1"}, {"pick1"}, {"time2"}, {"depth2"}, {"pick2"}}},
        {"out", {{"feedback"}, {"fbsource"}, {"mix"}, {"level"}}}}},
  };
  return table;
}

bool isWaveName(const std::string& name) {
  static const std::set<std::string> waves = {"sine", "triangle", "saw", "saw down", "ramp", "square", "pulse", "noise", "random", "half sine"};
  return waves.count(name) > 0;
}

// Longer texts than this do not fit a list one cell wide.
constexpr std::size_t kNarrowList = 4;

int spanOf(const std::string& nodeType, const ParamSpec& spec, RackControl control) {
  if (control == RackControl::Waves) return 2;
  if (control != RackControl::List) return 1;
  for (const std::string& name : choicesOf(nodeType, spec.name)) if (name.size() > kNarrowList) return 2;
  return 1;
}

// Puts the cells in rows of `columns`; returns how many rows that took.
int pack(std::vector<RackCell>& cells, int columns) {
  int row = 0, column = 0;
  for (RackCell& cell : cells) {
    if (column + cell.span > columns) { row++; column = 0; }
    cell.row = row;
    cell.column = static_cast<float>(column);
    column += cell.span;
  }
  return cells.empty() ? 0 : row + 1;
}

struct Named { const ParamSpec* spec; std::string label; };

RackSection makeSection(const std::string& nodeType, const std::string& title, const std::vector<Named>& params, int rows) {
  RackSection section;
  section.title = title;
  int widest = 1;
  for (const auto& [spec, label] : params) {
    RackCell cell;
    cell.spec = spec;
    cell.label = label;
    cell.control = rackControlOf(nodeType, *spec);
    cell.span = spanOf(nodeType, *spec, cell.control);
    widest = std::max(widest, cell.span);
    section.cells.push_back(cell);
  }
  section.columns = widest;
  while (pack(section.cells, section.columns) > rows) section.columns++;
  if (section.columns == 2)   // a lone control under a wide one stands in the middle
    for (RackCell& cell : section.cells) {
      const auto inRow = std::count_if(section.cells.begin(), section.cells.end(), [&](const RackCell& other) { return other.row == cell.row; });
      if (inRow == 1 && cell.span == 1) cell.column = 0.5f;
    }
  return section;
}

}  // namespace

RackControl rackControlOf(const std::string& nodeType, const ParamSpec& spec) {
  const std::vector<std::string>& names = choicesOf(nodeType, spec.name);
  if (names.size() >= 2 && names.size() <= 6 && std::all_of(names.begin(), names.end(), isWaveName)) return RackControl::Waves;
  if (names.size() > 2) return RackControl::List;
  if (spec.isInt && spec.max - spec.min == 1) return RackControl::Toggle;
  return names.empty() ? RackControl::Dial : RackControl::List;
}

bool isBipolar(const ParamSpec& spec) { return spec.min < 0 && spec.max == -spec.min; }

std::vector<RackSection> layoutRack(const NodeType& type, int rows) {
  rows = std::max(1, rows);
  std::vector<Named> rest;   // what no group has taken yet
  for (const ParamSpec& spec : type.params) if (spec.name != "bypass") rest.push_back({&spec, spec.name});
  std::vector<RackSection> sections;
  const auto groups = groupTable().find(type.type);
  if (groups != groupTable().end()) {
    for (const Group& group : groups->second) {
      std::vector<Named> params;
      for (const Member& member : group.params) {
        const auto found = std::find_if(rest.begin(), rest.end(), [&](const Named& param) { return param.spec->name == member.name; });
        if (found == rest.end()) continue;
        params.push_back({found->spec, member.label ? member.label : member.name});
        rest.erase(found);
      }
      if (!params.empty()) sections.push_back(makeSection(type.type, group.title, params, rows));
    }
  }
  if (!rest.empty()) sections.push_back(makeSection(type.type, sections.empty() ? "" : "more", rest, rows));
  return sections;
}

std::vector<const GraphNode*> signalOrder(const Graph& graph) {
  std::map<std::string, std::set<std::string>> waitsFor;   // node -> the nodes wired into it that have not been placed yet
  std::set<std::string> known;
  for (const GraphNode& node : graph.nodes) known.insert(node.id);
  const auto nodeOf = [](const std::string& end) { return end.substr(0, end.rfind('.')); };
  for (const Connection& wire : graph.connections) {
    const std::string from = nodeOf(wire.from), to = nodeOf(wire.to);
    if (from != to && known.count(from) && known.count(to)) waitsFor[to].insert(from);
  }
  std::vector<const GraphNode*> left, order;
  for (const GraphNode& node : graph.nodes) left.push_back(&node);
  while (!left.empty()) {
    auto next = std::find_if(left.begin(), left.end(), [&](const GraphNode* node) { return waitsFor[node->id].empty(); });
    if (next == left.end()) next = left.begin();   // (a loop: go on with the graph's own order)
    const GraphNode* placed = *next;
    left.erase(next);
    order.push_back(placed);
    for (auto& [id, waiting] : waitsFor) waiting.erase(placed->id);
  }
  return order;
}

namespace {

// The inputs a node cannot do its work without: the sound it changes, or the control signal of a node like range ("in").
bool needsPort(const NodeType& type, const std::string& port) {
  if (type.type == "genexpr" || port == "mod" || std::find(type.inputs.begin(), type.inputs.end(), port) == type.inputs.end()) return false;   // (a wire can also end at a parameter, "@mix")
  const auto kind = type.kinds.find(port);
  const bool audio = kind == type.kinds.end() || kind->second == PortKind::Audio || kind->second == PortKind::Stereo;
  return audio || port == "in";
}

}  // namespace

std::set<std::string> nodesWithoutSignal(const Graph& graph) {
  std::map<std::string, const NodeType*> types;
  std::set<std::string> without;   // every node that needs a signal, until one is found to reach it
  for (const GraphNode& node : graph.nodes) {
    const NodeType* type = builtinNodes().find(node.type);
    types[node.id] = type;
    if (type && std::any_of(type->inputs.begin(), type->inputs.end(), [&](const std::string& port) { return needsPort(*type, port); })) without.insert(node.id);
  }
  for (bool found = true; found;) {
    found = false;
    for (const Connection& wire : graph.connections) {
      const std::size_t fromDot = wire.from.rfind('.'), toDot = wire.to.rfind('.');
      if (fromDot == std::string::npos || toDot == std::string::npos) continue;
      const std::string from = wire.from.substr(0, fromDot), to = wire.to.substr(0, toDot);
      if (!without.count(to) || !types.count(from) || without.count(from) || !needsPort(*types[to], wire.to.substr(toDot + 1))) continue;
      without.erase(to);
      found = true;
    }
  }
  return without;
}

bool isHelperNode(const std::string& nodeType) {
  static const std::set<std::string> helpers = {"arp", "chord", "listen", "notetrig", "nsgroups",   // notes
                                                "bus-in", "sidechain",                              // the sound of other instruments
                                                "ctrl", "oscout", "msg", "glsl", "tempo"};          // the pattern, the outside, the song
  return helpers.count(nodeType) > 0;
}

}  // namespace wax::app
