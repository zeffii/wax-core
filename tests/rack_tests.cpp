// Tests: rack (how the node strip lays a node's parameters out, and the order of its units).
#include "tests/support.h"

#include <set>
#include <string>

#include "app/rack_layout.h"
#include "core/node_registry.h"

using tests::check;
using namespace wax;

namespace {

GraphNode nodeNamed(const std::string& id) { GraphNode node; node.id = id; node.type = "gain"; return node; }

}  // namespace

WAX_TEST("rack", testEveryParameterHasOnePlace) {
  for (const std::string& name : builtinNodes().typeNames()) {
    const NodeType& type = *builtinNodes().find(name);
    for (int rows = 1; rows <= 6; rows++) {
      std::set<std::string> placed;
      bool once = true, inside = true, apart = true;
      for (const app::RackSection& section : app::layoutRack(type, rows)) {
        std::set<std::pair<int, int>> taken;   // the half cells in use
        for (const app::RackCell& cell : section.cells) {
          once = placed.insert(cell.spec->name).second && once;
          inside = inside && cell.row >= 0 && cell.row < rows && cell.column >= 0 && cell.column + static_cast<float>(cell.span) <= static_cast<float>(section.columns);
          for (int half = 0; half < 2 * cell.span; half++) apart = taken.insert({cell.row, static_cast<int>(cell.column * 2) + half}).second && apart;
        }
      }
      std::size_t expected = 0;
      for (const ParamSpec& spec : type.params) if (spec.name != "bypass") expected++;
      check(once && inside && apart && placed.size() == expected, (name + " in " + std::to_string(rows) + " rows: every parameter once, inside, not overlapping").c_str());
    }
  }
}

WAX_TEST("rack", testControlFollowsTheParameter) {
  const NodeType& cardinal = *builtinNodes().find("cardinal");
  const auto control = [&](const char* name) { return app::rackControlOf("cardinal", cardinal.params[static_cast<std::size_t>(cardinal.paramIndex(name))]); };
  check(control("cutoff") == app::RackControl::Dial, "a range is a dial");
  check(control("o2sync") == app::RackControl::Toggle, "off and on is a toggle");
  check(control("o1wave") == app::RackControl::Waves, "wave names are shapes");
  check(control("ftype") == app::RackControl::List, "other names are a list");
  check(app::isBipolar({"x", -24, 24, 0}) && !app::isBipolar({"x", -60, 0, -18}), "only a range round zero fills from the middle");
}

WAX_TEST("rack", testUnitsFollowTheSound) {
  Graph graph;
  for (const char* id : {"out", "reverb", "osc", "filter"}) graph.nodes.push_back(nodeNamed(id));
  graph.connections = {{"osc.out", "filter.in"}, {"filter.out", "reverb.in"}, {"reverb.out", "out.in"}};
  std::string order;
  for (const GraphNode* node : app::signalOrder(graph)) order += node->id + " ";
  check(order == "osc filter reverb out ", "source first, output last");
  graph.connections.push_back({"reverb.out", "filter.@cutoff"});   // a loop
  check(app::signalOrder(graph).size() == 4, "a loop still gives every node once");
}

WAX_TEST("rack", testNodesWithoutSignal) {
  Graph graph;
  const auto add = [&](const char* id, const char* type) { GraphNode node; node.id = id; node.type = type; graph.nodes.push_back(node); };
  add("synth", "cardinal"); add("lfo", "lfo"); add("chord", "chord");
  add("fed", "filterpro"); add("after", "plate"); add("loose", "plate"); add("behind", "delay"); add("modonly", "filterpro"); add("byparam", "plate"); add("range", "range"); add("loopA", "plate"); add("loopB", "delay");
  graph.connections = {{"synth.out", "fed.in"}, {"fed.out", "after.in"}, {"loose.out", "behind.in"}, {"lfo.out", "modonly.mod"}, {"lfo.out", "byparam.@mix"}, {"loopA.out", "loopB.in"}, {"loopB.out", "loopA.in"}};
  check(app::nodesWithoutSignal(graph) == std::set<std::string>({"loose", "behind", "modonly", "byparam", "range", "loopA", "loopB"}), "the nodes nothing reaches, and those behind them, are found; synths and helpers never are");
  graph.connections.push_back({"after.out", "loopA.in"});
  graph.connections.push_back({"lfo.out", "range.in"});
  check(app::nodesWithoutSignal(graph) == std::set<std::string>({"loose", "behind", "modonly", "byparam"}), "one wire brings a loop to life, and a control signal is enough for a control node");
  check(app::isHelperNode("chord") && app::isHelperNode("listen") && !app::isHelperNode("cardinal") && !app::isHelperNode("plate"), "the helpers are told from the rest");
  for (const char* type : {"arp", "chord", "listen", "notetrig", "nsgroups", "bus-in", "sidechain", "ctrl", "oscout", "msg", "glsl", "tempo"}) check(builtinNodes().find(type) != nullptr, std::string("a helper is a node that exists: ") + type);
}
