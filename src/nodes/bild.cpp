// Bild: a generator built from building blocks (as webtracker src/audio/nodes/bild.js). The node keeps a patch of its own (GraphNode::patch);
// the compiler unpacks it into the instrument's graph (graph/compile.cpp, expandBuilders), so the node itself never runs. Its parameters
// m1..m8 are its macros; in its place the compiler puts a bildmacros node, whose outputs carry them to the blocks.
#include <string>

#include "nodes/all_nodes.h"

namespace wax {
namespace {

constexpr int kMacros = 8;

std::vector<ParamSpec> macroParams() {
  std::vector<ParamSpec> params;
  for (int k = 0; k < kMacros; k++) params.push_back({"m" + std::to_string(k + 1), 0, 1, 0.5});
  return params;
}

class Silent final : public Node {
public:
  void process(const float* const*, float* const* outputs, int n, const float*, const int*) override {
    for (int i = 0; i < n; i++) outputs[0][i] = 0.0f;
  }
};

class Macros final : public Node {
public:
  void process(const float* const*, float* const* outputs, int n, const float* params, const int* slots) override {
    for (int k = 0; k < kMacros; k++) {
      const float value = params[slots[k]];
      for (int i = 0; i < n; i++) outputs[k][i] = value;
    }
  }
};

}  // namespace

void registerBild(NodeRegistry& registry) {
  NodeType bild;
  bild.type = "bild";
  bild.inputs = {};
  bild.outputs = {"out"};
  bild.params = macroParams();
  bild.create = [](const NodeContext&) { return std::make_unique<Silent>(); };
  registry.add(std::move(bild));

  NodeType macros;
  macros.type = "bildmacros";
  macros.inputs = {};
  for (int k = 0; k < kMacros; k++) {
    macros.outputs.push_back("m" + std::to_string(k + 1));
    macros.kinds[macros.outputs.back()] = PortKind::Control;
  }
  macros.shared = true;
  macros.params = macroParams();
  macros.create = [](const NodeContext&) { return std::make_unique<Macros>(); };
  registry.add(std::move(macros));

  NodeType out;   // the patch's out, inside a bild patch only (the compiler takes it out)
  out.type = "bildout";
  out.inputs = {"in"};
  out.outputs = {};
  out.master = true;
  out.create = [](const NodeContext&) { return std::make_unique<Silent>(); };
  registry.add(std::move(out));
}

}  // namespace wax
