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
