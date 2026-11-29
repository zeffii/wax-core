#include "app/itchan_model.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace wax::app::itmodel {
namespace {

const Json* proxyOf(const Json& data, int slot) {
  if (!data.is_object() || !data.contains("smp") || !data["smp"].is_array()) return nullptr;
  const Json& smp = data["smp"];
  if (slot < 0 || slot >= static_cast<int>(smp.size()) || !smp[static_cast<std::size_t>(slot)].is_object()) return nullptr;
  const Json& entry = smp[static_cast<std::size_t>(slot)];
  return entry.contains("proxy") && entry["proxy"].is_object() ? &entry["proxy"] : nullptr;
}

double numberOf(const Json& object, const char* key, double fallback) {
  return object.is_object() && object.contains(key) && object[key].is_number() ? object[key].get<double>() : fallback;
}
bool flagOf(const Json& object, const char* key, bool fallback) {
  return object.is_object() && object.contains(key) && object[key].is_boolean() ? object[key].get<bool>() : fallback;
}

// The data with a change to a slot's proxy: each key of `patch` is set, or taken away when its value is null.
Json withProxy(const Json& data, int slot, const std::vector<std::pair<std::string, Json>>& patch) {
  Json out = data.is_object() ? data : Json::object();
  Json smp = out.contains("smp") && out["smp"].is_array() ? out["smp"] : Json::array();
  while (static_cast<int>(smp.size()) <= slot) smp.push_back(Json());
  Json entry = smp[static_cast<std::size_t>(slot)].is_object() ? smp[static_cast<std::size_t>(slot)] : Json::object();
  Json proxy = entry.contains("proxy") && entry["proxy"].is_object() ? entry["proxy"] : Json::object();
  for (const auto& [key, value] : patch) { if (value.is_null()) proxy.erase(key); else proxy[key] = value; }
  if (!proxy.empty()) entry["proxy"] = proxy; else entry.erase("proxy");
  smp[static_cast<std::size_t>(slot)] = entry.empty() ? Json() : entry;
  out["smp"] = smp;
  return out;
}

}  // namespace

Range rangeOf(const Json& data, int slot, int length) {
  const Json* proxy = proxyOf(data, slot);
  Range r;
  r.start = proxy ? std::max(0, std::min(length - 1, static_cast<int>(std::floor(numberOf(*proxy, "start", 0))))) : 0;
  r.end = proxy ? std::max(r.start + 1, std::min(length, static_cast<int>(std::floor(numberOf(*proxy, "end", length))))) : length;
  return r;
}

Loops loopsOf(const EditableSample& bank, const Json& data, int slot) {
  const Json* proxy = proxyOf(data, slot);
  const Range range = rangeOf(data, slot, bank.frames());
  const auto pick = [&](const char* own, const char* onKey, const char* startKey, const char* endKey, const char* xfadeKey, const char* pingKey) {
    LoopInfo info;
    const Json* mine = proxy && proxy->contains(own) && (*proxy)[own].is_object() ? &(*proxy)[own] : nullptr;
    if (mine) {
      info.own = true;
      info.on = flagOf(*mine, "on", true);
      info.start = numberOf(*mine, "start", 0); info.end = numberOf(*mine, "end", 0); info.xfade = numberOf(*mine, "xfade", 0);
      info.pingpong = flagOf(*mine, "pingpong", false);
      if (mine->contains("track") && (*mine)["track"].is_object()) {
        info.trackMode = (*mine)["track"].value("mode", std::string());
        info.trackAmount = numberOf((*mine)["track"], "amount", 1);
      }
    } else {
      info.on = flagOf(bank.props, onKey, true);
      info.start = bank.number(startKey, 0); info.end = bank.number(endKey, 0); info.xfade = bank.number(xfadeKey, 0);
      info.pingpong = flagOf(bank.props, pingKey, false);
    }
    info.exists = info.end - info.start >= 2;
    info.inside = info.exists && info.start >= range.start && info.end <= range.end;
    info.active = info.on && info.exists && info.inside;
    info.on = info.on && info.exists;
    return info;
  };
  Loops loops;
  loops.loop = pick("loop", "loopOn", "loopStart", "loopEnd", "loopXfade", "pingpong");
  loops.sus = pick("sus", "susOn", "susStart", "susEnd", "susXfade", "susPingpong");
  return loops;
}

Json moveRangeEdge(const Json& data, int slot, const std::string& edge, double frame, int length) {
  const Range r = rangeOf(data, slot, length);
  const int value = static_cast<int>(std::lround(frame));
  const int start = edge == "start" ? std::max(0, std::min(r.end - 2, value)) : r.start;
  const int end = edge == "end" ? std::min(length, std::max(r.start + 2, value)) : r.end;
  const bool whole = start == 0 && end == length;
  return withProxy(data, slot, {{"start", whole ? Json() : Json(start)}, {"end", whole ? Json() : Json(end)}});
}

Json setLoop(const Json& data, int slot, const std::string& which, const EditableSample& bank, const LoopChange& change) {
  const Loops have = loopsOf(bank, data, slot);
  const LoopInfo& h = which == "loop" ? have.loop : have.sus;
  const Range r = rangeOf(data, slot, bank.frames());
  bool on = h.on, pingpong = h.pingpong;
  double start = h.inside ? h.start : r.start, end = h.inside ? h.end : r.end, xfade = h.xfade;
  std::string mode = h.trackMode;
  double amount = h.trackAmount;
  if (change.on) on = *change.on;
  if (change.pingpong) pingpong = *change.pingpong;
  if (change.start) start = *change.start;
  if (change.end) end = *change.end;
  if (change.xfade) xfade = *change.xfade;
  if (change.setTrack) { mode = change.trackMode; amount = change.trackAmount; }
  start = std::max<double>(r.start, std::min<double>(r.end - 2, std::round(start)));
  end = std::max(start + 2, std::min<double>(r.end, std::round(end)));
  xfade = std::max(0.0, std::min({std::round(xfade), start - r.start, end - start}));
  Json loop = {{"on", on}, {"start", static_cast<long long>(start)}, {"end", static_cast<long long>(end)}, {"pingpong", pingpong}, {"xfade", static_cast<long long>(xfade)}};
  if (!mode.empty()) loop["track"] = {{"mode", mode}, {"amount", amount}};
  return withProxy(data, slot, {{which, loop}});
}

Json moveLoop(const Json& data, int slot, const std::string& which, const EditableSample& bank, double start) {
  const Loops have = loopsOf(bank, data, slot);
  const LoopInfo& h = which == "loop" ? have.loop : have.sus;
  const Range r = rangeOf(data, slot, bank.frames());
  const double size = h.end - h.start;
  const double first = std::max<double>(r.start, std::min<double>(r.end - size, std::round(start)));
  LoopChange change;
  change.start = first; change.end = first + size; change.on = true;
  return setLoop(data, slot, which, bank, change);
}

Json clearProxy(const Json& data, int slot) {
  return withProxy(data, slot, {{"start", Json()}, {"end", Json()}, {"loop", Json()}, {"sus", Json()}});
}


// ---- instruments and envelopes ----

Json newInstrument(int slot) {
  Json map = Json::array();
  for (int i = 0; i < 120; i++) map.push_back(slot);
  return {{"nna", 0}, {"dct", 0}, {"dca", 0}, {"fade", kDefaultFade}, {"pps", 0}, {"ppc", 60}, {"gbv", 128}, {"pan", -1}, {"ifc", -1}, {"ifr", -1},
          {"map", map}, {"notes", nullptr}, {"vol", nullptr}, {"pan2", nullptr}, {"pit", nullptr}, {"filter", false}};
}

Json instrumentsFor(int count) {
  Json ins = Json::array();
  for (int i = 0; i < std::max(1, count); i++) ins.push_back(newInstrument(i));
  return ins;
}

Json withInstrument(const Json& data, int index, const Json& patch) {
  Json out = data.is_object() ? data : Json::object();
  Json ins = out.contains("ins") && out["ins"].is_array() ? out["ins"] : Json::array();
  while (static_cast<int>(ins.size()) <= index) ins.push_back(Json());
  Json one = ins[static_cast<std::size_t>(index)].is_object() ? ins[static_cast<std::size_t>(index)] : newInstrument(0);
  for (const auto& [key, value] : patch.items()) one[key] = value;
  ins[static_cast<std::size_t>(index)] = one;
  out["ins"] = ins;
  return out;
}

Json newEnvelope(const std::string& kind) {
  if (kind == "vol") return {{"pts", {0, 0, 8, 64, 48, 40, 96, 0}}, {"ls", -1}, {"le", -1}, {"ss", 2}, {"se", 2}};
  return {{"pts", {0, 32, 96, 32}}, {"ls", -1}, {"le", -1}, {"ss", -1}, {"se", -1}};
}

namespace {

std::vector<std::pair<int, int>> pairsOf(const Json& env) {
  std::vector<std::pair<int, int>> out;
  if (!env.is_object() || !env.contains("pts") || !env["pts"].is_array()) return out;
  const Json& pts = env["pts"];
  for (std::size_t i = 0; i + 1 < pts.size(); i += 2) out.emplace_back(pts[i].get<int>(), pts[i + 1].get<int>());
  return out;
}

Json withPairs(Json env, const std::vector<std::pair<int, int>>& list) {
  Json pts = Json::array();
  for (const auto& [x, y] : list) { pts.push_back(x); pts.push_back(y); }
  env["pts"] = pts;
  return env;
}

int clampValue(double v) { return std::max(0, std::min(64, static_cast<int>(std::lround(v)))); }

// The point numbers of the marks after a point is added at index `at` (delta +1) or removed (delta -1).
Json shifted(Json env, int at, int delta) {
  for (const char* key : {"ls", "le", "ss", "se"}) {
    if (!env.contains(key) || !env[key].is_number()) continue;
    const int i = env[key].get<int>();
    env[key] = i < 0 ? i : delta > 0 ? (i >= at ? i + 1 : i) : (i > at ? i - 1 : i);
  }
  return env;
}

}  // namespace

AddedPoint addPoint(const Json& env, double tick, double value) {
  auto list = pairsOf(env);
  const int t = std::max(0, std::min(kEnvMaxTick, static_cast<int>(std::lround(tick))));
  if (static_cast<int>(list.size()) >= kEnvMaxPoints) return {env, -1};
  for (const auto& p : list) if (p.first == t) return {env, -1};
  int at = static_cast<int>(list.size());
  for (std::size_t i = 0; i < list.size(); i++) if (list[i].first > t) { at = static_cast<int>(i); break; }
  list.insert(list.begin() + at, {t, clampValue(value)});
  return {withPairs(shifted(env, at, +1), list), at};
}

Json movePoint(const Json& env, int index, double tick, double value) {
  auto list = pairsOf(env);
  if (index < 0 || index >= static_cast<int>(list.size())) return env;
  const int n = static_cast<int>(list.size());
  const int lo = index == 0 ? 0 : list[static_cast<std::size_t>(index) - 1].first + 1;
  const int hi = index == 0 ? 0 : index == n - 1 ? kEnvMaxTick : list[static_cast<std::size_t>(index) + 1].first - 1;
  list[static_cast<std::size_t>(index)] = {std::max(lo, std::min(std::max(lo, hi), static_cast<int>(std::lround(tick)))), clampValue(value)};
  return withPairs(env, list);
}

Json removePoint(const Json& env, int index) {
  auto list = pairsOf(env);
  if (list.size() <= 2 || index < 0 || index >= static_cast<int>(list.size())) return env;
  list.erase(list.begin() + index);
  return withPairs(shifted(env, index, -1), list);
}

Json setMarks(const Json& env, const std::string& kind, int from, int to) {
  Json out = env;
  const char* a = kind == "loop" ? "ls" : "ss";
  const char* b = kind == "loop" ? "le" : "se";
  if (from < 0) { out[a] = -1; out[b] = -1; return out; }
  out[a] = std::min(from, to); out[b] = std::max(from, to);
  return out;
}

}  // namespace wax::app::itmodel
