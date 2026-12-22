// The orrery's modulation matrix: sixteen routes, each from a source to a parameter, by an amount. The routes are kept in the node's data
// (data.matrix); the amounts are ordinary parameters (mod1 to mod16), so patterns and other nodes can move them. The node (orrery.cpp)
// runs it; the matrix window (app/matrix_window.cpp) edits it; both read the names and the format from here.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "core/node.h"

namespace wax::orrery {

inline constexpr int kRoutes = 16;

enum Source {
  kOrbit1 = 0, kOrbit2, kOrbit3, kOrbit4,   // -1 to 1: a sine that starts at 0 where the orbiter's phase is 0
  kAmpEnvelope, kModEnvelope,               // 0 to 1, as drawn
  kVelocity,                                // 0 to 1
  kKey,                                     // -1 to 1: 0 is middle C, 1 is five octaves up
  kRandom,                                  // -1 to 1: another for every note
  kPickup1, kPickup2,                       // -1 to 1: how far the ring is bent, at two places a quarter turn apart
  kIn1, kIn2, kIn3, kIn4,                   // whatever is wired to the node's inputs of these names
  kAlways,                                  // 1
  kSources
};

inline constexpr std::array<const char*, kSources> kSourceNames = {
  "orbit1", "orbit2", "orbit3", "orbit4", "volume", "envelope", "velocity", "key", "random", "pickup1", "pickup2", "in1", "in2", "in3", "in4", "always",
};

inline int sourceNamed(const std::string& name) {
  for (int s = 0; s < kSources; s++) if (name == kSourceNames[s]) return s;
  return -1;
}

struct Route {
  bool on = true;
  int from = -1;    // Source, or -1: none chosen
  int by = -1;      // a second source the first is multiplied by, or -1
  std::string to;   // the parameter, "" none chosen

  bool complete() const { return from >= 0 && !to.empty(); }
  bool operator==(const Route&) const = default;
};

using Routes = std::array<Route, kRoutes>;

inline Routes readRoutes(const Json& data) {
  Routes routes;
  if (!data.is_object() || !data.contains("matrix") || !data["matrix"].is_array()) return routes;
  const Json& rows = data["matrix"];
  const auto text = [](const Json& row, const char* key) { return row.contains(key) && row[key].is_string() ? row[key].get<std::string>() : std::string(); };
  for (std::size_t i = 0; i < std::min(rows.size(), routes.size()); i++) {
    if (!rows[i].is_object()) continue;
    routes[i].on = !(rows[i].contains("on") && rows[i]["on"].is_boolean() && !rows[i]["on"].get<bool>());
    routes[i].from = sourceNamed(text(rows[i], "from"));
    routes[i].by = sourceNamed(text(rows[i], "by"));
    routes[i].to = text(rows[i], "to");
  }
  return routes;
}

inline Json writeRoutes(const Routes& routes) {
  Json rows = Json::array();
  for (const Route& route : routes) {
    Json row = Json::object();
    if (!route.on) row["on"] = false;
    if (route.from >= 0) row["from"] = kSourceNames[static_cast<std::size_t>(route.from)];
    if (route.by >= 0) row["by"] = kSourceNames[static_cast<std::size_t>(route.by)];
    if (!route.to.empty()) row["to"] = route.to;
    rows.push_back(row);
  }
  return rows;
}

// Whether a route can go to this parameter: not the switches, and not the ones that act when a pattern writes them.
inline bool canModulate(const ParamSpec& spec) { return !spec.isInt && spec.name.rfind("phase", 0) != 0; }

// A wide range that never reaches zero (a frequency, a time) is moved in octaves, any other in plain steps.
inline bool movesInOctaves(const ParamSpec& spec) { return spec.min > 0 && spec.max / spec.min > 100; }

// How far an amount of 1 moves the parameter: in octaves, or in the parameter's own unit.
inline double fullReach(const ParamSpec& spec) { return movesInOctaves(spec) ? std::log2(spec.max / spec.min) : spec.max - spec.min; }

// The parameters as the node uses them: what the sliders and patterns say, moved by the routes.
class Matrix {
public:
  // `firstAmount`: the number of the parameter mod1 (the other fifteen follow it).
  Matrix(const std::vector<ParamSpec>& specs, int firstAmount) : specs_(specs), firstAmount_(firstAmount), values_(specs.size()), shifts_(specs.size()) { active_.reserve(kRoutes); }

  void setRoutes(const Routes& routes) {
    active_.clear();
    for (int i = 0; i < kRoutes; i++) {
      const Route& route = routes[static_cast<std::size_t>(i)];
      if (!route.on || !route.complete()) continue;
      for (std::size_t p = 0; p < specs_.size(); p++)
        if (specs_[p].name == route.to && canModulate(specs_[p])) active_.push_back({route.from, route.by, static_cast<int>(p), firstAmount_ + i});
    }
  }

  bool empty() const { return active_.empty(); }
  double operator[](int param) const { return values_[static_cast<std::size_t>(param)]; }

  void apply(const float* params, const int* slots, const std::array<double, kSources>& sources) {
    for (std::size_t p = 0; p < values_.size(); p++) values_[p] = params[slots[p]];
    if (active_.empty()) return;
    // the routes that move other routes' amounts go first, so that those are ready for the rest
    applyWhere(sources, true);
    applyWhere(sources, false);
  }

private:
  struct Active { int from, by, to, amount; };

  bool isAmount(int param) const { return param >= firstAmount_ && param < firstAmount_ + kRoutes; }

  void applyWhere(const std::array<double, kSources>& sources, bool toAmounts) {
    for (const Active& route : active_) {
      if (isAmount(route.to) != toAmounts) continue;
      const double scaledBy = route.by >= 0 ? sources[static_cast<std::size_t>(route.by)] : 1;
      shifts_[static_cast<std::size_t>(route.to)] += values_[static_cast<std::size_t>(route.amount)] * sources[static_cast<std::size_t>(route.from)] * scaledBy;
    }
    for (const Active& route : active_) {
      double& shift = shifts_[static_cast<std::size_t>(route.to)];
      if (shift == 0) continue;   // (nothing, or a second route to the same parameter: already in)
      const ParamSpec& spec = specs_[static_cast<std::size_t>(route.to)];
      double& value = values_[static_cast<std::size_t>(route.to)];
      const double moved = movesInOctaves(spec) ? value * std::exp2(shift * fullReach(spec)) : value + shift * fullReach(spec);
      value = std::clamp(moved, spec.min, spec.max);
      shift = 0;
    }
  }

  const std::vector<ParamSpec>& specs_;
  int firstAmount_;
  std::vector<Active> active_;
  std::vector<double> values_, shifts_;
};

}  // namespace wax::orrery
